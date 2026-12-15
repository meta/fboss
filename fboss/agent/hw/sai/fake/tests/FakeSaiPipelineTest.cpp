// Copyright (c) Meta Platforms, Inc. and affiliates.
//
// This source code is licensed under the BSD-style license found in the
// LICENSE file in the root directory of this source tree.

#include <gtest/gtest.h>

#include "fboss/agent/hw/sai/fake/FakeSai.h"
#include "fboss/agent/hw/sai/fake/FakeSaiParser.h"
#include "fboss/agent/hw/sai/fake/FakeSaiPipeline.h"

#include <folly/IPAddress.h>
#include <folly/MacAddress.h>
#include <folly/io/IOBuf.h>

#include <fmt/format.h>

#include <chrono>
#include <condition_variable>
#include <mutex>
#include <optional>
#include <set>

using namespace facebook::fboss;

namespace {

const folly::MacAddress kRouterMac{"02:00:00:00:00:01"};
const folly::MacAddress kHostMac{"00:11:22:33:44:55"};
const folly::MacAddress kHostMac2{"00:11:22:33:44:66"};
const folly::MacAddress kNbrMac{"00:aa:bb:cc:dd:ee"};
constexpr sai_object_id_t kSwitchId = 0;
constexpr sai_object_id_t kVr = 0;
constexpr sai_object_id_t kDefaultBridge = 0;

struct Pkt {
  folly::MacAddress dstMac{kRouterMac};
  folly::MacAddress srcMac{kHostMac};
  std::optional<uint16_t> vlan;
  uint16_t etherType{0x0800};
  folly::IPAddress srcIp{"10.0.1.1"};
  folly::IPAddress dstIp{"10.0.2.1"};
  uint8_t ttl{64};
  uint8_t proto{17};
  uint16_t srcPort{12345};
  uint16_t dstPort{80};
  uint8_t dscp{0};
  uint16_t arpOp{0};
  uint8_t icmpType{0};
  size_t payload{20};

  std::unique_ptr<folly::IOBuf> build() const {
    std::vector<uint8_t> b;
    auto put16 = [&](uint16_t v) {
      b.push_back(v >> 8);
      b.push_back(v & 0xFF);
    };
    b.insert(b.end(), dstMac.bytes(), dstMac.bytes() + 6);
    b.insert(b.end(), srcMac.bytes(), srcMac.bytes() + 6);
    if (vlan) {
      put16(0x8100);
      put16(*vlan);
    }
    bool ipv6 = etherType == 0x86DD;
    put16(etherType);
    size_t l3Start = b.size();
    if (etherType == 0x0806) {
      put16(1);
      put16(0x0800);
      b.push_back(6);
      b.push_back(4);
      put16(arpOp);
      b.resize(b.size() + 20, 0);
    } else if (etherType == 0x0800 || ipv6) {
      size_t l4Len = 8 + payload;
      if (!ipv6) {
        b.push_back(0x45);
        b.push_back(dscp << 2);
        put16(20 + l4Len);
        put16(0);
        put16(0);
        b.push_back(ttl);
        b.push_back(proto);
        put16(0);
      } else {
        b.push_back(0x60 | (dscp >> 2));
        b.push_back((dscp & 0x03) << 6);
        put16(0);
        put16(l4Len);
        b.push_back(proto);
        b.push_back(ttl);
      }
      auto src = srcIp.bytes();
      auto dst = dstIp.bytes();
      b.insert(b.end(), src, src + srcIp.byteCount());
      b.insert(b.end(), dst, dst + dstIp.byteCount());
      if (proto == 1 || proto == 58) {
        b.push_back(icmpType);
        b.push_back(0);
        put16(0);
        put16(0);
        put16(0);
      } else {
        put16(srcPort);
        put16(dstPort);
        put16(l4Len);
        put16(0);
      }
      b.resize(b.size() + payload, 0xAB);
    } else {
      b.resize(b.size() + 46, 0);
    }
    auto buf = folly::IOBuf::copyBuffer(b.data(), b.size());
    if (etherType == 0x0800) {
      recalcIPv4Checksum(*buf, l3Start);
    }
    return buf;
  }
};

} // namespace

class FakeSaiPipelineTest : public ::testing::Test {
 protected:
  void SetUp() override {
    sai_service_method_table_t smt;
    sai_api_initialize(0, &smt);
    fs_ = FakeSai::getInstance();
    fs_->initDataplane();
  }

  void TearDown() override {
    fs_->shutdownDataplane();
    FakeSai::clear();
    fs_->initialized = false;
  }

  FakeSaiPipeline& pipeline() {
    return *fs_->pipeline;
  }

