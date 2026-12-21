// Copyright (c) Meta Platforms, Inc. and affiliates.

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <folly/io/Cursor.h>
#include <folly/synchronization/Baton.h>

#include "fboss/agent/ArpHandler.h"
#include "fboss/agent/IPv6Handler.h"
#include "fboss/agent/NeighborUpdater.h"
#include "fboss/agent/ResolvedNexthopProbe.h"
#include "fboss/agent/SwSwitch.h"
#include "fboss/agent/SwitchStats.h"
#include "fboss/agent/TxPacket.h"
#include "fboss/agent/Utils.h"
#include "fboss/agent/hw/mock/MockHwSwitch.h"
#include "fboss/agent/packet/ArpHdr.h"
#include "fboss/agent/packet/EthHdr.h"
#include "fboss/agent/packet/Ethertype.h"
#include "fboss/agent/packet/ICMPHdr.h"
#include "fboss/agent/packet/IPProto.h"
#include "fboss/agent/packet/IPv4Hdr.h"
#include "fboss/agent/packet/IPv6Hdr.h"
#include "fboss/agent/packet/PktFactory.h"
#include "fboss/agent/packet/PktUtil.h"
#include "fboss/agent/state/Interface.h"
#include "fboss/agent/state/StateUtils.h"
#include "fboss/agent/state/SwitchState.h"
#include "fboss/agent/state/VxlanTunnelMap.h"
#include "fboss/agent/test/CounterCache.h"
#include "fboss/agent/test/HwTestHandle.h"
#include "fboss/agent/test/MockTunManager.h"
#include "fboss/agent/test/TestUtils.h"
#include "fboss/lib/CommonUtils.h"

using namespace facebook::fboss;
using ::testing::_;

namespace {
const RouterID kTestVrf{1001};
// testConfigA: intf 1 on VLAN 1, intf 55 on VLAN 55
const InterfaceID kDefaultVrfIntf{1};
const PortID kDefaultVrfPort{1};
const VlanID kDefaultVrfVlan{1};
const InterfaceID kVrfIntf{55};
const VlanID kVrfVlan{55};
// testConfigAWithPortInterfaces: intf 6000 + N on port N
const InterfaceID kPortVrfIntf{6002};
const PortID kPortVrfPort{2};
// Local VTEP of the VXLAN tunnel, and the VNI of kTestVrf
const folly::IPAddress kVtep{"1.1.1.1"};
const folly::IPAddress kV6Vtep{"1::1"};
constexpr uint32_t kVni{5001};
// Target, VLAN and, if sent out of a port, port of an ARP request or NDP
// solicitation sent by the switch
struct NeighborRequest {
  folly::IPAddress target;
  std::optional<VlanID> vlan;
  std::optional<PortID> port;
};

std::optional<NeighborRequest> parseNeighborRequest(
    const TxPacket* pkt,
    std::optional<PortID> port = std::nullopt) {
  folly::io::Cursor c(pkt->buf());
  EthHdr eth(c);
  std::optional<VlanID> vlan;
  if (!eth.getVlanTags().empty()) {
    vlan = VlanID(eth.getVlanTags()[0].vid());
  }
  if (eth.getEtherType() == static_cast<uint16_t>(ETHERTYPE::ETHERTYPE_ARP)) {
    ArpHdr arp(c);
    if (arp.oper == ARP_OP_REQUEST) {
      return NeighborRequest{arp.tpa, vlan, port};
    }
  } else if (
      eth.getEtherType() == static_cast<uint16_t>(ETHERTYPE::ETHERTYPE_IPV6)) {
    IPv6Hdr ipv6(c);
    if (ipv6.nextHeader == static_cast<uint8_t>(IP_PROTO::IP_PROTO_IPV6_ICMP)) {
      ICMPHdr icmp(c);
      if (icmp.type ==
          static_cast<uint8_t>(
              ICMPv6Type::ICMPV6_TYPE_NDP_NEIGHBOR_SOLICITATION)) {
        c.skip(4); // reserved
        return NeighborRequest{PktUtil::readIPv6(&c), vlan, port};
      }
    }
  }
  return std::nullopt;
}

// Source and VLAN of an ICMP time exceeded error sent by the switch
struct TimeExceeded {
  folly::IPAddress src;
  std::optional<VlanID> vlan;
};

std::optional<TimeExceeded> parseTimeExceeded(const TxPacket* pkt) {
  folly::io::Cursor c(pkt->buf());
  EthHdr eth(c);
  std::optional<VlanID> vlan;
  if (!eth.getVlanTags().empty()) {
    vlan = VlanID(eth.getVlanTags()[0].vid());
  }
  if (eth.getEtherType() == static_cast<uint16_t>(ETHERTYPE::ETHERTYPE_IPV4)) {
    IPv4Hdr ipv4(c);
    if (ipv4.protocol == static_cast<uint8_t>(IP_PROTO::IP_PROTO_ICMP) &&
        ICMPHdr(c).type ==
            static_cast<uint8_t>(ICMPv4Type::ICMPV4_TYPE_TIME_EXCEEDED)) {
      return TimeExceeded{ipv4.srcAddr, vlan};
    }
  } else if (
      eth.getEtherType() == static_cast<uint16_t>(ETHERTYPE::ETHERTYPE_IPV6)) {
    IPv6Hdr ipv6(c);
    if (ipv6.nextHeader == static_cast<uint8_t>(IP_PROTO::IP_PROTO_IPV6_ICMP) &&
        ICMPHdr(c).type ==
            static_cast<uint8_t>(ICMPv6Type::ICMPV6_TYPE_TIME_EXCEEDED)) {
      return TimeExceeded{ipv6.srcAddr, vlan};
    }
  }
  return std::nullopt;
}

// Source, VLAN, destination MAC and MTU of an ICMPv6 packet too big sent by the
// switch
struct PacketTooBig {
  folly::IPAddress src;
  std::optional<VlanID> vlan;
  folly::MacAddress dstMac;
  uint32_t mtu;
};

std::optional<PacketTooBig> parsePacketTooBig(const TxPacket* pkt) {
  folly::io::Cursor c(pkt->buf());
  EthHdr eth(c);
  if (eth.getEtherType() != static_cast<uint16_t>(ETHERTYPE::ETHERTYPE_IPV6)) {
    return std::nullopt;
  }
  IPv6Hdr ipv6(c);
  if (ipv6.nextHeader != static_cast<uint8_t>(IP_PROTO::IP_PROTO_IPV6_ICMP) ||
      ICMPHdr(c).type !=
          static_cast<uint8_t>(ICMPv6Type::ICMPV6_TYPE_PACKET_TOO_BIG)) {
    return std::nullopt;
  }
  std::optional<VlanID> vlan;
  if (!eth.getVlanTags().empty()) {
    vlan = VlanID(eth.getVlanTags()[0].vid());
  }
  return PacketTooBig{
      ipv6.srcAddr, vlan, eth.getDstMac(), c.readBE<uint32_t>()};
}

class VrfPuntPathTest : public ::testing::Test {
 protected:
  void SetUp() override {
    auto config = testConfigA();
    cfg::VxLanTunnel tunnel;
    tunnel.vxlanTunnelId() = "vxlantunnel0";
    tunnel.underlayIntfID() = kDefaultVrfIntf;
    tunnel.tunnelType() = TunnelType::VXLAN;
    tunnel.srcIp() = kVtep.str();
    tunnel.dstIp() = "1.1.1.2";
    config.vxlanTunnels() = {tunnel};
    setUpSwitch(std::move(config), kVrfIntf);
    for (const auto& [_, portMap] :
         std::as_const(*sw_->getState()->getPorts())) {
      for (const auto& [_, port] : std::as_const(*portMap)) {
        auto vlans = port->getVlans();
        if (vlans.find(kVrfVlan) != vlans.end()) {
          vrfPort_ = port->getID();
        }
      }
    }
  }

