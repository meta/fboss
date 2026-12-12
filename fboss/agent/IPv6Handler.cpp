/*
 *  Copyright (c) 2004-present, Facebook, Inc.
 *  All rights reserved.
 *
 *  This source code is licensed under the BSD-style license found in the
 *  LICENSE file in the root directory of this source tree. An additional grant
 *  of patent rights can be found in the PATENTS file in the same directory.
 *
 */
#include "fboss/agent/IPv6Handler.h"

#include <folly/MacAddress.h>
#include <folly/logging/xlog.h>
#include "fboss/agent/CpuLatencyManager.h"
#include "fboss/agent/DHCPv6Handler.h"
#include "fboss/agent/FibHelpers.h"
#include "fboss/agent/NeighborUpdater.h"
#include "fboss/agent/PacketLogger.h"
#include "fboss/agent/RxPacket.h"
#include "fboss/agent/SwSwitch.h"
#include "fboss/agent/SwitchStats.h"
#include "fboss/agent/TxPacket.h"
#include "fboss/agent/Utils.h"
#include "fboss/agent/gen-cpp2/switch_config_constants.h"
#include "fboss/agent/packet/Ethertype.h"
#include "fboss/agent/packet/ICMPHdr.h"
#include "fboss/agent/packet/IPv6Hdr.h"
#include "fboss/agent/packet/NDP.h"
#include "fboss/agent/packet/PktUtil.h"
#include "fboss/agent/packet/UDPHeader.h"
#include "fboss/agent/rib/RoutingInformationBase.h"
#include "fboss/agent/state/AggregatePort.h"
#include "fboss/agent/state/Interface.h"
#include "fboss/agent/state/InterfaceMap.h"
#include "fboss/agent/state/MySidMap.h"
#include "fboss/agent/state/NdpResponseTable.h"
#include "fboss/agent/state/Route.h"

#include "fboss/agent/state/StateDelta.h"
#include "fboss/agent/state/SwitchState.h"
#include "fboss/agent/state/Vlan.h"

DEFINE_bool(
    disable_icmp_error_response,
    false,
    "Disable sending icmp error response pkts in agent");

DEFINE_bool(
    disable_neighbor_solicitation,
    false,
    "Disable sending neighbor solicitation pkts in agent");

using folly::IPAddressV6;
using folly::MacAddress;
using folly::io::Cursor;
using folly::io::RWPrivateCursor;
using std::shared_ptr;
using std::unique_ptr;