  PipelineResult rx(sai_object_id_t port, const Pkt& pkt) {
    return pipeline().processPacket(port, pkt.build());
  }

  sai_object_id_t addPort() {
    auto port = fs_->portManager.create(
        std::vector<uint32_t>{nextLane_++}, uint32_t{100000});
    fs_->portManager.get(port).adminState = true;
    fs_->markForwardingDbDirty();
    return port;
  }

  sai_object_id_t addPortRif(
      sai_object_id_t portOrLag,
      sai_object_id_t vr = kVr,
      folly::MacAddress mac = kRouterMac) {
    auto rif = fs_->routeInterfaceManager.create(
        vr, portOrLag, SAI_ROUTER_INTERFACE_TYPE_PORT);
    fs_->routeInterfaceManager.get(rif).setSrcMac(mac);
    fs_->markForwardingDbDirty();
    return rif;
  }

  void addNeighbor(
      sai_object_id_t rif,
      const std::string& ip,
      folly::MacAddress mac = kNbrMac,
      sai_uint32_t encapIndex = 0,
      bool isLocal = true,
      bool noHostRoute = true,
      sai_uint32_t metadata = 0) {
    fs_->neighborManager.create(
        FakeNeighborEntry{kSwitchId, rif, folly::IPAddress(ip)},
        mac,
        metadata,
        encapIndex,
        isLocal,
        noHostRoute);
    fs_->markForwardingDbDirty();
  }

  sai_object_id_t addNextHop(
      sai_object_id_t rif,
      const std::string& ip,
      bool disableTtlDecrement = false) {
    auto nh = fs_->nextHopManager.create(
        SAI_NEXT_HOP_TYPE_IP,
        folly::IPAddress(ip),
        rif,
        std::vector<sai_uint32_t>{},
        disableTtlDecrement);
    fs_->markForwardingDbDirty();
    return nh;
  }

  void addRoute(
      const std::string& prefix,
      sai_object_id_t nextHop,
      sai_int32_t action = SAI_PACKET_ACTION_FORWARD,
      sai_object_id_t vr = kVr,
      sai_uint32_t metadata = 0) {
    FakeRouteEntry key{kSwitchId, vr, folly::IPAddress::createNetwork(prefix)};
    fs_->routeManager.create(key);
    auto& route = fs_->routeManager.get(key);
    route.nextHopId = nextHop;
    route.packetAction = action;
    route.metadata = metadata;
    fs_->markForwardingDbDirty();
  }

  sai_object_id_t addTrap(
      sai_hostif_trap_type_t type,
      sai_packet_action_t action = SAI_PACKET_ACTION_TRAP) {
    auto trap =
        fs_->hostIfTrapManager.create(type, action, 1u, sai_object_id_t{0});
    fs_->markForwardingDbDirty();
    return trap;
  }

  sai_object_id_t addBridgePort(
      sai_object_id_t portOrLag,
      sai_int32_t learningMode = SAI_BRIDGE_PORT_FDB_LEARNING_MODE_DISABLE) {
    auto bp = fs_->bridgeManager.createMember(
        kDefaultBridge,
        SAI_BRIDGE_PORT_TYPE_PORT,
        portOrLag,
        true,
        learningMode);
    fs_->markForwardingDbDirty();
    return bp;
  }

  sai_object_id_t addVlan(uint16_t vid) {
    auto vlan = fs_->vlanManager.create(vid);
    fs_->markForwardingDbDirty();
    return vlan;
  }

  void addVlanMember(sai_object_id_t vlan, sai_object_id_t bp, bool tagged) {
    auto member = fs_->vlanManager.createMember(vlan, vlan);
    auto& m = fs_->vlanManager.getMember(member);
    m.bridgePortId = bp;
    m.vlanTaggingMode =
        tagged ? SAI_VLAN_TAGGING_MODE_TAGGED : SAI_VLAN_TAGGING_MODE_UNTAGGED;
    fs_->markForwardingDbDirty();
  }

  void setPvid(sai_object_id_t port, uint16_t vid) {
    fs_->portManager.get(port).vlanId = vid;
    fs_->markForwardingDbDirty();
  }

  void addFdb(sai_object_id_t vlan, folly::MacAddress mac, sai_object_id_t bp) {
    fs_->fdbManager.create(
        FakeFdbEntry{kSwitchId, vlan, mac}, bp, SAI_FDB_ENTRY_TYPE_STATIC, 0u);
    fs_->markForwardingDbDirty();
  }