  // Create the switch with vrfIntf in kTestVrf, recording neighbor requests
  void setUpSwitch(cfg::SwitchConfig config, InterfaceID vrfIntf) {
    config_ = std::move(config);
    vrfIntf_ = vrfIntf;
    handle_ = createTestHandle(&config_, SwitchFlags::ENABLE_TUN);
    sw_ = handle_->getSw();
    tunMgr_ = dynamic_cast<MockTunManager*>(sw_->getTunManager());
    ASSERT_NE(tunMgr_, nullptr);
    EXPECT_CALL(*tunMgr_, sendPacketToHost_(_))
        .WillRepeatedly([this](auto args) {
          toHost_.wlock()->push_back(std::get<0>(args));
          toHostVlans_.wlock()->push_back(std::get<1>(args)->getSrcVlanIf());
          return true;
        });
    VrfEntry vrf;
    vrf.vrfId() = kTestVrf;
    if (config_.vxlanTunnels().has_value()) {
      vrf.vni() = kVni;
    }
    sw_->addVrfs({vrf});
    sw_->updateInterfaceVrfs({{vrfIntf, kTestVrf}});
    sw_->updateStateBlocking("set probes", [](auto in) {
      auto settings = utility::getFirstNodeIf(in->getSwitchSettings());
      settings->modify(&in)->setMaxNeighborProbes(3);
      return in;
    });
    EXPECT_HW_CALL(sw_, sendPacketSwitchedAsync_(_))
        .WillRepeatedly([this](TxPacket* pkt) {
          std::unique_ptr<TxPacket> owned(pkt);
          if (auto req = parseNeighborRequest(owned.get())) {
            requests_.wlock()->push_back(*req);
          } else if (auto err = parseTimeExceeded(owned.get())) {
            timeExceeded_.wlock()->push_back(*err);
          } else if (auto ptb = parsePacketTooBig(owned.get())) {
            packetTooBig_.wlock()->push_back(*ptb);
          }
          return true;
        });
    EXPECT_HW_CALL(sw_, sendPacketOutOfPortAsync_(_, _, _))
        .WillRepeatedly([this](TxPacket* pkt, PortID port, auto /*queue*/) {
          std::unique_ptr<TxPacket> owned(pkt);
          if (auto req = parseNeighborRequest(owned.get(), port)) {
            requests_.wlock()->push_back(*req);
          }
          return true;
        });
  }

  // Receive a UDP packet on port and return the host interfaces it was sent to
  std::vector<InterfaceID> receive(
      PortID port,
      std::optional<VlanID> vlan,
      const folly::IPAddress& src,
      const folly::IPAddress& dst,
      size_t payloadLen = 0) {
    toHost_.wlock()->clear();
    auto mac = sw_->getState()->getInterfaces()->getNode(vrfIntf_)->getMac();
    auto pkt = utility::makeUDPTxPacket(
        [](uint32_t size) { return TxPacket::allocateTxPacket(size); },
        vlan,
        folly::MacAddress("02:00:00:00:00:99"),
        mac,
        src,
        dst,
        10000,
        20000,
        0,
        255,
        std::vector<uint8_t>(payloadLen, 0));
    handle_->rxPacket(pkt->buf()->clone(), PortDescriptor(port), vlan);
    return *toHost_.rlock();
  }

  std::vector<InterfaceID> receiveInVrf(const char* src, const char* dst) {
    return receive(
        vrfPort_, kVrfVlan, folly::IPAddress(src), folly::IPAddress(dst));
  }

  std::vector<InterfaceID> receiveInDefaultVrf(
      const char* src,
      const char* dst) {
    return receive(
        kDefaultVrfPort,
        kDefaultVrfVlan,
        folly::IPAddress(src),
        folly::IPAddress(dst));
  }