namespace facebook::fboss {

namespace {

bool isRouterAdvertisementChanged(
    const Interface& oldIntf,
    const Interface& newIntf) {
  return oldIntf.getNdpConfig()->toThrift() !=
      newIntf.getNdpConfig()->toThrift() ||
      oldIntf.getAddresses()->toThrift() !=
      newIntf.getAddresses()->toThrift() ||
      oldIntf.getMtu() != newIntf.getMtu() ||
      oldIntf.getMac() != newIntf.getMac() ||
      oldIntf.getType() != newIntf.getType() ||
      oldIntf.getVlanIDHelper() != newIntf.getVlanIDHelper();
}

// True for a Neighbor Discovery (RFC 4861), SEcure Neighbor Discovery (SEND,
// RFC 3971) or Multicast Listener Discovery (MLD, RFC 2710 / RFC 3810) message
// behind IPv6 extension headers, or a chain ending in ICMPv6 too short to hold
// an ICMPv6 type. cursor points just after the fixed IPv6 header.
//
// No ND or SEND message needs an extension header, and extension headers are
// the known way to slip ND past RA-Guard style filters.
//
// MLD always carries a Hop-by-Hop Router Alert, so this is the form it
// arrives in. It is dropped with or without extension headers (see
// handleICMPv6Packet).
//
// A fragmented message is dropped by its first fragment, which carries the
// ICMPv6 type, or is malformed if it does not. Later fragments carry no type
// and go to the host, which cannot reassemble them without the first.
//
// RFC 6980, Section 5:
//   "Nodes MUST silently ignore the following Neighbor Discovery and SEcure
//   Neighbor Discovery messages if the packets carrying them include an IPv6
//   Fragmentation Header: Neighbor Solicitation, Neighbor Advertisement,
//   Router Solicitation, Router Advertisement, Redirect, Certification Path
//   Solicitation."
// SEND Certification Path Advertisement is not on that list, but FBOSS does not
// implement SEND, so both SEND messages are dropped with or without extension
// headers (see handleICMPv6Packet).
//
// RFC 7113, Section 3:
//   "RA-Guard must parse the entire IPv6 header chain present in the packet,
//   to identify whether the packet is a Router Advertisement message."
//   "If the layer-2 device is unable to identify whether the packet is a
//   Router Advertisement message or not (i.e., the packet is a fragment, and
//   the necessary information is missing), and the IPv6 Source Address of
//   the packet is a link-local address or the unspecified address (::), then
//   the RA-Guard implementation MUST block the packet."
bool isDroppedIcmpv6BehindExtensionHeaders(const IPv6Hdr& ipv6, Cursor cursor) {
  if (!ipv6.hasExtensionHeaders() ||
      ipv6.lastNextHeader() !=
          static_cast<uint8_t>(IP_PROTO::IP_PROTO_IPV6_ICMP)) {
    return false;
  }
  if (!cursor.canAdvance(ipv6.extensionHeadersLength + 1)) {
    return true;
  }
  cursor.skip(ipv6.extensionHeadersLength);
  switch (static_cast<ICMPv6Type>(cursor.read<uint8_t>())) {
    case ICMPv6Type::ICMPV6_TYPE_NDP_ROUTER_SOLICITATION:
    case ICMPv6Type::ICMPV6_TYPE_NDP_ROUTER_ADVERTISEMENT:
    case ICMPv6Type::ICMPV6_TYPE_NDP_NEIGHBOR_SOLICITATION:
    case ICMPv6Type::ICMPV6_TYPE_NDP_NEIGHBOR_ADVERTISEMENT:
    case ICMPv6Type::ICMPV6_TYPE_NDP_REDIRECT_MESSAGE:
    case ICMPv6Type::ICMPV6_TYPE_SEND_CERTIFICATION_PATH_SOLICITATION:
    case ICMPv6Type::ICMPV6_TYPE_SEND_CERTIFICATION_PATH_ADVERTISEMENT:
    case ICMPv6Type::ICMPV6_TYPE_MULTICAST_LISTENER_QUERY:
    case ICMPv6Type::ICMPV6_TYPE_MULTICAST_LISTENER_REPORT:
    case ICMPv6Type::ICMPV6_TYPE_MULTICAST_LISTENER_DONE:
    case ICMPv6Type::ICMPV6_TYPE_MULTICAST_LISTENER_DISCOVERY_REPORTS:
      return true;
    default:
      return false;
  }
}

// Source of an ICMPv6 error for a packet in vrf: the address of its ingress
// interface if that is in vrf, else any address in vrf, if any
std::optional<IPAddressV6> getIcmpV6ErrorSrcIp(
    const std::shared_ptr<SwitchState>& state,
    PortID srcPort,
    RouterID vrf) {
  auto ingressIntf = state->getInterfaceIDForPortIf(PortDescriptor(srcPort));
  if (ingressIntf && state->getInterfaceVrfs()->getVrf(*ingressIntf) == vrf) {
    try {
      return getSwitchIntfIPv6(state, *ingressIntf);
    } catch (const std::exception&) {
      // No IPv6 address: fall back below
    }
  }
  // Fall back to using a src IP of any interface in the VRF
  try {
    return getAnyIntfIPv6(state, vrf);
  } catch (const FbossError&) {
    return std::nullopt;
  }
}

} // namespace

IPv6Handler::IPv6Handler(SwSwitch* sw) : sw_(sw) {
  sw_->registerStateObserver(this, "IPv6Handler");
}
IPv6Handler::~IPv6Handler() {
  sw_->unregisterStateObserver(this);
}

template <typename BodyFn>
std::unique_ptr<TxPacket> createICMPv6Pkt(
    SwSwitch* sw,
    folly::MacAddress dstMac,
    folly::MacAddress srcMac,
    std::optional<VlanID> vlan,
    const folly::IPAddressV6& dstIP,
    const folly::IPAddressV6& srcIP,
    ICMPv6Type icmp6Type,
    ICMPv6Code icmp6Code,
    uint32_t bodyLength,
    BodyFn serializeBody) {
  IPv6Hdr ipv6(srcIP, dstIP);
  ipv6.trafficClass = kGetNetworkControlTrafficClass();
  ipv6.payloadLength = ICMPHdr::SIZE + bodyLength;
  ipv6.nextHeader = static_cast<uint8_t>(IP_PROTO::IP_PROTO_IPV6_ICMP);
  ipv6.hopLimit = 255;

  ICMPHdr icmp6(
      static_cast<uint8_t>(icmp6Type), static_cast<uint8_t>(icmp6Code), 0);

  uint32_t pktLen = icmp6.computeTotalLengthV6(bodyLength, vlan.has_value());
  auto pkt = sw->allocatePacket(pktLen);
  RWPrivateCursor cursor(pkt->buf());
  icmp6.serializeFullPacket(
      &cursor, dstMac, srcMac, vlan, ipv6, bodyLength, serializeBody);
  return pkt;
}

struct IPv6Handler::ICMPHeaders {
  folly::MacAddress dst;
  folly::MacAddress src;
  const IPv6Hdr* ipv6;
  const ICMPHdr* icmp6;
};

void IPv6Handler::stateUpdated(const StateDelta& delta) {
  for (const auto& entry : delta.getIntfsDelta()) {
    if (!entry.getOld()) {
      intfAdded(delta.newState().get(), entry.getNew().get());
    } else if (!entry.getNew()) {
      intfDeleted(entry.getOld().get());
    } else if (isRouterAdvertisementChanged(*entry.getOld(), *entry.getNew())) {
      // TODO: We could add an intfChanged() method to re-use the existing
      // IPv6RouteAdvertiser object.
      intfDeleted(entry.getOld().get());
      intfAdded(delta.newState().get(), entry.getNew().get());
    }
  }
  auto oldMySids = delta.getMySidsDelta().getOld();
  auto newMySids = delta.getMySidsDelta().getNew();
  if (oldMySids || newMySids) {
    if (!oldMySids || !newMySids || *oldMySids != *newMySids) {
      rebuildDecapMySidCache(delta.newState());
    }
  }
}

void IPv6Handler::rebuildDecapMySidCache(
    const std::shared_ptr<SwitchState>& state) {
  DecapMySidCache newCache;
  auto mySids = state->getMySids();
  if (mySids) {
    for (const auto& miter : std::as_const(*mySids)) {
      for (const auto& [_, mySid] : std::as_const(*miter.second)) {
        if (mySid->getType() == MySidType::DECAPSULATE_AND_LOOKUP) {
          auto [prefix, prefixLen] = mySid->getMySid();
          if (prefix.isV6()) {
            newCache.decapMySids.insert(prefix.asV6());
            newCache.decapMySidSubnets.insert(prefix.asV6(), prefixLen, true);
          }
        }
      }
    }
  }
  decapMySidCache_.swap(newCache);
}

bool IPv6Handler::raEnabled(const Interface* intf) const {
  return intf->routerAdvertisementSeconds() > 0;
}

void IPv6Handler::intfAdded(const SwitchState* state, const Interface* intf) {
  // If IPv6 router advertisement isn't enabled on this interface, ignore it.
  if (!raEnabled(intf)) {
    return;
  }

  IPv6RouteAdvertiser adv(sw_, state, intf);
  auto ret = routeAdvertisers_.emplace(intf->getID(), std::move(adv));
  CHECK(ret.second);
}

void IPv6Handler::intfDeleted(const Interface* intf) {
  if (!raEnabled(intf)) {
    return;
  }
  auto numErased = routeAdvertisers_.erase(intf->getID());
  CHECK_EQ(numErased, 1);
}

template <typename VlanOrIntfT>
void IPv6Handler::handlePacket(
    unique_ptr<RxPacket> pkt,
    MacAddress dst,
    MacAddress src,
    Cursor cursor,
    const std::shared_ptr<VlanOrIntfT>& vlanOrIntf) {
  auto vlanID = sw_->getVlanIDForTx(vlanOrIntf);
  auto vlanIDStr = vlanID.has_value()
      ? folly::to<std::string>(static_cast<int>(vlanID.value()))
      : "None";
  const uint32_t l3Len = pkt->getLength() - (cursor - Cursor(pkt->buf()));
  IPv6Hdr ipv6(cursor); // note: advances our cursor object
  XLOG(DBG4) << "IPv6 (" << l3Len
             << " bytes)"
                " port: "
             << pkt->getSrcPort() << " vlan: " << vlanIDStr
             << " src: " << ipv6.srcAddr.str() << " (" << src << ")"
             << " dst: " << ipv6.dstAddr.str() << " (" << dst << ")"
             << " nextHeader: " << static_cast<int>(ipv6.nextHeader);

  auto payloadLength = pkt->getLength() - (cursor - Cursor(pkt->buf()));
  if (ipv6.payloadLength > payloadLength) {
    sw_->portStats(pkt->getSrcPort())->pktBogus();
    XLOG(DBG3) << "Discarding pkt with invalid length field. length: " << " ("
               << ipv6.payloadLength << ")" << "payload length: " << " ("
               << payloadLength << ")" << " src: " << ipv6.srcAddr.str() << " ("
               << src << ")" << " dst: " << ipv6.dstAddr.str() << " (" << dst
               << ")";
    return;
  }

  // Additional data (such as FCS) may be appended after the IP payload, trim to
  // expected size of ipv6 payload
  cursor = Cursor(cursor, ipv6.payloadLength);

  // retrieve the current switch state
  auto state = sw_->getState();
  // Set for every packet in SwSwitch::handlePacket
  DCHECK(pkt->getVrf().has_value());
  const auto vrf = pkt->getVrf().value();
  PortID port = pkt->getSrcPort();

  // If the outer destination matches a cached DECAPSULATE_AND_LOOKUP
  // MySID address and the payload is an encapsulated IP packet, strip
  // the outer IPv6 header and re-inject the inner packet. This handles
  // the case where the ASIC failed to decap before punting to CPU.
  if (ipv6.nextHeader == static_cast<uint8_t>(IP_PROTO::IP_PROTO_IPV6) ||
      ipv6.nextHeader == static_cast<uint8_t>(IP_PROTO::IP_PROTO_IPV4)) {
    enum class DecapAction { NONE, DECAP, SUBNET_DROP };
    auto action = DecapAction::NONE;
    {
      auto cache = decapMySidCache_.rlock();
      if (!cache->decapMySids.empty()) {
        if (cache->decapMySids.count(ipv6.dstAddr)) {
          action = DecapAction::DECAP;
        } else {
          auto match = cache->decapMySidSubnets.longestMatch(
              ipv6.dstAddr, folly::IPAddressV6::bitCount());
          if (match != cache->decapMySidSubnets.end()) {
            action = DecapAction::SUBNET_DROP;
          }
        }
      }
    }
    if (action == DecapAction::DECAP) {
      XLOG(DBG3) << "SRv6 decap: stripping outer IPv6 header"
                 << " outer dst: " << ipv6.dstAddr.str();
      auto innerEtherType =
          (ipv6.nextHeader == static_cast<uint8_t>(IP_PROTO::IP_PROTO_IPV6))
          ? static_cast<uint16_t>(ETHERTYPE::ETHERTYPE_IPV6)
          : static_cast<uint16_t>(ETHERTYPE::ETHERTYPE_IPV4);
      size_t l2HeaderSize = pkt->getLength() - l3Len;
      PktUtil::decapsulatePacket(
          pkt->buf(), l2HeaderSize, IPv6Hdr::SIZE, innerEtherType);
      sw_->stats()->srv6DecapMySidToMe();
      sw_->packetReceived(std::move(pkt));
      return;
    } else if (action == DecapAction::SUBNET_DROP) {
      XLOG(DBG3) << "SRv6 non-last segment decap drop"
                 << " outer dst: " << ipv6.dstAddr.str();
      sw_->stats()->srv6NonLastSegmentDecapDrop();
      sw_->portStats(port)->pktDropped();
      return;
    }
  }

  // NOTE: DHCPv6 solicit packet from client has hoplimit set to 1,
  // we need to handle it before send the ICMPv6 TTL exceeded
  if (ipv6.nextHeader == static_cast<uint8_t>(IP_PROTO::IP_PROTO_UDP)) {
    Cursor udpCursor(cursor);
    UDPHeader udpHdr;
    if (!udpHdr.tryParse(&udpCursor, sw_->portStats(port))) {
      XLOG_EVERY_MS(ERR, 1000) << "failed to parse udp header";
      return;
    }
    XLOG(DBG4) << "DHCP UDP packet, source port :" << udpHdr.srcPort
               << " destination port: " << udpHdr.dstPort;
    if (udpHdr.dstPort == cfg::switch_config_constants::kVxlanDefaultPort() &&
        sw_->handleVxlanPacket(pkt, ipv6.dstAddr, udpCursor)) {
      return;
    }
    if (DHCPv6Handler::isForDHCPv6RelayOrServer(udpHdr)) {
      auto switchType = sw_->getSwitchInfoTable().l3SwitchType();
      if (switchType == cfg::SwitchType::VOQ) {
        // TODO(skhare)
        // Support DHCP packets for VOQ switches
        XLOG_EVERY_MS(DBG2, 5000)
            << "Dropping DHCPv6 pkt for VOQ switches, Not Supported yet";
        return;
      } else {
        DHCPv6Handler::handlePacket(
            sw_, std::move(pkt), src, dst, ipv6, udpHdr, udpCursor, vlanOrIntf);
        return;
      }
    }
  }

  // Get the Interface to which this packet should be forwarded in host
  // TODO: Only if v6 address has been assigned to an interface. For link local
  // address that is supposed to be generated by default, we do not handle it
  // now.
  std::shared_ptr<Interface> intf{nullptr};
  auto interfaceMap = state->getInterfaces();
  if (ipv6.dstAddr.isMulticast()) {
    // If packet is received on a lag member port, ensure that
    // LAG is in forwarding state
    if (!AggregatePort::isIngressValid(state, pkt)) {
      XLOG_EVERY_MS(DBG2, 5000)
          << "Dropping multicast ipv6 pkt ingressing on disabled agg member port "
          << pkt->getSrcPort();
      return;
    }

    // Forward multicast packet directly to corresponding host interface
    // and let Linux handle it. In software we consume ICMPv6 Multicast
    // packets for function of NDP protocol, rest all are forwarded to host.
    auto intfIDOpt = state->getInterfaceIDForPortIf(PortDescriptor(port));
    if (intfIDOpt) {
      intf = state->getInterfaces()->getNodeIf(intfIDOpt.value());
    }
  } else if (ipv6.dstAddr.isLinkLocal()) {
    // If srcPort == CPU port, this packet was injected by self, and then
    // trapped back via RX callback. We don't need to handle self injected
    // packets, so sete intf = nullptr;
    // However, these might be packts
    // However, we would still trigger neighbor solicitation
    // (resolveDestAndHandlePacket) if the destination IP is not already
    // resolved.
    if (port == PortID(0)) {
      intf = nullptr;
    } else {
      // Forward link-local packet directly to corresponding host interface
      // provided desAddr is assigned to that interface.
      auto intfIDOpt = state->getInterfaceIDForPortIf(PortDescriptor(port));
      if (intfIDOpt) {
        intf = state->getInterfaces()->getNodeIf(intfIDOpt.value());
      }
      if (intf && !(intf->hasAddress(ipv6.dstAddr))) {
        intf = nullptr;
      }
    }
  } else {
    // Else loopup host interface based on destAddr
    const auto iter =
        sw_->getAddrToLocalIntfMap().find(std::make_pair(vrf, ipv6.dstAddr));
    if (iter != sw_->getAddrToLocalIntfMap().end()) {
      intf = interfaceMap->getNodeIf(iter->second);
    }
  }

  // If the packet is destined to us, accept packets
  // with a hop limit of 1. Else we need to forward
  // this packet so the hop limit should be at least 1
  auto minHopLimit = intf ? 0 : 1;
  if (FLAGS_send_icmp_time_exceeded && ipv6.hopLimit <= minHopLimit) {
    XLOG(DBG4) << "Rx IPv6 Packet with hop limit exceeded";
    sw_->portStats(port)->pktDropped();
    sw_->portStats(port)->ipv6HopExceeded();
    // Look up cpu mac from switchInfo
    auto switchId = sw_->getScopeResolver()->scope(port).switchId();
    MacAddress cpuMac =
        sw_->getHwAsicTable()->getHwAsicIf(switchId)->getAsicMac();
    if (auto tx = getIcmpV6ErrorTx(*pkt, vlanID, cpuMac, cpuMac, vrf)) {
      sendICMPv6TimeExceeded(
          port, tx->vlan, tx->dst, tx->src, ipv6, cursor, vrf);
    }
    return;
  }

  if (intf) {
    // packets destined for us
    // Anything not handled by the controller, we will forward it to the host,
    // i.e. ping, ssh, bgp...
    if (ipv6.hopLimit == 1) {
      sw_->stats()->ipv6HopLimit1Mine();
    }
    if (isDroppedIcmpv6BehindExtensionHeaders(ipv6, cursor)) {
      XLOG_EVERY_MS(WARNING, 1000)
          << "Dropping ICMPv6 ND, SEND or MLD packet to me with extension "
          << "headers, port: " << port << " src: " << ipv6.srcAddr.str()
          << " dst: " << ipv6.dstAddr.str();
      sw_->portStats(port)->pktDropped();
      return;
    }
    if (ipv6.payloadLength > intf->getMtu()) {
      // Generate PTB as interface to dst intf has MTU smaller than payload
      if (auto tx = getIcmpV6ErrorTx(*pkt, vlanID, src, dst, vrf)) {
        sendICMPv6PacketTooBig(
            port,
            tx->vlan,
            tx->dst,
            tx->src,
            ipv6,
            intf->getMtu(),
            cursor,
            vrf);
      }
      sw_->portStats(port)->pktDropped();
      return;
    }
    // NDP is handled on the ingress interface, so not for decapsulated packets
    if (!pkt->isDecapsulated() &&
        ipv6.nextHeader == static_cast<uint8_t>(IP_PROTO::IP_PROTO_IPV6_ICMP)) {
      pkt = handleICMPv6Packet(
          std::move(pkt), dst, src, ipv6, cursor, vlanOrIntf);
      if (pkt == nullptr) {
        // packet has been handled
        return;
      }
    }

    if (sw_->sendPacketToHost(intf->getID(), std::move(pkt))) {
      sw_->portStats(port)->pktToHost(l3Len);
    } else {
      sw_->portStats(port)->pktDropped();
    }
    return;
  }

  // Don't send solicitations for multicast or broadcast addresses.
  if (!ipv6.dstAddr.isMulticast() && !ipv6.dstAddr.isLinkLocalBroadcast()) {
    // If IP is not multicast or linklocal broadcast, we need to resolve the IP
    // for this packet.
    // TODO: Add rate limiting so we don't generate too many requests for the
    // same IP.  Following the rules in RFC 4861 should be sufficient.
    resolveDestAndHandlePacket(ipv6, std::move(pkt), dst, src, cursor, vrf);
  }
}

// Explicit instantiation to avoid linker errors
// https://isocpp.org/wiki/faq/templates#separate-template-fn-defn-from-decl
template void IPv6Handler::handlePacket<Vlan>(
    unique_ptr<RxPacket> pkt,
    MacAddress dst,
    MacAddress src,
    Cursor cursor,
    const std::shared_ptr<Vlan>& vlanOrIntf);

template void IPv6Handler::handlePacket<Interface>(
    unique_ptr<RxPacket> pkt,
    MacAddress dst,
    MacAddress src,
    Cursor cursor,
    const std::shared_ptr<Interface>& vlanOrIntf);

template <typename VlanOrIntfT>
unique_ptr<RxPacket> IPv6Handler::handleICMPv6Packet(
    unique_ptr<RxPacket> pkt,
    MacAddress dst,
    MacAddress src,
    const IPv6Hdr& ipv6,
    Cursor cursor,
    const std::shared_ptr<VlanOrIntfT>& vlanOrIntf) {
  ICMPHdr icmp6(cursor); // note: advances our cursor object

  // Validate the checksum, and drop the packet if it is not valid
  if (!icmp6.validateChecksum(ipv6, cursor)) {
    XLOG(DBG3) << "bad ICMPv6 checksum";
    sw_->portStats(pkt)->pktDropped();
    return nullptr;
  }

  ICMPHeaders hdr{dst, src, &ipv6, &icmp6};
  ICMPv6Type type = static_cast<ICMPv6Type>(icmp6.type);
  switch (type) {
    case ICMPv6Type::ICMPV6_TYPE_NDP_ROUTER_SOLICITATION:
      handleRouterSolicitation(std::move(pkt), hdr, cursor);
      return nullptr;
    case ICMPv6Type::ICMPV6_TYPE_NDP_ROUTER_ADVERTISEMENT:
      handleRouterAdvertisement(std::move(pkt), hdr, cursor);
      return nullptr;
    case ICMPv6Type::ICMPV6_TYPE_NDP_NEIGHBOR_SOLICITATION:
      handleNeighborSolicitation(std::move(pkt), hdr, cursor, vlanOrIntf);
      return nullptr;
    case ICMPv6Type::ICMPV6_TYPE_NDP_NEIGHBOR_ADVERTISEMENT:
      handleNeighborAdvertisement(std::move(pkt), hdr, cursor, vlanOrIntf);
      return nullptr;
    case ICMPv6Type::ICMPV6_TYPE_NDP_REDIRECT_MESSAGE:
      sw_->portStats(pkt)->ipv6NdpPkt();
      // TODO: Do we need to bother handling this yet?
      sw_->portStats(pkt)->pktDropped();
      return nullptr;
    case ICMPv6Type::ICMPV6_TYPE_SEND_CERTIFICATION_PATH_SOLICITATION:
    case ICMPv6Type::ICMPV6_TYPE_SEND_CERTIFICATION_PATH_ADVERTISEMENT:
      // FBOSS does not implement SEcure Neighbor Discovery (RFC 3971).
      sw_->portStats(pkt)->pktDropped();
      return nullptr;
    case ICMPv6Type::ICMPV6_TYPE_MULTICAST_LISTENER_QUERY:
    case ICMPv6Type::ICMPV6_TYPE_MULTICAST_LISTENER_REPORT:
    case ICMPv6Type::ICMPV6_TYPE_MULTICAST_LISTENER_DONE:
    case ICMPv6Type::ICMPV6_TYPE_MULTICAST_LISTENER_DISCOVERY_REPORTS:
      // FBOSS does not do IP multicast routing or MLD snooping, and the host
      // is not a multicast router, so nothing on the switch consumes MLD.
      sw_->portStats(pkt)->pktDropped();
      return nullptr;
    case ICMPv6Type::ICMPV6_TYPE_CPU_LATENCY_PROBE:
      if (auto* mgr = sw_->getCpuLatencyManager()) {
        mgr->handlePacket(std::move(pkt));
      }
      return nullptr;
    default:
      break;
  }

  return pkt;
}

void IPv6Handler::handleRouterSolicitation(
    unique_ptr<RxPacket> pkt,
    const ICMPHeaders& hdr,
    Cursor cursor) {
  sw_->portStats(pkt)->ipv6NdpPkt();
  if (!checkNdpPacket(hdr, pkt.get())) {
    return;
  }

  cursor.skip(4); // 4 reserved bytes

  auto intfIDOpt = sw_->getState()->getInterfaceIDForPortIf(
      PortDescriptor(pkt->getSrcPort()));
  auto intf = intfIDOpt
      ? sw_->getState()->getInterfaces()->getNodeIf(intfIDOpt.value())
      : nullptr;
  if (!intf) {
    sw_->portStats(pkt)->pktDropped();
    return;
  }

  MacAddress dstMac = hdr.src;
  try {
    auto ndpOptions = NDPOptions(cursor);
    if (ndpOptions.sourceLinkLayerAddress) {
      dstMac = *ndpOptions.sourceLinkLayerAddress;
    }
  } catch (const HdrParseError& e) {
    XLOG(WARNING) << e.what();
    sw_->portStats(pkt)->pktDropped();
    return;
  }

  // Send the response
  IPAddressV6 dstIP = hdr.ipv6->srcAddr;
  if (dstIP.isZero()) {
    dstIP = IPAddressV6("ff01::1");
  }

  XLOG(DBG4) << "sending router advertisement in response to solicitation from "
             << dstIP.str() << " (" << dstMac << ")";

  uint32_t pktLen = IPv6RouteAdvertiser::getPacketSize(intf.get());
  auto resp = sw_->allocatePacket(pktLen);
  RWPrivateCursor respCursor(resp->buf());
  IPv6RouteAdvertiser::createAdvertisementPacket(
      sw_, intf.get(), &respCursor, dstMac, dstIP);
  XLOG(DBG4) << PktUtil::hexDump(resp->buf());
  // Based on the router solicidtation and advertisement mechanism, the
  // advertisement should send back to who request such solicidation. Besides,
  // right now, only servers send RSW router solicidation. It's kinda safe to
  // send router advertisement back to the src port.
  sw_->sendNetworkControlPacketAsync(
      std::move(resp), PortDescriptor::fromRxPacket(*pkt.get()));
}

void IPv6Handler::handleRouterAdvertisement(
    unique_ptr<RxPacket> pkt,
    const ICMPHeaders& hdr,
    Cursor /*cursor*/) {
  sw_->portStats(pkt)->ipv6NdpPkt();
  if (!checkNdpPacket(hdr, pkt.get())) {
    return;
  }

  if (!hdr.ipv6->srcAddr.isLinkLocal()) {
    XLOG(DBG6) << "bad IPv6 router advertisement: source address must be "
                  "link-local: "
               << hdr.ipv6->srcAddr;
    sw_->portStats(pkt)->ipv6NdpBad();
    return;
  }

  XLOG(DBG3) << "dropping IPv6 router advertisement from " << hdr.ipv6->srcAddr;
  sw_->portStats(pkt)->pktDropped();
}

template <typename VlanOrIntfT>
void IPv6Handler::handleNeighborSolicitation(
    unique_ptr<RxPacket> pkt,
    const ICMPHeaders& hdr,
    Cursor cursor,
    const std::shared_ptr<VlanOrIntfT>& vlanOrIntf) {
  auto vlanID = sw_->getVlanIDForTx(vlanOrIntf);
  auto vlanIDStr = vlanID.has_value()
      ? folly::to<std::string>(static_cast<int>(vlanID.value()))
      : "None";

  sw_->portStats(pkt)->ipv6NdpPkt();
  if (!checkNdpPacket(hdr, pkt.get())) {
    return;
  }

  cursor.skip(4); // 4 reserved bytes
  IPAddressV6 targetIP = PktUtil::readIPv6(&cursor);
  if (targetIP.isMulticast()) {
    XLOG(DBG4) << "bad IPv6 neighbor solicitation request: target is "
                  "multicast: "
               << targetIP;
    sw_->portStats(pkt)->ipv6NdpBad();
    return;
  }
  XLOG(DBG4) << "got neighbor solicitation for " << targetIP.str();

  auto state = sw_->getState();

  if (!vlanOrIntf) {
    XLOG(DBG5) << "invalid vlan or interface " << vlanIDStr
               << ", drop the packet on port: " << pkt->getSrcPort();
    sw_->portStats(pkt)->pktDropped();
    return;
  }

  // exctract NDP options to update cache only  with value of
  // Source LinkLayer Address option, if present
  NDPOptions ndpOptions;
  try {
    ndpOptions.tryParse(cursor);
  } catch (const HdrParseError& e) {
    XLOG(DBG6) << e.what();
    sw_->portStats(pkt)->ipv6NdpBad();
    return;
  }

  auto type = ICMPv6Type::ICMPV6_TYPE_NDP_NEIGHBOR_SOLICITATION;

  if ((!ndpOptions.sourceLinkLayerAddress.has_value() &&
       hdr.ipv6->dstAddr.isMulticast()) ||
      (ndpOptions.sourceLinkLayerAddress.has_value() &&
       hdr.ipv6->srcAddr.isZero())) {
    /* rfc 4861 -  must not be included when the source IP address is the
      unspecified address.  must be included in multicast solicitations a
    */
    XLOG(DBG6) << "bad IPv6 neighbor solicitation request:"
               << " either multicast solicitation is missing source link layer"
               << " option or notification has source link layer address but"
               << " source is unspecified";
    sw_->portStats(pkt)->ipv6NdpBad();
    return;
  }

  if (!AggregatePort::isIngressValid(state, pkt)) {
    XLOG(DBG2) << "Dropping invalid NS ingressing on port " << pkt->getSrcPort()
               << " on vlan " << vlanIDStr << " for " << targetIP;

    return;
  }

  auto entry = vlanOrIntf->getNdpResponseTable()->getEntry(targetIP);
  auto srcPortDescriptor = PortDescriptor::fromRxPacket(*pkt.get());
  if (ndpOptions.sourceLinkLayerAddress.has_value()) {
    /* rfc 4861 - if the source address is not the unspecified address and,
    on link layers that have addresses, the solicitation includes a Source
    Link-Layer Address option, then the recipient should create or update
    the Neighbor Cache entry for the IP Source Address of the solicitation.
    */
    if (!entry) {
      // if this IP address not is in NDP response table.
      receivedNdpNotMine(
          vlanOrIntf,
          hdr.ipv6->srcAddr,
          ndpOptions.sourceLinkLayerAddress.value(),
          srcPortDescriptor,
          type,
          0);
      return;
    }

    receivedNdpMine(
        vlanOrIntf,
        hdr.ipv6->srcAddr,
        ndpOptions.sourceLinkLayerAddress.value(),
        srcPortDescriptor,
        type,
        0);
  }
  // TODO: It might be nice to support duplicate address detection, and track
  // whether our IP is tentative or not.

  // Send the response. To reply the neighbor solicitation, we can use the
  // src port of such packet to send back the neighbor advertisement.
  if (entry) {
    sendNeighborAdvertisement(
        vlanID,
        entry->getMac(),
        targetIP,
        hdr.src,
        hdr.ipv6->srcAddr,
        srcPortDescriptor);
  } else {
    XLOG(DBG2) << "Dropping NS ingressing on port " << pkt->getSrcPort()
               << " on vlan " << vlanIDStr << " for " << targetIP
               << " due to missing mac ";
  }
}

template <typename VlanOrIntfT>
void IPv6Handler::handleNeighborAdvertisement(
    unique_ptr<RxPacket> pkt,
    const ICMPHeaders& hdr,
    Cursor cursor,
    const std::shared_ptr<VlanOrIntfT>& vlanOrIntf) {
  sw_->portStats(pkt)->ipv6NdpPkt();
  if (!checkNdpPacket(hdr, pkt.get())) {
    return;
  }

  auto flags = cursor.read<uint32_t>();
  IPAddressV6 targetIP = PktUtil::readIPv6(&cursor);

  MacAddress targetMac = hdr.src;
  try {
    auto ndpOptions = NDPOptions(cursor);
    if (ndpOptions.targetLinkLayerAddress) {
      targetMac = *ndpOptions.targetLinkLayerAddress;
    }
  } catch (const HdrParseError& e) {
    XLOG(DBG3) << e.what();
    sw_->portStats(pkt)->ipv6NdpBad();
    return;
  }

  if (targetMac.isMulticast() || targetMac.isBroadcast()) {
    XLOG(DBG3) << "ignoring IPv6 neighbor advertisement for " << targetIP
               << "with multicast MAC " << targetMac;
    sw_->portStats(pkt)->pktDropped();
    return;
  }
  if (pkt->getSrcPort() == PortID(0)) {
    XLOG(DBG2) << "ignoring IPv6 neighbor advertisement for " << targetIP
               << " received from cpu port";
    sw_->portStats(pkt)->pktDropped();
    return;
  }

  if (!vlanOrIntf) {
    // Hmm, we don't actually have this VLAN configured.
    // Perhaps the state has changed since we received the packet.
    sw_->portStats(pkt)->pktDropped();
    return;
  }

  if (!AggregatePort::isIngressValid(sw_->getState(), pkt, true)) {
    // drop NDP advertisement packets when LAG port is not up,
    // otherwise, NDP entry would be created for this down port,
    // and confuse later neighbor/next hop resolution logics
    auto vlanID = sw_->getVlanIDForTx(vlanOrIntf);
    auto vlanIDStr = vlanID.has_value()
        ? folly::to<std::string>(static_cast<int>(vlanID.value()))
        : "None";
    XLOG(DBG2) << "Dropping invalid neighbor advertisement ingressing on port "
               << pkt->getSrcPort() << " on vlan " << vlanIDStr << " for "
               << targetIP;
    sw_->portStats(pkt)->pktDropped();
    return;
  }

  XLOG(DBG4) << "got neighbor advertisement for " << targetIP << " ("
             << targetMac << ")";

  auto type = ICMPv6Type::ICMPV6_TYPE_NDP_NEIGHBOR_ADVERTISEMENT;

  const auto& dstIP = hdr.ipv6->dstAddr;
  /*
   * Unsolicited nbr adv are sent to mcast (typically all nodes mcast) address.
   * RFC (rfc2461)  explicitly allows for unsolicited ndp advertisments
   */
  if (!dstIP.isMulticast()) {
    // Check to see if this IP address is in our NDP response table.
    auto entry = vlanOrIntf->getNdpResponseTable()->getEntry(hdr.ipv6->dstAddr);
    if (!entry) {
      receivedNdpNotMine(
          vlanOrIntf,
          targetIP,
          hdr.src,
          PortDescriptor::fromRxPacket(*pkt.get()),
          type,
          flags);
      return;
    }
  }

  receivedNdpMine(
      vlanOrIntf,
      targetIP,
      hdr.src,
      PortDescriptor::fromRxPacket(*pkt.get()),
      type,
      flags);
}

void IPv6Handler::sendICMPv6TimeExceeded(
    PortID srcPort,
    std::optional<VlanID> srcVlan,
    MacAddress dst,
    MacAddress src,
    IPv6Hdr& v6Hdr,
    folly::io::Cursor cursor,
    RouterID vrf) {
  if (FLAGS_disable_icmp_error_response) {
    XLOG(DBG4)
        << "skipping sending icmpv6 time exceeded since icmp error response generation is disabled";
    return;
  }
  auto state = sw_->getState();

  /*
   * The payload of ICMPv6TimeExceeded consists of:
   *  - The unused field of the ICMP header;
   *  - The original IPv6 header and its payload.
   */
  uint32_t icmpPayloadLength = (uint32_t)ICMPHdr::ICMPV6_UNUSED_LEN +
      (uint32_t)IPv6Hdr::SIZE + cursor.totalLength();
  // This payload and the IPv6/ICMPv6 headers must fit the IPv6 MTU
  icmpPayloadLength = std::min(
      icmpPayloadLength,
      (uint32_t)IPV6_MIN_MTU - (uint32_t)IPv6Hdr::SIZE -
          (uint32_t)ICMPHdr::SIZE);

  auto serializeBody = [&](RWPrivateCursor* sendCursor) {
    // ICMPv6 unused field
    sendCursor->writeBE<uint32_t>(static_cast<uint32_t>(0));
    v6Hdr.serialize(sendCursor);
    auto remainingLength =
        icmpPayloadLength - ICMPHdr::ICMPV6_UNUSED_LEN - IPv6Hdr::SIZE;
    sendCursor->push(cursor, remainingLength);
  };

  auto srcIp = getIcmpV6ErrorSrcIp(state, srcPort, vrf);
  if (!srcIp) {
    XLOG_EVERY_MS(ERR, 5000) << "No IPv6 address in VRF " << vrf
                             << " to send ICMPv6 time exceeded from, dropping";
    return;
  }

  auto icmpPkt = createICMPv6Pkt(
      sw_,
      dst,
      src,
      srcVlan,
      v6Hdr.srcAddr,
      *srcIp,
      ICMPv6Type::ICMPV6_TYPE_TIME_EXCEEDED,
      ICMPv6Code::ICMPV6_CODE_TIME_EXCEEDED_HOPLIMIT_EXCEEDED,
      icmpPayloadLength,
      serializeBody);

  auto srcVlanStr = srcVlan.has_value()
      ? folly::to<std::string>(static_cast<int>(srcVlan.value()))
      : "None";
  XLOG(DBG4) << "sending ICMPv6 Time Exceeded with srcMac  " << src
             << " dstMac: " << dst << " vlan: " << srcVlanStr
             << " dstIp: " << v6Hdr.srcAddr.str() << " srcIP: " << srcIp->str()
             << " bodyLength: " << icmpPayloadLength;
  sw_->sendPacketSwitchedAsync(std::move(icmpPkt));
}

void IPv6Handler::sendICMPv6PacketTooBig(
    PortID srcPort,
    std::optional<VlanID> srcVlan,
    folly::MacAddress dst,
    folly::MacAddress src,
    IPv6Hdr& v6Hdr,
    int expectedMtu,
    folly::io::Cursor cursor,
    RouterID vrf) {
  if (FLAGS_disable_icmp_error_response) {
    XLOG(DBG4)
        << "skipping sending icmpv6 time exceeded since icmp error response generation is disabled";
    return;
  }
  auto state = sw_->getState();

  // payload serialization function
  // 4 bytes expected MTU + ipv6 header + as much payload as possible to fit MTU
  // this is upper limit of bodyLength
  uint32_t bodyLengthLimit = IPV6_MIN_MTU - ICMPHdr::computeTotalLengthV6(0);
  // this is when we add the whole input L3 packet
  uint32_t fullPacketLength = (uint32_t)ICMPHdr::ICMPV6_MTU_LEN +
      (uint32_t)IPv6Hdr::SIZE + cursor.totalLength();
  auto bodyLength = std::min(bodyLengthLimit, fullPacketLength);

  auto serializeBody = [&](RWPrivateCursor* sendCursor) {
    sendCursor->writeBE<uint32_t>(static_cast<uint32_t>(expectedMtu));
    v6Hdr.serialize(sendCursor);
    auto remainingLength =
        bodyLength - IPv6Hdr::SIZE - ICMPHdr::ICMPV6_UNUSED_LEN;
    sendCursor->push(cursor, remainingLength);
  };

  auto srcIp = getIcmpV6ErrorSrcIp(state, srcPort, vrf);
  if (!srcIp) {
    XLOG_EVERY_MS(ERR, 5000) << "No IPv6 address in VRF " << vrf
                             << " to send ICMPv6 packet too big from, dropping";
    return;
  }
  auto icmpPkt = createICMPv6Pkt(
      sw_,
      dst,
      src,
      srcVlan,
      v6Hdr.srcAddr,
      *srcIp,
      ICMPv6Type::ICMPV6_TYPE_PACKET_TOO_BIG,
      ICMPv6Code::ICMPV6_CODE_PACKET_TOO_BIG,
      bodyLength,
      serializeBody);

  auto srcVlanStr = srcVlan.has_value()
      ? folly::to<std::string>(static_cast<int>(srcVlan.value()))
      : "None";
  XLOG(DBG4) << "sending ICMPv6 Packet Too Big with srcMac  " << src
             << " dstMac: " << dst << " vlan: " << srcVlanStr
             << " dstIp: " << v6Hdr.srcAddr.str() << " srcIP: " << srcIp->str()
             << " bodyLength: " << bodyLength;
  sw_->sendPacketSwitchedAsync(std::move(icmpPkt));
  sw_->portStats(srcPort)->pktTooBig();
}

std::optional<IPv6Handler::IcmpV6ErrorTx> IPv6Handler::getIcmpV6ErrorTx(
    const RxPacket& pkt,
    const std::optional<VlanID>& vlan,
    folly::MacAddress dst,
    folly::MacAddress src,
    RouterID vrf) const {
  if (!pkt.isDecapsulated()) {
    return IcmpV6ErrorTx{vlan, dst, src};
  }
  // A decapsulated packet's sender is behind a tunnel, so the error is routed
  // in its VRF from a VLAN interface in that VRF
  auto txIntf = getVlanIntfInVrf(sw_->getState(), vrf);
  if (!txIntf) {
    XLOG_EVERY_MS(DBG2, 5000)
        << "No VLAN interface in VRF " << vrf << " to send ICMPv6 error out of";
    return std::nullopt;
  }
  auto switchId = sw_->getScopeResolver()->scope(pkt.getSrcPort()).switchId();
  auto cpuMac = sw_->getHwAsicTable()->getHwAsicIf(switchId)->getAsicMac();
  return IcmpV6ErrorTx{sw_->getVlanIDForTx(txIntf), txIntf->getMac(), cpuMac};
}

bool IPv6Handler::checkNdpPacket(const ICMPHeaders& hdr, const RxPacket* pkt)
    const {
  // Validation common for all NDP packets
  if (hdr.ipv6->hopLimit != 255) {
    XLOG(DBG3) << "bad IPv6 NDP request (" << hdr.icmp6->type
               << "): hop limit should be 255, received value is "
               << static_cast<int>(hdr.ipv6->hopLimit);
    sw_->portStats(pkt)->ipv6NdpBad();
    return false;
  }
  if (hdr.icmp6->code != 0) {
    XLOG(DBG3) << "bad IPv6 NDP request (" << hdr.icmp6->type
               << "): code should be 0, received value is " << hdr.icmp6->code;
    sw_->portStats(pkt)->ipv6NdpBad();
    return false;
  }

  return true;
}

void IPv6Handler::sendMulticastNeighborSolicitation(
    SwSwitch* sw,
    const std::shared_ptr<Interface>& intf,
    const IPAddressV6& targetIP,
    const MacAddress& srcMac) {
  if (FLAGS_disable_neighbor_updates) {
    XLOG(DBG4)
        << "skipping sending neighbor solicitation since neighbor updates are disabled";
    return;
  }

  if (!sw->isFullyInitialized()) {
    XLOG(DBG2) << " Dropping L3 packet since device not ready";
    return;
  }

  if (!intf->canReachAddress(targetIP)) {
    XLOG(DBG0) << "Interface " << intf->getID() << " cannot reach " << targetIP;
    return;
  }

  IPAddressV6 solicitedNodeAddr = targetIP.getSolicitedNodeAddress();
  MacAddress dstMac = MacAddress::createMulticast(solicitedNodeAddr);
  // For now, we always use our link local IP as the source.
  IPAddressV6 srcIP(IPAddressV6::LINK_LOCAL, srcMac);

  NDPOptions ndpOptions;
  ndpOptions.sourceLinkLayerAddress.emplace(srcMac);

  auto vlanID = sw->getVlanIDForTx(intf);
  std::optional<PortDescriptor> portDescriptor{std::nullopt};
  if (auto portID = getInterfacePort(sw->getState(), intf)) {
    portDescriptor = PortDescriptor(*portID);
  }

  auto portDescriptorStr =
      portDescriptor.has_value() ? portDescriptor.value().str() : "None";
  auto vlanIDStr = vlanID.has_value()
      ? folly::to<std::string>(static_cast<int>(vlanID.value()))
      : "None";
  XLOG(DBG4) << "sending neighbor solicitation for " << targetIP << " on vlan "
             << vlanIDStr << " solicitedNodeAddr: " << solicitedNodeAddr.str()
             << " using port: " << portDescriptorStr;

  sendNeighborSolicitation(
      sw,
      solicitedNodeAddr,
      dstMac,
      srcIP,
      srcMac,
      targetIP,
      vlanID,
      portDescriptor,
      ndpOptions,
      sw->getTxSwitchIds(intf, sw->getState()));
}

/* unicast neighbor solicitation */
void IPv6Handler::sendUnicastNeighborSolicitation(
    SwSwitch* sw,
    const folly::IPAddressV6& targetIP,
    const folly::MacAddress& targetMac,
    const folly::IPAddressV6& srcIP,
    const folly::MacAddress& srcMac,
    const std::optional<VlanID>& vlanID,
    const PortDescriptor& portDescriptor) {
  auto portToSend{portDescriptor};

  if (FLAGS_disable_neighbor_updates) {
    XLOG(DBG4)
        << "skipping sending neighbor solicitation since neighbor updates are disabled";
    return;
  }
  if (FLAGS_disable_neighbor_solicitation) {
    XLOG(DBG4)
        << "skipping sending neighbor solicitation since flag disable_neighbor_solicitation set to true";
    return;
  }

  if (!sw->isFullyInitialized()) {
    XLOG(DBG2) << " Dropping L3 packet since device not ready";
    return;
  }

  auto state = sw->getState();

  InterfaceID intfID;
  switch (portDescriptor.type()) {
    case PortDescriptor::PortType::PHYSICAL:
      intfID = sw->getState()->getInterfaceIDForPort(portDescriptor);
      break;
    case PortDescriptor::PortType::AGGREGATE:
      intfID = sw->getState()->getInterfaceIDForPort(portDescriptor);
      break;
    case PortDescriptor::PortType::SYSTEM_PORT:
      auto physPortID = getPortID(portDescriptor.sysPortID(), sw->getState());
      portToSend = PortDescriptor(physPortID);
      intfID = sw->getState()->getInterfaceIDForPort(portToSend);
  }

  if (!Interface::isIpAttached(targetIP, intfID, state)) {
    auto intf = state->getInterfaces()->getNodeIf(intfID);
    XLOG(DBG2) << "unicast neighbor solicitation not sent, neighbor address: "
               << targetIP << " for interface:" << intfID << " ("
               << (intf ? intf->getAddresses()->size() : 0)
               << " addresses configured on interface)";
    return;
  }

  XLOG(DBG4) << "sending unicast neighbor solicitation to " << targetIP << "("
             << targetMac << ")" << " on interface " << intfID << " from "
             << srcIP << "(" << srcMac
             << ")  portDescriptor:" << portDescriptor.str()
             << " portToSend: " << portToSend.str();

  return sendNeighborSolicitation(
      sw, targetIP, targetMac, srcIP, srcMac, targetIP, vlanID, portToSend);
}

void IPv6Handler::sendMulticastNeighborSolicitation(
    SwSwitch* sw,
    const std::shared_ptr<Interface>& intf,
    const IPAddressV6& targetIP) {
  sendMulticastNeighborSolicitation(sw, intf, targetIP, intf->getMac());
}

void IPv6Handler::resolveDestAndHandlePacket(
    IPv6Hdr hdr,
    unique_ptr<RxPacket> pkt,
    MacAddress dst,
    MacAddress src,
    Cursor cursor,
    RouterID vrf) {
  // Right now this either responds with PTB or generate neighbor soliciations
  auto ingressPort = pkt->getSrcPort();
  auto vlanID = pkt->getSrcVlanIf();
  auto targetIP = hdr.dstAddr;
  auto state = sw_->getState();

  if (vlanID.has_value()) {
    auto ingressInterface =
        state->getInterfaces()->getInterfaceInVlanIf(vlanID.value());
    if (!ingressInterface) {
      // Received packed on unknown VLAN
      return;
    }
  }

  auto routeAndNextHops =
      sw_->getRib()->getRouteAndNextHops(targetIP, vrf, false /* normalized */);
  if (!routeAndNextHops || !routeAndNextHops->first->isResolved()) {
    sw_->portStats(ingressPort)->ipv6DstLookupFailure();
    // No way to reach targetIP
    return;
  }
  const auto& [route, nexthops] = *routeAndNextHops;

  auto interfaces = state->getInterfaces();

  for (auto nexthop : nexthops) {
    // TODO: send packet too big for next hops resolved in the next level, using
    // the underlay MTU less the tunnel overhead
    if (nexthop.resolvedInNextLevel()) {
      continue;
    }
    // get interface needed to reach next hop
    auto intf = interfaces->getNodeIf(nexthop.intf());
    if (intf) {
      // what should be source & destination of packet
      auto source = intf->getAddressToReach(nexthop.addr())->first.asV6();
      auto target = route->isConnected() ? targetIP : nexthop.addr().asV6();

      if (source == target) {
        // This packet is for us.  Don't generate PTB or NDP request.
        continue;
      }

      if (hdr.payloadLength > intf->getMtu()) {
        // Generate PTB as interface to next hop has MTU smaller than payload
        if (auto tx = getIcmpV6ErrorTx(*pkt, vlanID, src, dst, vrf)) {
          sendICMPv6PacketTooBig(
              ingressPort,
              tx->vlan,
              tx->dst,
              tx->src,
              hdr,
              intf->getMtu(),
              cursor,
              vrf);
        }
        sw_->portStats(ingressPort)->pktDropped();
        return;
      } else {
        sw_->resolveNdpHelper(intf, target, ingressPort);
      }
    }
  }
  sw_->portStats(pkt)->pktDropped();
}

void IPv6Handler::sendMulticastNeighborSolicitations(
    PortID ingressPort,
    const folly::IPAddressV6& targetIP,
    RouterID vrf) {
  // Don't send solicitations for multicast or broadcast addresses.
  if (targetIP.isMulticast() || targetIP.isLinkLocalBroadcast()) {
    return;
  }

  if (!sw_->isFullyInitialized()) {
    XLOG(DBG2) << " Dropping L3 packet since device not ready";
    return;
  }

  auto state = sw_->getState();

  // The RIB can lead the published state, so ids must resolve from the RIB.
  auto routeAndNextHops =
      sw_->getRib()->getRouteAndNextHops(targetIP, vrf, false /* normalized */);
  if (!routeAndNextHops || !routeAndNextHops->first->isResolved()) {
    sw_->portStats(ingressPort)->ipv6DstLookupFailure();
    // No way to reach targetIP
    return;
  }
  const auto& [route, nhs] = *routeAndNextHops;

  auto intfs = state->getInterfaces();
  for (auto nh : nhs) {
    // TODO: resolve the underlay neighbors of next hops resolved in the next
    // level
    if (nh.resolvedInNextLevel()) {
      continue;
    }
    auto intf = intfs->getNodeIf(nh.intf());
    if (intf) {
      if (nh.addr().isV6()) {
        auto source = intf->getAddressToReach(nh.addr())->first.asV6();
        auto target = route->isConnected() ? targetIP : nh.addr().asV6();
        if (source == target) {
          // This packet is for us.  Don't send NDP requests to ourself.
          continue;
        }

        sw_->resolveNdpHelper(intf, target, ingressPort);

      } else if (nh.addr().isV4() && !route->isConnected()) {
        auto source = intf->getAddressToReach(nh.addr())->first.asV4();
        auto target = nh.addr().asV4();
        if (source == target) {
          // This packet is for us.  Don't send ARP requess for our own IP.
          continue;
        }

        sw_->resolveArpHelper(intf, target, ingressPort);
      }
    }
  }
}

void IPv6Handler::floodNeighborAdvertisements() {
  if (!sw_->isFullyInitialized()) {
    XLOG(DBG2)
        << "Skip flooding neighbor advertisements, switch not initialized";
    return;
  }
  // Capture state once to prevent use-after-free: without a local shared_ptr,
  // a concurrent state update can free Interface nodes mid-iteration.
  auto state = sw_->getState();
  for (const auto& [_, intfMap] : std::as_const(*state->getInterfaces())) {
    for (auto iter : std::as_const(*intfMap)) {
      // This check is mostly for agent tests where we dont want to flood NDP
      // causing loop, when ports are in loopback
      const auto& intf = iter.second;
      if (isAnyInterfacePortInLoopbackMode(state, intf)) {
        XLOG(DBG2) << "Do not flood neighbor advertisement on interface: "
                   << intf->getName();
        continue;
      }

      // If NDP is flooded on recycle port interface, it will be resolved and
      // will get added as DYNAMIC entry, which is incorrect.
      // Sending NDP packet to eventor port will cause it to get stuck.
      if (isAnyInterfacePortRecycleOrEventorPort(state, intf)) {
        XLOG(DBG2) << "Do not flood neighbor advertisement on recycle "
                   << "or eventor port interface: " << intf->getName();
        continue;
      }

      for (auto addrIter : std::as_const(*intf->getAddresses())) {
        auto addrEntry = folly::IPAddress(addrIter.first);
        if (!addrEntry.isV6()) {
          continue;
        }

        std::optional<PortDescriptor> portDescriptor{std::nullopt};
        auto intfType = intf->getType();
        if (intfType == cfg::InterfaceType::SYSTEM_PORT) {
          portDescriptor =
              PortDescriptor(getPortID(*intf->getSystemPortID(), state));
        } else if (intfType == cfg::InterfaceType::PORT) {
          // A port router interface is bound to either a physical port or an
          // aggregate port.
          if (auto aggregatePortID = intf->getAggregatePortIDf()) {
            portDescriptor = PortDescriptor(*aggregatePortID);
          } else {
            portDescriptor = PortDescriptor(intf->getPortID());
          }
        }
        if (portDescriptor) {
          XLOG(DBG4) << "Sending neighbor advertisements for "
                     << addrEntry.str()
                     << " Using port: " << portDescriptor.value().str();
        }

        sendNeighborAdvertisement(
            sw_->getVlanIDForTx(intf),
            intf->getMac(),
            addrEntry.asV6(),
            MacAddress::BROADCAST,
            IPAddressV6(),
            portDescriptor,
            sw_->getTxSwitchIds(intf, state));
      }
    }
  }
}

void IPv6Handler::sendNeighborAdvertisement(
    std::optional<VlanID> vlan,
    MacAddress srcMac,
    IPAddressV6 srcIP,
    MacAddress dstMac,
    IPAddressV6 dstIP,
    const std::optional<PortDescriptor>& portDescriptor,
    const LocalSwitchIDs& switchIds) {
  if (FLAGS_disable_neighbor_updates) {
    XLOG(DBG4)
        << "skipping sending neighbor advertisement since neighbor updates are disabled";
    return;
  }
  XLOG(DBG4) << "sending neighbor advertisement to " << dstIP.str() << " ("
             << dstMac << "): for " << srcIP << " (" << srcMac << ")";

  uint32_t flags =
      NeighborAdvertisementFlags::ROUTER | NeighborAdvertisementFlags::OVERRIDE;
  if (dstIP.isZero()) {
    // TODO: add a constructor that doesn't require string processing
    dstIP = IPAddressV6("ff01::1");
  } else {
    flags |= NeighborAdvertisementFlags::SOLICITED;
  }

  NDPOptions ndpOptions;
  ndpOptions.targetLinkLayerAddress.emplace(srcMac);

  uint32_t bodyLength = ICMPHdr::ICMPV6_UNUSED_LEN + IPAddressV6::byteCount() +
      ndpOptions.computeTotalLength();

  auto serializeBody = [&](RWPrivateCursor* cursor) {
    cursor->writeBE<uint32_t>(flags);
    cursor->push(srcIP.bytes(), IPAddressV6::byteCount());
    ndpOptions.serialize(cursor);
  };

  auto pkt = createICMPv6Pkt(
      sw_,
      dstMac,
      srcMac,
      vlan,
      dstIP,
      srcIP,
      ICMPv6Type::ICMPV6_TYPE_NDP_NEIGHBOR_ADVERTISEMENT,
      ICMPv6Code::ICMPV6_CODE_NDP_MESSAGE_CODE,
      bodyLength,
      serializeBody);
  sw_->sendNetworkControlPacketAsync(std::move(pkt), portDescriptor, switchIds);
}

void IPv6Handler::sendNeighborSolicitation(
    SwSwitch* sw,
    const folly::IPAddressV6& dstIP,
    const folly::MacAddress& dstMac,
    const folly::IPAddressV6& srcIP,
    const folly::MacAddress& srcMac,
    const folly::IPAddressV6& neighborIP,
    const std::optional<VlanID>& vlanID,
    const std::optional<PortDescriptor>& portDescriptor,
    const NDPOptions& ndpOptions,
    const LocalSwitchIDs& switchIds) {
  sw->getPacketLogger()->log(
      "NDP", "TX", vlanID, srcMac.toString(), srcIP.str(), neighborIP.str());
  auto state = sw->getState();

  uint32_t bodyLength = ICMPHdr::ICMPV6_UNUSED_LEN + IPAddressV6::byteCount() +
      ndpOptions.computeTotalLength();

  auto serializeBody = [&](RWPrivateCursor* cursor) {
    cursor->writeBE<uint32_t>(static_cast<uint32_t>(0)); // reserved
    cursor->push(neighborIP.bytes(), IPAddressV6::byteCount());
    ndpOptions.serialize(cursor);
  };

  auto pkt = createICMPv6Pkt(
      sw,
      dstMac,
      srcMac,
      vlanID,
      dstIP,
      srcIP,
      ICMPv6Type::ICMPV6_TYPE_NDP_NEIGHBOR_SOLICITATION,
      ICMPv6Code::ICMPV6_CODE_NDP_MESSAGE_CODE,
      bodyLength,
      serializeBody);
  sw->sendNetworkControlPacketAsync(std::move(pkt), portDescriptor, switchIds);
}

template <typename VlanOrIntfT>
void IPv6Handler::receivedNdpNotMine(
    const std::shared_ptr<VlanOrIntfT>& vlanOrIntf,
    IPAddressV6 ip,
    MacAddress macAddr,
    PortDescriptor port,
    ICMPv6Type type,
    uint32_t flags) {
  sw_->stats()->ipv6NdpNotMine();
  auto updater = sw_->getNeighborUpdater();
  if constexpr (std::is_same_v<VlanOrIntfT, Vlan>) {
    updater->receivedNdpNotMine(
        vlanOrIntf->getID(), ip, macAddr, port, type, flags);

  } else {
    updater->receivedNdpNotMineForIntf(
        vlanOrIntf->getID(), ip, macAddr, port, type, flags);
  }
}

template <typename VlanOrIntfT>
void IPv6Handler::receivedNdpMine(
    const std::shared_ptr<VlanOrIntfT>& vlanOrIntf,
    IPAddressV6 ip,
    MacAddress macAddr,
    PortDescriptor port,
    ICMPv6Type type,
    uint32_t flags) {
  auto updater = sw_->getNeighborUpdater();
  if constexpr (std::is_same_v<VlanOrIntfT, Vlan>) {
    updater->receivedNdpMine(
        vlanOrIntf->getID(), ip, macAddr, port, type, flags);

  } else {
    updater->receivedNdpMineForIntf(
        vlanOrIntf->getID(), ip, macAddr, port, type, flags);
  }
}

} // namespace facebook::fboss