  sai_object_id_t addAclTable(sai_int32_t stage = SAI_ACL_STAGE_INGRESS) {
    auto table = fs_->aclTableManager.create(
        stage,
        std::vector<sai_int32_t>{},
        std::vector<sai_int32_t>{},
        false,
        false,
        false,
        false,
        false,
        false,
        false,
        false,
        false,
        false,
        false,
        false,
        false,
        false,
        false,
        false,
        false,
        false,
        false,
        false,
        false,
        false,
        false,
        false,
        false,
        false,
        false,
        false,
        false,
        false,
        false,
        std::vector<sai_int32_t>{},
        false,
        false,
        sai_object_id_t{0},
        sai_object_id_t{0},
        sai_object_id_t{0},
        sai_object_id_t{0},
        sai_object_id_t{0});
    if (stage == SAI_ACL_STAGE_INGRESS) {
      fs_->switchManager.get(kSwitchId).setIngressAcl(table);
    }
    fs_->markForwardingDbDirty();
    return table;
  }

  FakeAclEntry& addAclEntry(sai_object_id_t table, sai_uint32_t priority) {
    auto entryId = fs_->aclEntryManager.create(table);
    auto& entry = fs_->aclEntryManager.get(entryId);
    entry.priority = priority;
    fs_->markForwardingDbDirty();
    return entry;
  }

  // Two routed ports: traffic enters on in_ and is routed to out_.
  void setupRouted() {
    in_ = addPort();
    out_ = addPort();
    inRif_ = addPortRif(in_);
    outRif_ = addPortRif(out_, kVr, folly::MacAddress("02:00:00:00:00:02"));
    addNeighbor(outRif_, "10.0.2.2");
    nh_ = addNextHop(outRif_, "10.0.2.2");
    addRoute("10.0.2.0/24", nh_);
  }

  std::shared_ptr<FakeSai> fs_;
  uint32_t nextLane_{1};
  sai_object_id_t in_{}, out_{}, inRif_{}, outRif_{}, nh_{};
};

// --- Parser ---

TEST_F(FakeSaiPipelineTest, ParseIPv4Tcp) {
  Pkt p;
  p.proto = 6;
  p.dscp = 10;
  auto meta = parsePacket(*p.build());
  EXPECT_TRUE(meta.valid);
  EXPECT_TRUE(meta.isIPv4);
  EXPECT_EQ(meta.dstMac, kRouterMac);
  EXPECT_EQ(meta.dstIP, folly::IPAddress("10.0.2.1"));
  EXPECT_EQ(meta.ttl, 64);
  EXPECT_EQ(meta.dscp, 10);
  EXPECT_EQ(meta.l4SrcPort, 12345);
  EXPECT_EQ(meta.l4DstPort, 80);
  EXPECT_EQ(meta.l3Offset, 14);
}

TEST_F(FakeSaiPipelineTest, ParseIPv6AndVlan) {
  Pkt p;
  p.vlan = 100;
  p.etherType = 0x86DD;
  p.srcIp = folly::IPAddress("2001:db8::1");
  p.dstIp = folly::IPAddress("2001:db8:1::1");
  p.ttl = 7;
  auto meta = parsePacket(*p.build());
  EXPECT_TRUE(meta.isIPv6);
  EXPECT_TRUE(meta.vlanTagged);
  EXPECT_EQ(meta.vlanId, 100);
  EXPECT_EQ(meta.ttl, 7);
  EXPECT_EQ(meta.l3Offset, 18);
  EXPECT_EQ(meta.dstIP, folly::IPAddress("2001:db8:1::1"));
}

TEST_F(FakeSaiPipelineTest, ParseArpAndRunt) {
  Pkt arp;
  arp.etherType = 0x0806;
  arp.arpOp = 2;
  EXPECT_EQ(parsePacket(*arp.build()).arpOp, 2);
  auto runt = folly::IOBuf::copyBuffer("short", 5);
  EXPECT_FALSE(parsePacket(*runt).valid);
}

TEST_F(FakeSaiPipelineTest, ObjectTypeQuery) {
  auto port = addPort();
  auto rif = addPortRif(port);
  auto nh = addNextHop(rif, "10.0.0.1");
  EXPECT_EQ(sai_object_type_query(port), SAI_OBJECT_TYPE_PORT);
  EXPECT_EQ(sai_object_type_query(rif), SAI_OBJECT_TYPE_ROUTER_INTERFACE);
  EXPECT_EQ(sai_object_type_query(nh), SAI_OBJECT_TYPE_NEXT_HOP);
  EXPECT_EQ(
      sai_object_type_query(fs_->lagManager.create()), SAI_OBJECT_TYPE_LAG);
  EXPECT_NE(port, SAI_NULL_OBJECT_ID);
}