  // Receive on the VRF 0 port a VXLAN packet to vtep with VNI vni, carrying a
  // UDP packet from innerSrc to innerDst, and return the host interfaces the
  // inner packet was sent to
  std::vector<InterfaceID> receiveVxlan(
      const folly::IPAddress& vtep,
      uint32_t vni,
      const char* innerSrc,
      const char* innerDst,
      uint8_t innerTtl = 255,
      size_t innerPayloadLen = 0,
      uint8_t outerTtl = 255) {
    auto inner = utility::makeUDPTxPacket(
        [](uint32_t size) { return TxPacket::allocateTxPacket(size); },
        std::nullopt,
        kPeerMac,
        vrfIntfMac(),
        folly::IPAddress(innerSrc),
        folly::IPAddress(innerDst),
        10000,
        20000,
        0,
        innerTtl,
        std::vector<uint8_t>(innerPayloadLen, 0));
    return receiveVxlanFrame(
        vtep,
        vni,
        std::vector<uint8_t>(
            inner->buf()->data(),
            inner->buf()->data() + inner->buf()->length()),
        0x08,
        8,
        outerTtl);
  }

  // As above, with the inner frame given as bytes, and the VXLAN header flags
  // and length
  std::vector<InterfaceID> receiveVxlanFrame(
      const folly::IPAddress& vtep,
      uint32_t vni,
      const std::vector<uint8_t>& innerFrame,
      uint8_t flags = 0x08,
      size_t headerLen = 8,
      uint8_t outerTtl = 255) {
    std::vector<uint8_t> payload{
        flags,
        0,
        0,
        0,
        static_cast<uint8_t>(vni >> 16),
        static_cast<uint8_t>(vni >> 8),
        static_cast<uint8_t>(vni),
        0};
    payload.resize(headerLen);
    payload.insert(payload.end(), innerFrame.begin(), innerFrame.end());
    auto pkt = utility::makeUDPTxPacket(
        [](uint32_t size) { return TxPacket::allocateTxPacket(size); },
        kDefaultVrfVlan,
        kPeerMac,
        vrfIntfMac(),
        folly::IPAddress(vtep.isV4() ? "1.1.1.2" : "1::2"),
        vtep,
        50000,
        cfg::switch_config_constants::kVxlanDefaultPort(),
        0,
        outerTtl,
        payload);
    // Padded to the minimum Ethernet frame length, as on the wire
    auto frame = pkt->buf()->clone();
    frame->coalesce();
    constexpr size_t kMinFrameLen = 64;
    if (frame->length() < kMinFrameLen) {
      auto padded = folly::IOBuf::create(kMinFrameLen);
      memcpy(padded->writableData(), frame->data(), frame->length());
      memset(
          padded->writableData() + frame->length(),
          0,
          kMinFrameLen - frame->length());
      padded->append(kMinFrameLen);
      frame = std::move(padded);
    }
    toHost_.wlock()->clear();
    toHostVlans_.wlock()->clear();
    handle_->rxPacket(
        std::move(frame), PortDescriptor(kDefaultVrfPort), kDefaultVrfVlan);
    return *toHost_.rlock();
  }

  // Make vtep the local VTEP of the VXLAN tunnel
  void setVtep(const folly::IPAddress& vtep) {
    sw_->updateStateBlocking("set VTEP", [&](auto in) {
      auto state = in->clone();
      for (const auto& [matcher, tunnels] :
           std::as_const(*in->getVxlanTunnels())) {
        auto tunnel = tunnels->getNode("vxlantunnel0")->clone();
        tunnel->setSrcIP(vtep);
        state->getVxlanTunnels()->modify(&state)->updateNode(
            tunnel, HwSwitchMatcher(matcher));
      }
      return state;
    });
  }

  // An inner Ethernet header to the VRF interface, followed by body
  std::vector<uint8_t> innerEthFrame(
      uint16_t etherType,
      const std::vector<uint8_t>& body) {
    std::vector<uint8_t> frame;
    for (auto mac : {vrfIntfMac(), kPeerMac}) {
      frame.insert(frame.end(), mac.bytes(), mac.bytes() + 6);
    }
    frame.push_back(etherType >> 8);
    frame.push_back(etherType & 0xff);
    frame.insert(frame.end(), body.begin(), body.end());
    return frame;
  }

  folly::MacAddress vrfIntfMac() {
    return sw_->getState()->getInterfaces()->getNode(kVrfIntf)->getMac();
  }

  static inline const folly::MacAddress kPeerMac{"02:00:00:00:00:99"};

  std::vector<NeighborRequest> requestsFor(const char* target) {
    auto ip = folly::IPAddress(target);
    std::vector<NeighborRequest> out;
    auto requests = requests_.rlock();
    for (const auto& req : *requests) {
      if (req.target == ip) {
        out.push_back(req);
      }
    }
    return out;
  }

  // Wait for at least count requests for target, all sent out of vlan
  void expectRequests(const char* target, VlanID vlan, size_t count = 1) {
    WITH_RETRIES_N_TIMED(100, std::chrono::milliseconds(50), {
      EXPECT_EVENTUALLY_GE(requestsFor(target).size(), count) << target;
    });
    for (const auto& req : requestsFor(target)) {
      EXPECT_EQ(req.vlan, vlan) << target;
    }
  }

  // Send an L3 packet from the host out of intf, as the TUN path does
  void sendFromHost(InterfaceID intf, const char* dst) {
    auto dstIp = folly::IPAddress(dst);
    auto src = dstIp.isV4() ? folly::IPAddress("10.0.55.1")
                            : folly::IPAddress("2401:db00:2110:3055::1");
    auto pkt = utility::makeUDPTxPacket(
        [](uint32_t size) { return TxPacket::allocateTxPacket(size); },
        kVrfVlan,
        folly::MacAddress("02:00:00:00:00:99"),
        folly::MacAddress("02:00:00:00:00:98"),
        src,
        dstIp,
        10000,
        20000);
    // Strip the L2 header (with VLAN tag), keeping it as headroom
    pkt->buf()->trimStart(18);
    sw_->sendL3Packet(std::move(pkt), intf);
  }

  void addRoute(RouterID vrf, const std::string& prefix, const char* nhop) {
    auto cidr = folly::IPAddress::createNetwork(prefix);
    RouteNextHopSet nhops{
        UnresolvedNextHop(folly::IPAddress(nhop), UCMP_DEFAULT_WEIGHT)};
    auto updater = sw_->getRouteUpdater();
    updater.addRoute(
        vrf,
        cidr.first,
        cidr.second,
        ClientID::BGPD,
        RouteNextHopEntry(nhops, AdminDistance::EBGP));
    updater.program();
  }

  // Route to a remote VTEP, resolved in the next level through a route in
  // VRF 0
  void addVxlanRoute(
      const std::string& prefix,
      const char* vtep,
      RouterID vrf = kTestVrf,
      int level = 1) {
    auto cidr = folly::IPAddress::createNetwork(prefix);
    RouteNextHopSet nhops{UnresolvedNextHop(
        folly::IPAddress(vtep),
        UCMP_DEFAULT_WEIGHT,
        std::nullopt,
        std::nullopt,
        std::nullopt,
        std::nullopt,
        {},
        TunnelType::VXLAN,
        "vxlantunnel0",
        std::nullopt,
        NextHopRole::PRIMARY,
        RouterID(0))};
    auto updater = sw_->getRouteUpdater();
    updater.addRoute(
        vrf,
        cidr.first,
        cidr.second,
        ClientID::BGPD,
        RouteNextHopEntry(nhops, AdminDistance::EBGP),
        std::nullopt,
        level);
    updater.program();
  }

  void runProbe(const char* nexthop) {
    auto* evb = sw_->getBackgroundEvb();
    folly::Baton<> done;
    evb->runInFbossEventBaseThread([&] {
      ResolvedNextHopProbe probe(
          sw_,
          evb,
          ResolvedNextHop(
              folly::IPAddress(nexthop), kVrfIntf, UCMP_DEFAULT_WEIGHT));
      static_cast<folly::AsyncTimeout&>(probe).timeoutExpired();
      done.post();
    });
    done.wait();
  }

  cfg::SwitchConfig config_;
  InterfaceID vrfIntf_;
  std::unique_ptr<HwTestHandle> handle_;
  SwSwitch* sw_{nullptr};
  MockTunManager* tunMgr_{nullptr};
  PortID vrfPort_{0};
  folly::Synchronized<std::vector<InterfaceID>> toHost_;
  folly::Synchronized<std::vector<std::optional<VlanID>>> toHostVlans_;
  folly::Synchronized<std::vector<NeighborRequest>> requests_;
  folly::Synchronized<std::vector<TimeExceeded>> timeExceeded_;
  folly::Synchronized<std::vector<PacketTooBig>> packetTooBig_;
};

class VrfPuntPathPortIntfTest : public VrfPuntPathTest {
 protected:
  void SetUp() override {
    setUpSwitch(testConfigAWithPortInterfaces(), kPortVrfIntf);
  }

  // Wait for at least one request for target, all sent out of port
  void expectRequestsOutOfPort(const char* target, PortID port) {
    WITH_RETRIES_N_TIMED(100, std::chrono::milliseconds(50), {
      EXPECT_EVENTUALLY_GE(requestsFor(target).size(), 1) << target;
    });
    for (const auto& req : requestsFor(target)) {
      EXPECT_EQ(req.port, port) << target;
    }
  }
};

using IntfIDs = std::vector<InterfaceID>;
} // namespace

// After SetUp (testConfigA):
//   intf 1:  VLAN 1, port 1, VRF 0
//            10.0.0.1/24, 192.168.0.1/24, 2401:db00:2110:3001::1/64, fe80::/64
//   intf 55: VLAN 55, vrfPort_, VRF 1001
//            10.0.55.1/24, 192.168.55.1/24, 2401:db00:2110:3055::1/64,
//            169.254.0.0/16

// A packet to a switch address reaches the host only when it is received in
// that address's VRF, and delivery follows the interface across VRF moves
TEST_F(VrfPuntPathTest, LocalDelivery) {
  const IntfIDs toVrfIntf{kVrfIntf};
  const IntfIDs toDefaultIntf{kDefaultVrfIntf};
  EXPECT_EQ(receiveInVrf("10.0.55.10", "10.0.55.1"), toVrfIntf);
  EXPECT_EQ(
      receiveInVrf("2401:db00:2110:3055::10", "2401:db00:2110:3055::1"),
      toVrfIntf);
  // v4 link-local address of intf 55
  EXPECT_EQ(receiveInVrf("169.254.0.10", "169.254.0.0"), toVrfIntf);
  EXPECT_EQ(receiveInDefaultVrf("10.0.0.10", "10.0.0.1"), toDefaultIntf);
  EXPECT_EQ(
      receiveInDefaultVrf("2401:db00:2110:3001::10", "2401:db00:2110:3001::1"),
      toDefaultIntf);

  EXPECT_TRUE(receiveInVrf("10.0.55.10", "10.0.0.1").empty());
  EXPECT_TRUE(receiveInVrf("2401:db00:2110:3055::10", "2401:db00:2110:3001::1")
                  .empty());
  EXPECT_TRUE(receiveInDefaultVrf("10.0.0.10", "10.0.55.1").empty());
  EXPECT_TRUE(
      receiveInDefaultVrf("2401:db00:2110:3001::10", "2401:db00:2110:3055::1")
          .empty());
  EXPECT_TRUE(receiveInDefaultVrf("169.254.0.10", "169.254.0.0").empty());

  sw_->updateInterfaceVrfs({{kVrfIntf, RouterID(0)}});
  EXPECT_EQ(receiveInVrf("10.0.55.10", "10.0.55.1"), toVrfIntf);
  EXPECT_EQ(receiveInDefaultVrf("10.0.0.10", "10.0.55.1"), toVrfIntf);
}

// A transit packet to an unresolved destination resolves its host or next hop
// in the ingress VRF, never through routes of another VRF
TEST_F(VrfPuntPathTest, GleanInVrf) {
  addRoute(kTestVrf, "100.1.1.0/24", "10.0.55.30");
  addRoute(kTestVrf, "2001:db8:300::/64", "2401:db00:2110:3055::30");
  receiveInVrf("10.0.55.10", "10.0.55.20");
  receiveInVrf("2401:db00:2110:3055::10", "2401:db00:2110:3055::20");
  receiveInVrf("10.0.55.10", "100.1.1.1");
  receiveInVrf("2401:db00:2110:3055::10", "2001:db8:300::1");
  expectRequests("10.0.55.20", kVrfVlan);
  expectRequests("2401:db00:2110:3055::20", kVrfVlan);
  expectRequests("10.0.55.30", kVrfVlan);
  expectRequests("2401:db00:2110:3055::30", kVrfVlan);

  // Hosts only VRF 0 reaches: no request. VRF 0 punts queued after them are a
  // barrier showing they were handled.
  receiveInVrf("10.0.55.10", "10.0.0.20");
  receiveInVrf("2401:db00:2110:3055::10", "2401:db00:2110:3001::20");
  receiveInDefaultVrf("10.0.0.10", "10.0.0.21");
  receiveInDefaultVrf("2401:db00:2110:3001::10", "2401:db00:2110:3001::21");
  expectRequests("10.0.0.21", kDefaultVrfVlan);
  expectRequests("2401:db00:2110:3001::21", kDefaultVrfVlan);
  EXPECT_TRUE(requestsFor("10.0.0.20").empty());
  EXPECT_TRUE(requestsFor("2401:db00:2110:3001::20").empty());
}

// A packet the host sends out of a VRF interface resolves its destination or
// next hop in that VRF
TEST_F(VrfPuntPathTest, HostPacketResolvesInVrf) {
  addRoute(kTestVrf, "2001:db8:400::/64", "2401:db00:2110:3055::40");
  sendFromHost(kVrfIntf, "10.0.55.40");
  sendFromHost(kVrfIntf, "2001:db8:400::1");
  expectRequests("10.0.55.40", kVrfVlan);
  expectRequests("2401:db00:2110:3055::40", kVrfVlan);
}

// Retries and next hop probes go out of the neighbor's interface, including
// for link-local neighbors that every interface reaches
TEST_F(VrfPuntPathTest, NeighborProbesOnInterfaceInVrf) {
  auto* updater = sw_->getNeighborUpdater();
  updater->resolveArpForIntf(
      kVrfIntf, folly::IPAddressV4("10.0.55.10"), vrfPort_);
  updater->resolveNdpForIntf(
      kVrfIntf, folly::IPAddressV6("2401:db00:2110:3055::10"), vrfPort_);
  updater->resolveNdpForIntf(
      kVrfIntf, folly::IPAddressV6("fe80::10"), vrfPort_);
  expectRequests("10.0.55.10", kVrfVlan, 2);
  expectRequests("2401:db00:2110:3055::10", kVrfVlan, 2);
  expectRequests("fe80::10", kVrfVlan, 2);

  runProbe("10.0.55.20");
  runProbe("2401:db00:2110:3055::20");
  runProbe("fe80::20");
  expectRequests("10.0.55.20", kVrfVlan);
  expectRequests("2401:db00:2110:3055::20", kVrfVlan);
  expectRequests("fe80::20", kVrfVlan);
}

// Requests go out of only the given interface, and only for targets it reaches
TEST_F(VrfPuntPathTest, NeighborRequestOnGivenInterface) {
  auto intf = sw_->getState()->getInterfaces()->getNode(kVrfIntf);
  IPv6Handler::sendMulticastNeighborSolicitation(
      sw_, intf, folly::IPAddressV6("fe80::30"));
  expectRequests("fe80::30", kVrfVlan);
  EXPECT_EQ(requestsFor("fe80::30").size(), 1);

  ArpHandler::sendArpRequest(sw_, intf, folly::IPAddressV4("10.0.0.30"));
  IPv6Handler::sendMulticastNeighborSolicitation(
      sw_, intf, folly::IPAddressV6("2401:db00:2110:3001::30"));
  EXPECT_TRUE(requestsFor("10.0.0.30").empty());
  EXPECT_TRUE(requestsFor("2401:db00:2110:3001::30").empty());
}

// After SetUp (testConfigAWithPortInterfaces):
//   intf 6001: port 1, VRF 0, 100.0.1.1/24, 2601:db00:2110:3001::1/64
//   intf 6002: port 2, VRF 1001, 100.0.2.1/24, 2601:db00:2110:3002::1/64

// On a port interface, glean, retries and link-local requests go out of the
// interface's port, and targets it cannot reach get no request
TEST_F(VrfPuntPathPortIntfTest, NeighborRequestsOutOfPort) {
  receive(
      kPortVrfPort,
      std::nullopt,
      folly::IPAddress("100.0.2.10"),
      folly::IPAddress("100.0.2.20"));
  receive(
      kPortVrfPort,
      std::nullopt,
      folly::IPAddress("2601:db00:2110:3002::10"),
      folly::IPAddress("2601:db00:2110:3002::20"));
  auto* updater = sw_->getNeighborUpdater();
  updater->resolveArpForIntf(
      kPortVrfIntf, folly::IPAddressV4("100.0.2.30"), kPortVrfPort);
  updater->resolveNdpForIntf(
      kPortVrfIntf,
      folly::IPAddressV6("2601:db00:2110:3002::30"),
      kPortVrfPort);
  updater->resolveNdpForIntf(
      kPortVrfIntf, folly::IPAddressV6("fe80::30"), kPortVrfPort);
  for (auto target :
       {"100.0.2.20",
        "2601:db00:2110:3002::20",
        "100.0.2.30",
        "2601:db00:2110:3002::30",
        "fe80::30"}) {
    expectRequestsOutOfPort(target, kPortVrfPort);
  }

  auto intf = sw_->getState()->getInterfaces()->getNode(kPortVrfIntf);
  ArpHandler::sendArpRequest(sw_, intf, folly::IPAddressV4("100.0.1.40"));
  IPv6Handler::sendMulticastNeighborSolicitation(
      sw_, intf, folly::IPAddressV6("2601:db00:2110:3001::40"));
  EXPECT_TRUE(requestsFor("100.0.1.40").empty());
  EXPECT_TRUE(requestsFor("2601:db00:2110:3001::40").empty());
}

// A packet the host sends to an overlay route resolves the VRF 0 next hop of
// its remote VTEP, or a connected VTEP itself. An unreachable VTEP gets no
// request; the requests queued after it show it was handled.
TEST_F(VrfPuntPathTest, HostPacketResolvesUnderlayNeighbor) {
  addRoute(RouterID(0), "1.1.5.5/32", "10.0.0.40");
  addRoute(RouterID(0), "1::5/128", "2401:db00:2110:3001::40");
  addVxlanRoute("2001:db8:500::/64", "1.1.5.5");
  addVxlanRoute("100.5.5.0/24", "1::5");
  addVxlanRoute("2001:db8:600::/64", "10.0.0.50");
  addVxlanRoute("100.8.8.0/24", "1.1.8.8");
  sendFromHost(kVrfIntf, "100.8.8.1");
  sendFromHost(kVrfIntf, "2001:db8:500::1");
  sendFromHost(kVrfIntf, "100.5.5.1");
  sendFromHost(kVrfIntf, "2001:db8:600::1");
  expectRequests("10.0.0.40", kDefaultVrfVlan);
  expectRequests("2401:db00:2110:3001::40", kDefaultVrfVlan);
  expectRequests("10.0.0.50", kDefaultVrfVlan);
  EXPECT_TRUE(requestsFor("1.1.8.8").empty());
}

// A punted packet to an overlay route resolves the underlay neighbor too, in
// the ARP and NDP glean paths
TEST_F(VrfPuntPathTest, GleanResolvesUnderlayNeighbor) {
  addRoute(RouterID(0), "1.1.7.7/32", "10.0.0.70");
  addRoute(RouterID(0), "1::7/128", "2401:db00:2110:3001::70");
  addVxlanRoute("100.7.7.0/24", "1.1.7.7");
  addVxlanRoute("2001:db8:700::/64", "1::7");
  receiveInVrf("10.0.55.10", "100.7.7.1");
  receiveInVrf("2401:db00:2110:3055::10", "2001:db8:700::1");
  expectRequests("10.0.0.70", kDefaultVrfVlan);
  expectRequests("2401:db00:2110:3001::70", kDefaultVrfVlan);
}

// Three levels of routes resolve down to the VRF 0 next hop, for host and
// punted packets. Looping routes get no request; the requests queued after
// them show they were handled.
TEST_F(VrfPuntPathTest, ResolvesThroughEveryLevel) {
  addRoute(RouterID(0), "1.1.9.9/32", "10.0.0.90");
  addVxlanRoute("2.2.9.9/32", "1.1.9.9", RouterID(0), 1);
  addVxlanRoute("100.9.9.0/24", "2.2.9.9", kTestVrf, 2);
  addRoute(RouterID(0), "1::9/128", "2401:db00:2110:3001::90");
  addVxlanRoute("2::9/128", "1::9", RouterID(0), 1);
  addVxlanRoute("2001:db8:900::/64", "2::9", kTestVrf, 2);
  addVxlanRoute("3.3.9.9/32", "4.4.9.9", RouterID(0), 1);
  addRoute(RouterID(0), "4.4.9.9/32", "3.3.9.9");
  addVxlanRoute("100.8.9.0/24", "3.3.9.9", kTestVrf, 2);
  sendFromHost(kVrfIntf, "100.8.9.1");
  sendFromHost(kVrfIntf, "100.9.9.1");
  receiveInVrf("2401:db00:2110:3055::10", "2001:db8:900::1");
  expectRequests("10.0.0.90", kDefaultVrfVlan);
  expectRequests("2401:db00:2110:3001::90", kDefaultVrfVlan);
  EXPECT_TRUE(requestsFor("3.3.9.9").empty());
  EXPECT_TRUE(requestsFor("4.4.9.9").empty());
}

// The fallback source address of ICMP errors stays in the ingress VRF
TEST_F(VrfPuntPathTest, AnyIntfIpInVrf) {
  auto state = sw_->getState();
  auto vrfIntf = state->getInterfaces()->getNode(kVrfIntf);
  auto defaultIntf = state->getInterfaces()->getNode(kDefaultVrfIntf);
  EXPECT_TRUE(vrfIntf->hasAddress(getAnyIntfIP(state, kTestVrf)));
  EXPECT_TRUE(vrfIntf->hasAddress(getAnyIntfIPv6(state, kTestVrf)));
  EXPECT_TRUE(defaultIntf->hasAddress(getAnyIntfIP(state, RouterID(0))));
  EXPECT_TRUE(defaultIntf->hasAddress(getAnyIntfIPv6(state, RouterID(0))));
  VrfEntry emptyVrf;
  emptyVrf.vrfId() = 1002;
  sw_->addVrfs({emptyVrf});
  EXPECT_THROW(getAnyIntfIP(sw_->getState(), RouterID(1002)), FbossError);
  EXPECT_THROW(getAnyIntfIPv6(sw_->getState(), RouterID(1002)), FbossError);
}

// A VXLAN packet to the local VTEP that reaches the CPU is decapsulated and
// its inner packet handled in the VRF of its VNI: delivered to that VRF's
// interface, resolved in that VRF, or answered with an ICMP error from it
TEST_F(VrfPuntPathTest, VxlanPuntInOverlayVrf) {
  const IntfIDs toVrfIntf{kVrfIntf};
  EXPECT_EQ(receiveVxlan(kVtep, kVni, "10.0.55.10", "10.0.55.1"), toVrfIntf);
  // The inner frame is untagged, so the host must not strip a VLAN tag
  EXPECT_EQ(
      *toHostVlans_.rlock(), std::vector<std::optional<VlanID>>{std::nullopt});
  // Not across VRFs, not for an unknown VNI, and not decapsulated when sent to
  // an address that is not a local VTEP
  EXPECT_TRUE(receiveVxlan(kVtep, kVni, "10.0.55.10", "10.0.0.1").empty());
  EXPECT_TRUE(receiveVxlan(kVtep, kVni + 1, "10.0.55.10", "10.0.55.1").empty());
  EXPECT_TRUE(
      receiveVxlan(folly::IPAddress("1.1.1.3"), kVni, "10.0.55.10", "10.0.55.1")
          .empty());

  receiveVxlan(kVtep, kVni, "10.0.55.10", "10.0.55.20");
  expectRequests("10.0.55.20", kVrfVlan);

  receiveVxlan(kVtep, kVni, "10.0.55.10", "100.1.1.1", 1);
  auto errors = *timeExceeded_.rlock();
  ASSERT_EQ(errors.size(), 1);
  EXPECT_EQ(errors[0].src, folly::IPAddress("10.0.55.1"));
  EXPECT_EQ(errors[0].vlan, kVrfVlan);

  // IPv6 inner packets, and an IPv6 VTEP
  EXPECT_EQ(
      receiveVxlan(
          kVtep, kVni, "2401:db00:2110:3055::10", "2401:db00:2110:3055::1"),
      toVrfIntf);
  EXPECT_TRUE(
      receiveVxlan(
          kVtep, kVni, "2401:db00:2110:3055::10", "2401:db00:2110:3001::1")
          .empty());
  receiveVxlan(
      kVtep, kVni, "2401:db00:2110:3055::10", "2401:db00:2110:3055::20");
  expectRequests("2401:db00:2110:3055::20", kVrfVlan);
  receiveVxlan(kVtep, kVni, "2401:db00:2110:3055::10", "2001:db8:500::1", 1);
  errors = *timeExceeded_.rlock();
  ASSERT_EQ(errors.size(), 2);
  EXPECT_EQ(errors[1].src, folly::IPAddress("2401:db00:2110:3055::1"));
  EXPECT_EQ(errors[1].vlan, kVrfVlan);

  setVtep(kV6Vtep);
  EXPECT_EQ(
      receiveVxlan(
          kV6Vtep, kVni, "2401:db00:2110:3055::10", "2401:db00:2110:3055::1"),
      toVrfIntf);
  EXPECT_EQ(receiveVxlan(kV6Vtep, kVni, "10.0.55.10", "10.0.55.1"), toVrfIntf);
  EXPECT_TRUE(
      receiveVxlan(folly::IPAddress("1::3"), kVni, "10.0.55.10", "10.0.55.1")
          .empty());
}

// A decapsulated packet too big for its egress interface gets an ICMPv6 packet
// too big routed in its VRF: from a VLAN interface in the VRF to the router
// MAC, so it is encapsulated back to the sender. Other packets get it on their
// ingress VLAN, to the sender's MAC
TEST_F(VrfPuntPathTest, VxlanPuntPacketTooBigInOverlayVrf) {
  constexpr int kMtu = 1280;
  constexpr size_t kTooBig = 1400;
  sw_->updateStateBlocking("VRF intf MTU", [](auto in) {
    auto state = in->clone();
    state->getInterfaces()->getNode(kVrfIntf)->modify(&state)->setMtu(kMtu);
    return state;
  });
  const folly::IPAddress vrfIntfIp{"2401:db00:2110:3055::1"};
  auto expectPacketTooBig = [&](folly::MacAddress dstMac) {
    auto ptbs = packetTooBig_.exchange({});
    ASSERT_EQ(ptbs.size(), 1);
    EXPECT_EQ(ptbs[0].src, vrfIntfIp);
    EXPECT_EQ(ptbs[0].vlan, kVrfVlan);
    EXPECT_EQ(ptbs[0].dstMac, dstMac);
    EXPECT_EQ(ptbs[0].mtu, kMtu);
  };

  // To the switch, and routed to an unresolved neighbor
  for (const auto* dst :
       {"2401:db00:2110:3055::1", "2401:db00:2110:3055::20"}) {
    SCOPED_TRACE(dst);
    receiveVxlan(kVtep, kVni, "2401:db00:2110:3055::10", dst, 255, kTooBig);
    expectPacketTooBig(vrfIntfMac());
  }
  EXPECT_TRUE(requests_.rlock()->empty());
  // Not too big
  receiveVxlan(
      kVtep, kVni, "2401:db00:2110:3055::10", "2401:db00:2110:3055::1");
  EXPECT_TRUE(packetTooBig_.rlock()->empty());

  // Not decapsulated
  receive(
      vrfPort_,
      kVrfVlan,
      folly::IPAddress("2401:db00:2110:3055::10"),
      folly::IPAddress("2401:db00:2110:3055::20"),
      kTooBig);
  expectPacketTooBig(folly::MacAddress("02:00:00:00:00:99"));
}

// Malformed VXLAN packets to a local VTEP, and those with an unknown VNI or an
// unhandled inner packet, are dropped and counted; VXLAN packets to an address
// that is not a local VTEP are handled as other UDP packets
TEST_F(VrfPuntPathTest, VxlanPuntDropped) {
  const auto ipv4 = static_cast<uint16_t>(ETHERTYPE::ETHERTYPE_IPV4);
  const auto validInner = innerEthFrame(ipv4, std::vector<uint8_t>(40, 0x45));
  std::vector<uint8_t> taggedIpv4{0x00, 0x05, 0x08, 0x00};
  taggedIpv4.resize(taggedIpv4.size() + 40, 0x45);
  for (const auto& [vtep, nonVtep] :
       {std::pair{kVtep, folly::IPAddress("1.1.1.3")},
        std::pair{kV6Vtep, folly::IPAddress("1::3")}}) {
    SCOPED_TRACE(vtep.str());
    setVtep(vtep);
    auto expectDropped = [&](const std::vector<uint8_t>& innerFrame,
                             int bogus,
                             uint32_t vni = kVni,
                             uint8_t flags = 0x08,
                             size_t headerLen = 8) {
      CounterCache counters(sw_);
      EXPECT_TRUE(
          receiveVxlanFrame(vtep, vni, innerFrame, flags, headerLen).empty());
      counters.update();
      counters.checkDelta(SwitchStats::kCounterPrefix + "trapped.drops.sum", 1);
      counters.checkDelta(
          SwitchStats::kCounterPrefix + "trapped.bogus.sum", bogus);
    };
    // Truncated VXLAN header
    expectDropped({}, 1, kVni, 0x08, 4);
    // VNI not marked valid
    expectDropped(validInner, 1, kVni, 0x00);
    // Unknown VNI
    expectDropped(validInner, 0, kVni + 1);
    // Nothing after the VXLAN header
    expectDropped({}, 1);
    // Shorter than an Ethernet header
    expectDropped(std::vector<uint8_t>(10, 0), 1);
    // An Ethernet header only
    expectDropped(innerEthFrame(ipv4, {}), 1);
    // A truncated IPv4 header
    expectDropped(innerEthFrame(ipv4, std::vector<uint8_t>(10, 0x45)), 1);
    // A truncated IPv6 header
    expectDropped(
        innerEthFrame(
            static_cast<uint16_t>(ETHERTYPE::ETHERTYPE_IPV6),
            std::vector<uint8_t>(30, 0x60)),
        1);
    // Not IP
    expectDropped(
        innerEthFrame(
            static_cast<uint16_t>(ETHERTYPE::ETHERTYPE_ARP),
            std::vector<uint8_t>(28, 0)),
        0);
    // VLAN tagged IPv4
    expectDropped(
        innerEthFrame(
            static_cast<uint16_t>(ETHERTYPE::ETHERTYPE_VLAN), taggedIpv4),
        0);

    // Not a local VTEP: not decapsulated, and not dropped as malformed VXLAN
    CounterCache counters(sw_);
    EXPECT_TRUE(
        receiveVxlanFrame(nonVtep, kVni, innerEthFrame(ipv4, {}), 0x00, 4)
            .empty());
    counters.update();
    counters.checkDelta(SwitchStats::kCounterPrefix + "trapped.bogus.sum", 0);
  }
}

// A VXLAN packet to a switch address that is not a local VTEP is handled as
// any other UDP packet: delivered to the host, not decapsulated or dropped
TEST_F(VrfPuntPathTest, VxlanToNonVtepAddressIsUdp) {
  const IntfIDs toDefaultIntf{kDefaultVrfIntf};
  for (const auto& dst :
       {folly::IPAddress("10.0.0.1"),
        folly::IPAddress("2401:db00:2110:3001::1")}) {
    SCOPED_TRACE(dst.str());
    CounterCache counters(sw_);
    EXPECT_EQ(
        receiveVxlanFrame(
            dst,
            kVni,
            innerEthFrame(
                static_cast<uint16_t>(ETHERTYPE::ETHERTYPE_IPV4),
                std::vector<uint8_t>(40, 0x45))),
        toDefaultIntf);
    EXPECT_EQ(
        *toHostVlans_.rlock(),
        std::vector<std::optional<VlanID>>{kDefaultVrfVlan});
    counters.update();
    counters.checkDelta(SwitchStats::kCounterPrefix + "trapped.drops.sum", 0);
    counters.checkDelta(SwitchStats::kCounterPrefix + "trapped.bogus.sum", 0);
  }
}

// A transit VXLAN packet, to a VTEP that is not local, is handled as any other
// transit packet: its outer destination is resolved, not its inner one, and
// with an expired TTL it gets an ICMP time exceeded from the underlay
TEST_F(VrfPuntPathTest, VxlanTransitResolvesOuterDst) {
  addRoute(RouterID(0), "1.1.1.100/32", "10.0.0.60");
  addRoute(RouterID(0), "1::100/128", "2401:db00:2110:3001::60");
  // Remote VTEPs, connected and routed
  receiveVxlan(folly::IPAddress("10.0.0.50"), kVni, "10.0.55.10", "10.0.55.20");
  receiveVxlan(
      folly::IPAddress("2401:db00:2110:3001::50"),
      kVni,
      "2401:db00:2110:3055::10",
      "2401:db00:2110:3055::20");
  receiveVxlan(folly::IPAddress("1.1.1.100"), kVni, "10.0.55.10", "10.0.55.21");
  receiveVxlan(
      folly::IPAddress("1::100"),
      kVni,
      "2401:db00:2110:3055::10",
      "2401:db00:2110:3055::21");
  expectRequests("10.0.0.50", kDefaultVrfVlan);
  expectRequests("2401:db00:2110:3001::50", kDefaultVrfVlan);
  expectRequests("10.0.0.60", kDefaultVrfVlan);
  expectRequests("2401:db00:2110:3001::60", kDefaultVrfVlan);
  for (auto inner :
       {"10.0.55.20",
        "2401:db00:2110:3055::20",
        "10.0.55.21",
        "2401:db00:2110:3055::21"}) {
    EXPECT_TRUE(requestsFor(inner).empty()) << inner;
  }

  receiveVxlan(
      folly::IPAddress("10.0.0.50"),
      kVni,
      "10.0.55.10",
      "10.0.55.20",
      255,
      0,
      1);
  receiveVxlan(
      folly::IPAddress("2401:db00:2110:3001::50"),
      kVni,
      "2401:db00:2110:3055::10",
      "2401:db00:2110:3055::20",
      255,
      0,
      1);
  auto errors = *timeExceeded_.rlock();
  ASSERT_EQ(errors.size(), 2);
  EXPECT_EQ(errors[0].src, folly::IPAddress("10.0.0.1"));
  EXPECT_EQ(errors[0].vlan, kDefaultVrfVlan);
  EXPECT_EQ(errors[1].src, folly::IPAddress("2401:db00:2110:3001::1"));
  EXPECT_EQ(errors[1].vlan, kDefaultVrfVlan);
}
