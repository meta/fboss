// Copyright (c) Meta Platforms, Inc. and affiliates.
//
// This source code is licensed under the BSD-style license found in the
// LICENSE file in the root directory of this source tree.
#include "fboss/agent/hw/sai/fake/FakeSaiPipeline.h"
#include "fboss/agent/hw/sai/fake/FakeSai.h"
#include "fboss/agent/hw/sai/fake/FakeSaiPipelineContext.h"

#include <folly/hash/Hash.h>
#include <folly/io/Cursor.h>
#include <folly/logging/xlog.h>

#include <algorithm>
#include <cstring>

namespace facebook::fboss {

using namespace fake_pkt;

namespace {

bool isPortObject(sai_object_id_t oid) {
  return sai_object_type_query(oid) == SAI_OBJECT_TYPE_PORT;
}

bool isLagObject(sai_object_id_t oid) {
  return sai_object_type_query(oid) == SAI_OBJECT_TYPE_LAG;
}

const FwdRoute* FOLLY_NULLABLE routeLookup(
    const ForwardingDb& db,
    sai_object_id_t vr,
    const folly::IPAddress& ip) {
  auto tableIt = db.routeTables.find(vr);
  if (tableIt == db.routeTables.end()) {
    return nullptr;
  }
  auto it = tableIt->second.longestMatch(ip, ip.bitCount());
  return it == tableIt->second.end() ? nullptr : &it->value();
}

void writeMacs(
    folly::IOBuf& pkt,
    const folly::MacAddress& dst,
    const folly::MacAddress& src) {
  folly::io::RWPrivateCursor cursor(&pkt);
  cursor.push(dst.bytes(), folly::MacAddress::SIZE);
  cursor.push(src.bytes(), folly::MacAddress::SIZE);
}

void decrementTtl(folly::IOBuf& pkt, const PacketMetadata& meta) {
  folly::io::RWPrivateCursor cursor(&pkt);
  cursor.skip(
      meta.l3Offset + (meta.isIPv4 ? kIPv4TtlOffset : kIPv6HopLimitOffset));
  cursor.write<uint8_t>(meta.ttl - 1);
  if (meta.isIPv4) {
    recalcIPv4Checksum(pkt, meta.l3Offset);
  }
}

void writeDscp(folly::IOBuf& pkt, PacketMetadata& meta, uint8_t dscp) {
  pkt.unshare();
  pkt.coalesce();
  auto* l3 = pkt.writableData() + meta.l3Offset;
  if (meta.isIPv4) {
    l3[1] = (dscp << 2) | (l3[1] & 0x03);
    recalcIPv4Checksum(pkt, meta.l3Offset);
  } else if (meta.isIPv6) {
    uint8_t tclass = (dscp << 2) | (((l3[0] << 4) | (l3[1] >> 4)) & 0x03);
    l3[0] = (l3[0] & 0xF0) | (tclass >> 4);
    l3[1] = (l3[1] & 0x0F) | (tclass << 4);
  }
  meta.dscp = dscp;
}

// Adds, rewrites or strips the 802.1Q tag to match the egress member.
std::unique_ptr<folly::IOBuf> setVlanTag(
    std::unique_ptr<folly::IOBuf> pkt,
    PacketMetadata& meta,
    std::optional<uint16_t> vid) {
  if (!vid && !meta.vlanTagged) {
    return pkt;
  }
  pkt->coalesce();
  const uint8_t* data = pkt->data();
  size_t payloadOffset =
      2 * folly::MacAddress::SIZE + (meta.vlanTagged ? kVlanTagLen : 0);
  size_t newLen = pkt->length() - payloadOffset + 2 * folly::MacAddress::SIZE +
      (vid ? kVlanTagLen : 0);
  auto out = folly::IOBuf::create(newLen);
  uint8_t* dst = out->writableData();
  std::memcpy(dst, data, 2 * folly::MacAddress::SIZE);
  size_t offset = 2 * folly::MacAddress::SIZE;
  if (vid) {
    uint16_t tci = (meta.pcp << 13) | (*vid & 0x0FFF);
    dst[offset++] = kEtherTypeVlan >> 8;
    dst[offset++] = kEtherTypeVlan & 0xFF;
    dst[offset++] = tci >> 8;
    dst[offset++] = tci & 0xFF;
  }
  std::memcpy(
      dst + offset, data + payloadOffset, pkt->length() - payloadOffset);
  out->append(newLen);

  ssize_t delta =
      static_cast<ssize_t>(newLen) - static_cast<ssize_t>(pkt->length());
  meta.l3Offset += delta;
  meta.l4Offset += delta;
  meta.pktLen = newLen;
  meta.vlanTagged = vid.has_value();
  meta.vlanId = vid.value_or(0);
  return out;
}

bool maskedEq(uint64_t value, uint64_t data, uint64_t mask) {
  return (value & mask) == (data & mask);
}

bool ipMatches(
    const folly::IPAddress& ip,
    const folly::IPAddress& data,
    const folly::IPAddress& mask) {
  if (ip.isV4() != data.isV4()) {
    return false;
  }
  auto ipBytes = ip.bytes();
  auto dataBytes = data.bytes();
  auto maskBytes = mask.bytes();
  for (size_t i = 0; i < ip.byteCount(); ++i) {
    if ((ipBytes[i] & maskBytes[i]) != (dataBytes[i] & maskBytes[i])) {
      return false;
    }
  }
  return true;
}

bool ipTypeMatches(uint8_t ipType, const PacketMetadata& meta) {
  bool isIp = meta.isIPv4 || meta.isIPv6;
  switch (ipType) {
    case SAI_ACL_IP_TYPE_ANY:
      return true;
    case SAI_ACL_IP_TYPE_IP:
      return isIp;
    case SAI_ACL_IP_TYPE_NON_IP:
      return !isIp;
    case SAI_ACL_IP_TYPE_IPV4ANY:
      return meta.isIPv4;
    case SAI_ACL_IP_TYPE_NON_IPV4:
      return !meta.isIPv4;
    case SAI_ACL_IP_TYPE_IPV6ANY:
      return meta.isIPv6;
    case SAI_ACL_IP_TYPE_NON_IPV6:
      return !meta.isIPv6;
    case SAI_ACL_IP_TYPE_ARP:
      return meta.etherType == kEtherTypeArp;
    case SAI_ACL_IP_TYPE_ARP_REQUEST:
      return meta.etherType == kEtherTypeArp && meta.arpOp == 1;
    case SAI_ACL_IP_TYPE_ARP_REPLY:
      return meta.etherType == kEtherTypeArp && meta.arpOp == 2;
    default:
      return false;
  }
}

bool ipFragMatches(uint8_t frag, const PacketMetadata& meta) {
  switch (frag) {
    case SAI_ACL_IP_FRAG_ANY:
      return true;
    case SAI_ACL_IP_FRAG_NON_FRAG:
      return !meta.isFragment;
    case SAI_ACL_IP_FRAG_NON_FRAG_OR_HEAD:
      return meta.isFirstFragment;
    case SAI_ACL_IP_FRAG_HEAD:
      return meta.isFragment && meta.isFirstFragment;
    case SAI_ACL_IP_FRAG_NON_HEAD:
      return meta.isFragment && !meta.isFirstFragment;
    default:
      return false;
  }
}

// Lookup-derived ACL qualifiers, computed only when an entry asks for them.
class AclKeys {
 public:
  AclKeys(
      const ForwardingDb& db,
      const PacketMetadata& meta,
      sai_object_id_t vr,
      uint16_t vid)
      : db_(db), meta_(meta), vr_(vr), vid_(vid) {}

  uint32_t fdbDstMeta() {
    if (!fdbDstMeta_) {
      auto it = db_.fdb.find(FwdFdbKey{vid_, meta_.dstMac});
      fdbDstMeta_ = it == db_.fdb.end() ? 0 : it->second.metadata;
    }
    return *fdbDstMeta_;
  }

  uint32_t routeDstMeta() {
    resolveRoute();
    return route_ ? route_->metadata : 0;
  }

  sai_object_id_t routeNextHop() {
    resolveRoute();
    return route_ ? route_->nextHop : SAI_NULL_OBJECT_ID;
  }

  uint32_t neighborDstMeta() {
    resolveRoute();
    if (!route_ || route_->neighborRif == SAI_NULL_OBJECT_ID) {
      return 0;
    }
    auto it =
        db_.neighbors.find(FwdNeighborKey{route_->neighborRif, meta_.dstIP});
    return it == db_.neighbors.end() ? 0 : it->second.metadata;
  }

 private:
  void resolveRoute() {
    if (!routeResolved_) {
      routeResolved_ = true;
      if (meta_.isIPv4 || meta_.isIPv6) {
        route_ = routeLookup(db_, vr_, meta_.dstIP);
      }
    }
  }

  const ForwardingDb& db_;
  const PacketMetadata& meta_;
  sai_object_id_t vr_;
  uint16_t vid_;
  std::optional<uint32_t> fdbDstMeta_;
  bool routeResolved_{false};
  const FwdRoute* route_{nullptr};
};

bool aclEntryMatches(
    const FakeAclEntry& e,
    const PacketMetadata& meta,
    const ForwardingDb& db,
    AclKeys& keys,
    sai_object_id_t inPort,
    sai_object_id_t outPort,
    uint16_t vid,
    uint8_t tc,
    uint32_t portUserMeta) {
  // Qualifiers FBOSS never programs on a forwarding path are not modeled; an
  // entry that uses one cannot match.
  if (e.fieldBthOpcodeEnable || e.userDefinedFieldGroupMinEnable ||
      e.userDefinedFieldGroupMin1Enable || e.userDefinedFieldGroupMin2Enable ||
      e.userDefinedFieldGroupMin3Enable || e.userDefinedFieldGroupMin4Enable) {
    return false;
  }
  if (e.fieldSrcIpV4Enable &&
      !(meta.isIPv4 &&
        ipMatches(meta.srcIP, e.fieldSrcIpV4Data, e.fieldSrcIpV4Mask))) {
    return false;
  }
  if (e.fieldDstIpV4Enable &&
      !(meta.isIPv4 &&
        ipMatches(meta.dstIP, e.fieldDstIpV4Data, e.fieldDstIpV4Mask))) {
    return false;
  }
  if (e.fieldSrcIpV6Enable &&
      !(meta.isIPv6 &&
        ipMatches(meta.srcIP, e.fieldSrcIpV6Data, e.fieldSrcIpV6Mask))) {
    return false;
  }
  if (e.fieldDstIpV6Enable &&
      !(meta.isIPv6 &&
        ipMatches(meta.dstIP, e.fieldDstIpV6Data, e.fieldDstIpV6Mask))) {
    return false;
  }
  if (e.fieldDstIpV6Word3Enable &&
      !(meta.isIPv6 &&
        ipMatches(
            meta.dstIP, e.fieldDstIpV6Word3Data, e.fieldDstIpV6Word3Mask))) {
    return false;
  }
  if (e.fieldDstIpV6Word2Enable &&
      !(meta.isIPv6 &&
        ipMatches(
            meta.dstIP, e.fieldDstIpV6Word2Data, e.fieldDstIpV6Word2Mask))) {
    return false;
  }
  if (e.fieldDstIpV6Word1Enable &&
      !(meta.isIPv6 &&
        ipMatches(
            meta.dstIP, e.fieldDstIpV6Word1Data, e.fieldDstIpV6Word1Mask))) {
    return false;
  }
  if (e.fieldDstIpV6Word0Enable &&
      !(meta.isIPv6 &&
        ipMatches(
            meta.dstIP, e.fieldDstIpV6Word0Data, e.fieldDstIpV6Word0Mask))) {
    return false;
  }
  if (e.fieldSrcPortEnable && e.fieldSrcPortData != inPort) {
    return false;
  }
  if (e.fieldOutPortEnable && e.fieldOutPortData != outPort) {
    return false;
  }
  if (e.fieldL4SrcPortEnable &&
      !maskedEq(meta.l4SrcPort, e.fieldL4SrcPortData, e.fieldL4SrcPortMask)) {
    return false;
  }
  if (e.fieldL4DstPortEnable &&
      !maskedEq(meta.l4DstPort, e.fieldL4DstPortData, e.fieldL4DstPortMask)) {
    return false;
  }
  // IP_PROTOCOL matches the IPv6 next header too; FBOSS programs it for v6
  // entries when the table has no IPV6_NEXT_HEADER qualifier
  if (e.fieldIpProtocolEnable &&
      !((meta.isIPv4 || meta.isIPv6) &&
        maskedEq(meta.ipProto, e.fieldIpProtocolData, e.fieldIpProtocolMask))) {
    return false;
  }
  if (e.fieldIpv6NextHeaderEnable &&
      !(meta.isIPv6 &&
        maskedEq(
            meta.ipProto,
            e.fieldIpv6NextHeaderData,
            e.fieldIpv6NextHeaderMask))) {
    return false;
  }
  if (e.fieldTcpFlagsEnable &&
      !(meta.ipProto == kIpProtoTcp &&
        maskedEq(meta.tcpFlags, e.fieldTcpFlagsData, e.fieldTcpFlagsMask))) {
    return false;
  }
  if (e.fieldIpFragEnable &&
      !((meta.isIPv4 || meta.isIPv6) &&
        ipFragMatches(e.fieldIpFragData, meta))) {
    return false;
  }
  if (e.fieldIcmpV4TypeEnable &&
      !(meta.isIPv4 && meta.ipProto == kIpProtoIcmp &&
        maskedEq(
            meta.icmpType, e.fieldIcmpV4TypeData, e.fieldIcmpV4TypeMask))) {
    return false;
  }
  if (e.fieldIcmpV4CodeEnable &&
      !(meta.isIPv4 && meta.ipProto == kIpProtoIcmp &&
        maskedEq(
            meta.icmpCode, e.fieldIcmpV4CodeData, e.fieldIcmpV4CodeMask))) {
    return false;
  }
  if (e.fieldIcmpV6TypeEnable &&
      !(meta.isIPv6 && meta.ipProto == kIpProtoIcmpV6 &&
        maskedEq(
            meta.icmpType, e.fieldIcmpV6TypeData, e.fieldIcmpV6TypeMask))) {
    return false;
  }
  if (e.fieldIcmpV6CodeEnable &&
      !(meta.isIPv6 && meta.ipProto == kIpProtoIcmpV6 &&
        maskedEq(
            meta.icmpCode, e.fieldIcmpV6CodeData, e.fieldIcmpV6CodeMask))) {
    return false;
  }
  if (e.fieldEtherTypeEnable &&
      !maskedEq(meta.etherType, e.fieldEtherTypeData, e.fieldEtherTypeMask)) {
    return false;
  }
  if (e.fieldDscpEnable &&
      !((meta.isIPv4 || meta.isIPv6) &&
        maskedEq(meta.dscp, e.fieldDscpData, e.fieldDscpMask))) {
    return false;
  }
  if (e.fieldTcEnable && !maskedEq(tc, e.fieldTcData, e.fieldTcMask)) {
    return false;
  }
  if (e.fieldDstMacEnable &&
      !maskedEq(
          meta.dstMac.u64HBO(),
          e.fieldDstMacData.u64HBO(),
          e.fieldDstMacMask.u64HBO())) {
    return false;
  }
  if (e.fieldIpTypeEnable && !ipTypeMatches(e.fieldIpTypeData, meta)) {
    return false;
  }
  if (e.fieldTtlEnable &&
      !((meta.isIPv4 || meta.isIPv6) &&
        maskedEq(meta.ttl, e.fieldTtlData, e.fieldTtlMask))) {
    return false;
  }
  if (e.fieldMplsLabel0TtlEnable &&
      !(meta.isMpls &&
        maskedEq(
            meta.mplsTtl,
            e.fieldMplsLabel0TtlData,
            e.fieldMplsLabel0TtlMask))) {
    return false;
  }
  if (e.fieldEtherTypeEnable &&
      !maskedEq(meta.etherType, e.fieldEtherTypeData, e.fieldEtherTypeMask)) {
    return false;
  }
  if (e.fieldOuterVlanIdEnable &&
      !maskedEq(vid, e.fieldOuterVlanIdData, e.fieldOuterVlanIdMask)) {
    return false;
  }
  if (e.fieldPortUserMetaEnable &&
      !maskedEq(
          portUserMeta, e.fieldPortUserMetaData, e.fieldPortUserMetaMask)) {
    return false;
  }
  if (e.fieldRouteDestinationEnable &&
      keys.routeNextHop() != e.fieldRouteDestinationData) {
    return false;
  }
  if (e.fieldFdbDstUserMetaEnable &&
      !maskedEq(
          keys.fdbDstMeta(),
          e.fieldFdbDstUserMetaData,
          e.fieldFdbDstUserMetaMask)) {
    return false;
  }
  if (e.fieldRouteDstUserMetaEnable &&
      !maskedEq(
          keys.routeDstMeta(),
          e.fieldRouteDstUserMetaData,
          e.fieldRouteDstUserMetaMask)) {
    return false;
  }
  if (e.fieldNeighborDstUserMetaEnable &&
      !maskedEq(
          keys.neighborDstMeta(),
          e.fieldNeighborDstUserMetaData,
          e.fieldNeighborDstUserMetaMask)) {
    return false;
  }
  if (e.fieldAclRangeTypeEnable) {
    for (auto rangeId : e.fieldAclRangeTypeData) {
      auto it = db.aclRanges.find(rangeId);
      if (it == db.aclRanges.end()) {
        return false;
      }
      uint32_t value = 0;
      switch (it->second.type) {
        case SAI_ACL_RANGE_TYPE_L4_SRC_PORT_RANGE:
          value = meta.l4SrcPort;
          break;
        case SAI_ACL_RANGE_TYPE_L4_DST_PORT_RANGE:
          value = meta.l4DstPort;
          break;
        case SAI_ACL_RANGE_TYPE_PACKET_LENGTH:
          value = static_cast<uint32_t>(meta.pktLen);
          break;
        default:
          return false;
      }
      if (value < it->second.limit.min || value > it->second.limit.max) {
        return false;
      }
    }
  }
  return true;
}

bool isBgp(const PacketMetadata& meta) {
  constexpr uint16_t kBgpPort = 179;
  return meta.ipProto == kIpProtoTcp &&
      (meta.l4SrcPort == kBgpPort || meta.l4DstPort == kBgpPort);
}

// Control plane protocols the switch traps before forwarding.
std::optional<sai_int32_t> protocolTrap(const PacketMetadata& meta) {
  switch (meta.etherType) {
    case kEtherTypeLacp:
      return SAI_HOSTIF_TRAP_TYPE_LACP;
    case kEtherTypeLldp:
      return SAI_HOSTIF_TRAP_TYPE_LLDP;
    case kEtherTypeEapol:
      return SAI_HOSTIF_TRAP_TYPE_EAPOL;
    case kEtherTypeArp:
      if (meta.arpOp == 1) {
        return SAI_HOSTIF_TRAP_TYPE_ARP_REQUEST;
      }
      if (meta.arpOp == 2) {
        return SAI_HOSTIF_TRAP_TYPE_ARP_RESPONSE;
      }
      return std::nullopt;
    default:
      break;
  }
  if (meta.isIPv6 && meta.ipProto == kIpProtoIcmpV6 && meta.icmpType >= 133 &&
      meta.icmpType <= 137) {
    return SAI_HOSTIF_TRAP_TYPE_IPV6_NEIGHBOR_DISCOVERY;
  }
  if (meta.ipProto == kIpProtoUdp) {
    if (meta.isIPv4 && (meta.l4DstPort == 67 || meta.l4DstPort == 68)) {
      return SAI_HOSTIF_TRAP_TYPE_DHCP;
    }
    if (meta.isIPv6 && (meta.l4DstPort == 546 || meta.l4DstPort == 547)) {
      return SAI_HOSTIF_TRAP_TYPE_DHCPV6;
    }
  }
  return std::nullopt;
}

// Whether a debug counter listing `listed` counts a drop for `reason`: the
// same reason, or a category that includes it.
bool inDropReasonCovers(int32_t listed, sai_in_drop_reason_t reason) {
  if (listed == reason) {
    return true;
  }
  switch (listed) {
    case SAI_IN_DROP_REASON_L2_ANY:
      return reason == SAI_IN_DROP_REASON_L2_LOOPBACK_FILTER;
    case SAI_IN_DROP_REASON_L3_ANY:
      return reason == SAI_IN_DROP_REASON_TTL ||
          reason == SAI_IN_DROP_REASON_EXCEEDS_L3_MTU ||
          reason == SAI_IN_DROP_REASON_LPM4_MISS ||
          reason == SAI_IN_DROP_REASON_LPM6_MISS ||
          reason == SAI_IN_DROP_REASON_BLACKHOLE_ROUTE ||
          reason == SAI_IN_DROP_REASON_UNRESOLVED_NEXT_HOP;
    case SAI_IN_DROP_REASON_FDB_AND_BLACKHOLE_DISCARDS:
      return reason == SAI_IN_DROP_REASON_BLACKHOLE_ROUTE;
    default:
      return false;
  }
}

} // namespace

FakeSaiPipeline::FakeSaiPipeline(FakeSai* fs) : fs_(fs) {}

const ForwardingDb& FakeSaiPipeline::forwardingDb() {
  return fwdDbMgr_.get(*fs_);
}

void FakeSaiPipeline::countQueue(
    const ForwardingDb& db,
    sai_object_id_t port,
    uint8_t queue,
    uint64_t bytes) {
  auto portIt = db.ports.find(port);
  if (portIt == db.ports.end()) {
    return;
  }
  auto queueId = portIt->second.queues[queue & 0x0F];
  if (queueId == SAI_NULL_OBJECT_ID) {
    return;
  }
  fs_->stats.add(queueId, SAI_QUEUE_STAT_PACKETS);
  fs_->stats.add(queueId, SAI_QUEUE_STAT_BYTES, bytes);
}

void FakeSaiPipeline::countCounter(sai_object_id_t counter, uint64_t bytes) {
  if (counter == SAI_NULL_OBJECT_ID) {
    return;
  }
  fs_->stats.add(counter, SAI_COUNTER_STAT_PACKETS);
  fs_->stats.add(counter, SAI_COUNTER_STAT_BYTES, bytes);
}

PipelineResult FakeSaiPipeline::processPacket(
    sai_object_id_t ingressPort,
    std::unique_ptr<folly::IOBuf> packet) {
  PipelineResult result;
  Context ctx{forwardingDb(), result};
  ctx.ingressPort = ingressPort;
  ingress(ctx, std::move(packet));
  drainLoopback(result);
  return result;
}

void FakeSaiPipeline::drainLoopback(PipelineResult& result) {
  size_t budget = kMaxLoopbackPackets;
  while (!loopbackQueue_.empty()) {
    auto looped = std::move(loopbackQueue_.front());
    loopbackQueue_.pop_front();
    Context ctx{forwardingDb(), result, looped.depth};
    ctx.ingressPort = looped.port;
    if (budget-- == 0) {
      drop(ctx, "loopback packet budget exceeded");
      loopbackQueue_.clear();
      return;
    }
    ingress(ctx, std::move(looped.packet));
  }
}

PipelineResult FakeSaiPipeline::injectFromCpu(
    std::unique_ptr<folly::IOBuf> packet) {
  PipelineResult result;
  Context ctx{forwardingDb(), result};
  ingress(ctx, std::move(packet));
  drainLoopback(result);
  return result;
}

PipelineResult FakeSaiPipeline::sendBypass(
    sai_object_id_t portOrLag,
    std::unique_ptr<folly::IOBuf> packet) {
  PipelineResult result;
  Context ctx{forwardingDb(), result};
  auto meta = parsePacket(*packet);
  if (!meta.valid) {
    drop(ctx, "runt packet", false);
    return result;
  }
  if (isLagObject(portOrLag)) {
    auto lagIt = ctx.db.lags.find(portOrLag);
    if (lagIt == ctx.db.lags.end() || lagIt->second.egressMembers.empty()) {
      drop(ctx, "LAG has no egress members", false);
      return result;
    }
    const auto& members = lagIt->second.egressMembers;
    portOrLag = members
        [hashPacket(ctx.db.lagHashV4, ctx.db.lagHashV6, meta, {}) %
         members.size()];
  }
  portEgress(ctx, std::move(packet), meta, portOrLag, false);
  drainLoopback(result);
  return result;
}

void FakeSaiPipeline::drop(
    Context& ctx,
    std::string reason,
    bool ingress,
    std::optional<sai_in_drop_reason_t> inDropReason) {
  XLOG(DBG4) << "fake pipeline drop: " << reason;
  if (ingress && ctx.ingressPort != SAI_NULL_OBJECT_ID) {
    fs_->stats.add(ctx.ingressPort, SAI_PORT_STAT_IF_IN_DISCARDS);
  }
  if (inDropReason) {
    countInDrop(ctx, *inDropReason);
  }
  ctx.result.drops.push_back(std::move(reason));
}

void FakeSaiPipeline::countInDrop(
    const Context& ctx,
    sai_in_drop_reason_t reason) {
  for (const auto& counter : ctx.db.debugCounters) {
    bool portCounter =
        counter.type == SAI_DEBUG_COUNTER_TYPE_PORT_IN_DROP_REASONS;
    bool switchCounter =
        counter.type == SAI_DEBUG_COUNTER_TYPE_SWITCH_IN_DROP_REASONS;
    if ((!portCounter && !switchCounter) ||
        std::none_of(
            counter.reasons.begin(),
            counter.reasons.end(),
            [reason](int32_t listed) {
              return inDropReasonCovers(listed, reason);
            })) {
      continue;
    }
    // FBOSS reads port counters per port and also summed as switch stats
    if (portCounter && ctx.ingressPort != SAI_NULL_OBJECT_ID) {
      fs_->stats.add(
          ctx.ingressPort,
          SAI_PORT_STAT_IN_DROP_REASON_RANGE_BASE + counter.index);
    }
    fs_->stats.add(
        ctx.db.switchId,
        SAI_SWITCH_STAT_IN_DROP_REASON_RANGE_BASE + counter.index);
  }
}

uint8_t FakeSaiPipeline::countCpuQueue(
    Context& ctx,
    sai_object_id_t trapId,
    const folly::IOBuf& pkt,
    std::optional<uint8_t> queue) {
  if (!queue) {
    auto it = ctx.db.trapQueues.find(trapId);
    queue = it == ctx.db.trapQueues.end() ? 0 : it->second;
  }
  countQueue(ctx.db, ctx.db.cpuPort, *queue, pkt.computeChainDataLength());
  return *queue;
}

void FakeSaiPipeline::punt(
    Context& ctx,
    sai_object_id_t trapId,
    const folly::IOBuf& pkt,
    std::optional<uint8_t> queue) {
  if (ctx.punted) {
    return;
  }
  ctx.punted = true;
  ctx.result.punts.push_back(
      {trapId,
       ctx.ingressPort == SAI_NULL_OBJECT_ID ? ctx.db.cpuPort : ctx.ingressPort,
       ctx.ingressLag,
       pkt.clone(),
       countCpuQueue(ctx, trapId, pkt, queue)});
}

bool FakeSaiPipeline::applyTrap(
    Context& ctx,
    sai_int32_t trapType,
    const folly::IOBuf& pkt,
    const char* dropReason,
    std::optional<sai_in_drop_reason_t> inDropReason) {
  auto it = ctx.db.traps.find(trapType);
  if (it == ctx.db.traps.end()) {
    if (dropReason) {
      drop(ctx, dropReason, true, inDropReason);
      return false;
    }
    return true;
  }
  switch (it->second.action) {
    case SAI_PACKET_ACTION_TRAP:
      punt(ctx, it->second.oid, pkt);
      return false;
    case SAI_PACKET_ACTION_COPY:
    case SAI_PACKET_ACTION_LOG:
      punt(ctx, it->second.oid, pkt);
      break;
    case SAI_PACKET_ACTION_DROP:
    case SAI_PACKET_ACTION_DENY:
      drop(
          ctx,
          dropReason ? dropReason : "trap action drop",
          true,
          inDropReason);
      return false;
    default:
      break;
  }
  if (dropReason) {
    drop(ctx, dropReason, true, inDropReason);
    return false;
  }
  return true;
}

void FakeSaiPipeline::puntToCpu(
    Context& ctx,
    const folly::IOBuf& pkt,
    const PacketMetadata& meta) {
  sai_int32_t trapType = SAI_HOSTIF_TRAP_TYPE_IP2ME;
  if (isBgp(meta)) {
    auto bgpType =
        meta.isIPv4 ? SAI_HOSTIF_TRAP_TYPE_BGP : SAI_HOSTIF_TRAP_TYPE_BGPV6;
    if (ctx.db.traps.count(bgpType)) {
      trapType = bgpType;
    }
  }
  auto it = ctx.db.traps.find(trapType);
  punt(
      ctx, it == ctx.db.traps.end() ? SAI_NULL_OBJECT_ID : it->second.oid, pkt);
}

void FakeSaiPipeline::countIngress(
    sai_object_id_t port,
    const PacketMetadata& meta) {
  fs_->stats.add(port, SAI_PORT_STAT_IF_IN_OCTETS, meta.pktLen + kFcsBytes);
  if (meta.dstMac.isBroadcast()) {
    fs_->stats.add(port, SAI_PORT_STAT_IF_IN_BROADCAST_PKTS);
  } else if (meta.dstMac.isMulticast()) {
    fs_->stats.add(port, SAI_PORT_STAT_IF_IN_MULTICAST_PKTS);
  } else {
    fs_->stats.add(port, SAI_PORT_STAT_IF_IN_UCAST_PKTS);
  }
}

uint8_t FakeSaiPipeline::trafficClass(
    const ForwardingDb& db,
    sai_object_id_t ingressPort,
    const PacketMetadata& meta) const {
  if (meta.isMpls) {
    return db.mplsExpToTc ? (*db.mplsExpToTc)[meta.mplsExp & 0x07] : 0;
  }
  if (!(meta.isIPv4 || meta.isIPv6)) {
    return 0;
  }
  // Ports without their own map, and the CPU port, use the switch-wide one
  auto portIt = db.ports.find(ingressPort);
  auto mapId = portIt != db.ports.end() &&
          portIt->second.dscpToTcMap != SAI_NULL_OBJECT_ID
      ? portIt->second.dscpToTcMap
      : db.switchDscpToTcMap;
  auto mapIt = db.dscpToTc.find(mapId);
  return mapIt == db.dscpToTc.end() ? 0 : mapIt->second[meta.dscp & 0x3F];
}

uint32_t FakeSaiPipeline::hashPacket(
    const FwdHash& v4,
    const FwdHash& v6,
    const PacketMetadata& meta,
    sai_object_id_t ingressPort) const {
  if (meta.isMpls) {
    return hashMpls(v4, v6, meta, ingressPort);
  }
  const auto& config = meta.isIPv6 ? v6 : v4;
  auto has = [&](sai_native_hash_field_t field) {
    return config.fields == 0 ? (field == SAI_NATIVE_HASH_FIELD_SRC_IP ||
                                 field == SAI_NATIVE_HASH_FIELD_DST_IP ||
                                 field == SAI_NATIVE_HASH_FIELD_IP_PROTOCOL ||
                                 field == SAI_NATIVE_HASH_FIELD_L4_SRC_PORT ||
                                 field == SAI_NATIVE_HASH_FIELD_L4_DST_PORT)
                              : (config.fields & (1ULL << field)) != 0;
  };
  uint32_t hash = folly::hash::fnv32_buf(&config.seed, sizeof(config.seed));
  auto mix = [&](const void* data, size_t len) {
    hash = folly::hash::fnv32_buf(data, len, hash);
  };
  if (meta.isIPv4 || meta.isIPv6) {
    if (has(SAI_NATIVE_HASH_FIELD_SRC_IP)) {
      mix(meta.srcIP.bytes(), meta.srcIP.byteCount());
    }
    if (has(SAI_NATIVE_HASH_FIELD_DST_IP)) {
      mix(meta.dstIP.bytes(), meta.dstIP.byteCount());
    }
    if (has(SAI_NATIVE_HASH_FIELD_IP_PROTOCOL)) {
      mix(&meta.ipProto, sizeof(meta.ipProto));
    }
    if (has(SAI_NATIVE_HASH_FIELD_L4_SRC_PORT)) {
      mix(&meta.l4SrcPort, sizeof(meta.l4SrcPort));
    }
    if (has(SAI_NATIVE_HASH_FIELD_L4_DST_PORT)) {
      mix(&meta.l4DstPort, sizeof(meta.l4DstPort));
    }
  } else {
    mix(meta.srcMac.bytes(), folly::MacAddress::SIZE);
    mix(meta.dstMac.bytes(), folly::MacAddress::SIZE);
  }
  if (has(SAI_NATIVE_HASH_FIELD_IN_PORT)) {
    mix(&ingressPort, sizeof(ingressPort));
  }
  if (has(SAI_NATIVE_HASH_FIELD_VLAN_ID)) {
    mix(&meta.vlanId, sizeof(meta.vlanId));
  }
  if (has(SAI_NATIVE_HASH_FIELD_ETHERTYPE)) {
    mix(&meta.etherType, sizeof(meta.etherType));
  }
  // The low bits of an FNV hash depend only on the low bits of each input
  // byte, and members are picked by hash modulo the group size, so mix the
  // high bits in
  return folly::hash::jenkins_rev_mix32(hash);
}

// --- Ingress port flow ---

void FakeSaiPipeline::ingress(Context& ctx, std::unique_ptr<folly::IOBuf> pkt) {
  if (ctx.depth > kMaxLoopbackDepth) {
    drop(ctx, "loopback depth exceeded");
    return;
  }
  auto meta = parsePacket(*pkt);
  const auto& db = ctx.db;
  bool fromCpu = ctx.ingressPort == SAI_NULL_OBJECT_ID;

  if (!fromCpu) {
    countIngress(ctx.ingressPort, meta);
    if (!meta.valid) {
      drop(ctx, "runt packet");
      return;
    }
    auto portIt = db.ports.find(ctx.ingressPort);
    if (portIt == db.ports.end() || !portIt->second.adminState) {
      drop(ctx, "ingress port down");
      return;
    }
    const auto& port = portIt->second;
    ctx.ingressLag = port.lag;
    ctx.l2If = port.lag != SAI_NULL_OBJECT_ID ? port.lag : ctx.ingressPort;
    ctx.vid = meta.vlanTagged && meta.vlanId != 0 ? meta.vlanId : port.pvid;
    ctx.tc = trafficClass(db, ctx.ingressPort, meta);
    ingressMirrorAndSample(ctx, *pkt, port);

    auto trapType = protocolTrap(meta);
    if (trapType && !applyTrap(ctx, *trapType, *pkt)) {
      return;
    }
  } else {
    if (!meta.valid) {
      drop(ctx, "runt packet");
      return;
    }
    ctx.vid = meta.vlanId;
    ctx.tc = trafficClass(db, db.cpuPort, meta);
  }

  // Ingress l2 interface type table
  auto rifIt = db.l2IfToPortRif.find(ctx.l2If);
  if (!fromCpu && rifIt != db.l2IfToPortRif.end()) {
    ctx.ingressRif = rifIt->second;
    if (!applyIngressAcls(ctx, *pkt, meta)) {
      return;
    }
    routerFlow(ctx, std::move(pkt), meta);
    return;
  }
  auto bpIt = db.l2IfToBridgePort.find(ctx.l2If);
  if (!fromCpu && bpIt == db.l2IfToBridgePort.end()) {
    drop(ctx, "no l2 interface");
    return;
  }
  if (!fromCpu) {
    ctx.ingressBridgePort = bpIt->second;
  }
  auto vlanIt = db.vlans.find(ctx.vid);
  if (vlanIt != db.vlans.end() && vlanIt->second.rif != SAI_NULL_OBJECT_ID &&
      db.isRouterMac(meta.dstMac, vlanIt->second.rif, ctx.vid)) {
    ctx.ingressRif = vlanIt->second.rif;
  }
  if (!applyIngressAcls(ctx, *pkt, meta)) {
    return;
  }
  if (fromCpu && vlanIt == db.vlans.end()) {
    routerFlow(ctx, std::move(pkt), meta);
    return;
  }
  bridgeFlow(ctx, std::move(pkt), meta);
}

// --- Ingress ACL ---

FakeSaiPipeline::AclDecision FakeSaiPipeline::evaluateAcls(
    Context& ctx,
    const std::vector<sai_object_id_t>& tables,
    const PacketMetadata& meta,
    sai_object_id_t outPort) {
  AclDecision decision;
  if (tables.empty()) {
    return decision;
  }
  const auto& db = ctx.db;
  AclKeys keys(db, meta, ctx.vr(), ctx.vid);
  auto portIt = db.ports.find(ctx.ingressPort);
  uint32_t portUserMeta =
      portIt == db.ports.end() ? 0 : portIt->second.userMeta;
  // Tables in a group are looked up in parallel: first match in each table.
  for (auto tableId : tables) {
    auto tableIt = db.aclTables.find(tableId);
    if (tableIt == db.aclTables.end()) {
      continue;
    }
    for (const auto& entry : tableIt->second.entries) {
      if (!aclEntryMatches(
              entry,
              meta,
              db,
              keys,
              ctx.ingressPort,
              outPort,
              ctx.vid,
              ctx.tc,
              portUserMeta)) {
        continue;
      }
      if (entry.actionCounterEnable) {
        // ACL counters keep their counts under the counter attribute ids;
        // like port octets, the bytes include the FCS
        fs_->stats.add(entry.actionCounterData, SAI_ACL_COUNTER_ATTR_PACKETS);
        fs_->stats.add(
            entry.actionCounterData,
            SAI_ACL_COUNTER_ATTR_BYTES,
            meta.pktLen + kFcsBytes);
      }
      if (entry.actionPacketActionEnable) {
        switch (entry.actionPacketActionData) {
          case SAI_PACKET_ACTION_DROP:
          case SAI_PACKET_ACTION_DENY:
            decision.drop = true;
            break;
          case SAI_PACKET_ACTION_TRAP:
            decision.trap = true;
            break;
          case SAI_PACKET_ACTION_COPY:
          case SAI_PACKET_ACTION_LOG:
            decision.copy = true;
            break;
          case SAI_PACKET_ACTION_COPY_CANCEL:
            decision.copy = false;
            break;
          default:
            break;
        }
      }
      if (entry.actionSetTCEnable) {
        decision.tc = entry.actionSetTCData;
      }
      if (entry.actionSetDSCPEnable) {
        decision.dscp = entry.actionSetDSCPData;
      }
      if (entry.actionSetUserTrapEnable) {
        decision.userTrap = entry.actionSetUserTrapData;
      }
      if (entry.actionRedirectEnable) {
        decision.redirect = entry.actionRedirectData;
      }
      if (entry.actionMirrorIngressEnable) {
        decision.ingressMirrors.insert(
            decision.ingressMirrors.end(),
            entry.actionMirrorIngressData.begin(),
            entry.actionMirrorIngressData.end());
      }
      if (entry.actionMirrorEgressEnable) {
        decision.egressMirrors.insert(
            decision.egressMirrors.end(),
            entry.actionMirrorEgressData.begin(),
            entry.actionMirrorEgressData.end());
      }
      break;
    }
  }
  return decision;
}

bool FakeSaiPipeline::applyIngressAcls(
    Context& ctx,
    folly::IOBuf& pkt,
    PacketMetadata& meta) {
  const auto& db = ctx.db;
  std::vector<sai_object_id_t> tables = db.switchIngressAclTables;
  auto portIt = db.ports.find(ctx.ingressPort);
  if (portIt != db.ports.end()) {
    tables.insert(
        tables.end(),
        portIt->second.ingressAclTables.begin(),
        portIt->second.ingressAclTables.end());
  }
  auto decision = evaluateAcls(ctx, tables, meta, SAI_NULL_OBJECT_ID);
  // Mirror copies are taken as received, even if the ACL drops the packet
  for (auto session : decision.ingressMirrors) {
    emitMirrorCopy(ctx, session, pkt, false);
  }
  ctx.aclEgressMirrors = std::move(decision.egressMirrors);
  if (decision.drop) {
    drop(ctx, "ingress ACL drop", true, SAI_IN_DROP_REASON_ACL_ANY);
    return false;
  }
  if (decision.tc) {
    ctx.tc = *decision.tc;
  }
  if (decision.dscp) {
    writeDscp(pkt, meta, *decision.dscp);
  }
  if (decision.redirect != SAI_NULL_OBJECT_ID) {
    ctx.redirect = decision.redirect;
  }
  // FBOSS selects the CPU queue with SET_TC, or a user trap whose trap group
  // carries the same queue (SaiAclTableManager::addAclEntry).
  std::optional<uint8_t> cpuQueue;
  if (decision.userTrap == SAI_NULL_OBJECT_ID) {
    cpuQueue = decision.tc.value_or(0);
  }
  if (decision.trap) {
    punt(ctx, decision.userTrap, pkt, cpuQueue);
    return false;
  }
  if (decision.copy) {
    punt(ctx, decision.userTrap, pkt, cpuQueue);
  }
  return true;
}

// --- .1Q bridge flow ---

const FwdFdbEntry* FakeSaiPipeline::fdbLookup(
    const ForwardingDb& db,
    uint16_t vid,
    const folly::MacAddress& mac) const {
  auto it = db.fdb.find(FwdFdbKey{vid, mac});
  return it == db.fdb.end() ? nullptr : &it->second;
}

void FakeSaiPipeline::learn(
    Context& ctx,
    const FwdVlan& vlan,
    uint16_t vid,
    const PacketMetadata& meta) {
  if (ctx.ingressBridgePort == SAI_NULL_OBJECT_ID ||
      meta.srcMac.isMulticast() || meta.srcMac.u64HBO() == 0) {
    return;
  }
  auto bpIt = ctx.db.bridgePorts.find(ctx.ingressBridgePort);
  if (bpIt == ctx.db.bridgePorts.end()) {
    return;
  }
  auto mode = bpIt->second.learningMode;
  if (mode != SAI_BRIDGE_PORT_FDB_LEARNING_MODE_HW &&
      mode != SAI_BRIDGE_PORT_FDB_LEARNING_MODE_FDB_NOTIFICATION) {
    return;
  }
  FwdFdbKey key{vid, meta.srcMac};
  auto programmed = fdbLookup(ctx.db, vid, meta.srcMac);
  if (programmed &&
      (programmed->bridgePort == ctx.ingressBridgePort ||
       programmed->isStatic)) {
    return;
  }
  auto learnedIt = learnedFdb_.find(key);
  bool notified = learnedIt != learnedFdb_.end();
  if (notified && learnedIt->second == ctx.ingressBridgePort) {
    return;
  }
  auto oldBridgePort = notified
      ? learnedIt->second
      : (programmed ? programmed->bridgePort
                    : sai_object_id_t{SAI_NULL_OBJECT_ID});
  if (oldBridgePort != SAI_NULL_OBJECT_ID) {
    ctx.result.learned.push_back(
        {vlan.oid, meta.srcMac, oldBridgePort, SAI_FDB_EVENT_AGED});
  }
  learnedFdb_[key] = ctx.ingressBridgePort;
  ctx.result.learned.push_back({vlan.oid, meta.srcMac, ctx.ingressBridgePort});
}

void FakeSaiPipeline::bridgeFlow(
    Context& ctx,
    std::unique_ptr<folly::IOBuf> pkt,
    PacketMetadata& meta) {
  const auto& db = ctx.db;
  auto vlanIt = db.vlans.find(ctx.vid);
  if (vlanIt == db.vlans.end()) {
    drop(ctx, "unknown VLAN");
    return;
  }
  if (ctx.ingressBridgePort != SAI_NULL_OBJECT_ID) {
    auto bpIt = db.bridgePorts.find(ctx.ingressBridgePort);
    if (bpIt == db.bridgePorts.end() || !bpIt->second.adminState) {
      drop(ctx, "bridge port down");
      return;
    }
  }
  learn(ctx, vlanIt->second, ctx.vid, meta);

  // L3 interface table
  if (ctx.ingressRif != SAI_NULL_OBJECT_ID) {
    routerFlow(ctx, std::move(pkt), meta);
    return;
  }

  if (!meta.dstMac.isMulticast()) {
    sai_object_id_t egressBp = SAI_NULL_OBJECT_ID;
    if (auto fdb = fdbLookup(db, ctx.vid, meta.dstMac)) {
      egressBp = fdb->bridgePort;
    } else {
      auto learnedIt = learnedFdb_.find(FwdFdbKey{ctx.vid, meta.dstMac});
      if (learnedIt != learnedFdb_.end()) {
        egressBp = learnedIt->second;
      }
    }
    if (egressBp != SAI_NULL_OBJECT_ID) {
      if (egressBp == ctx.ingressBridgePort) {
        drop(
            ctx,
            "same port bridging",
            true,
            SAI_IN_DROP_REASON_L2_LOOPBACK_FILTER);
        return;
      }
      bridgePortEgress(ctx, std::move(pkt), meta, egressBp, ctx.vid);
      return;
    }
  }
  // Unknown unicast, broadcast and multicast: SAI default is flood.
  flood(ctx, *pkt, meta, ctx.vid);
}

void FakeSaiPipeline::flood(
    Context& ctx,
    const folly::IOBuf& pkt,
    const PacketMetadata& meta,
    uint16_t vid) {
  auto vlanIt = ctx.db.vlans.find(vid);
  if (vlanIt == ctx.db.vlans.end()) {
    drop(ctx, "flood to unknown VLAN");
    return;
  }
  for (const auto& member : vlanIt->second.members) {
    if (member.bridgePort != ctx.ingressBridgePort) {
      bridgePortEgress(ctx, pkt.clone(), meta, member.bridgePort, vid);
    }
  }
}

// --- .1Q uni-router flow ---

void FakeSaiPipeline::routerFlow(
    Context& ctx,
    std::unique_ptr<folly::IOBuf> pkt,
    PacketMetadata& meta) {
  const auto& db = ctx.db;
  bool fromCpu = ctx.ingressPort == SAI_NULL_OBJECT_ID;
  if (!fromCpu && !db.isRouterMac(meta.dstMac, ctx.ingressRif, ctx.vid)) {
    drop(ctx, "not router MAC");
    return;
  }
  if (meta.isMpls) {
    mplsFlow(ctx, std::move(pkt), meta);
    return;
  }
  if (!(meta.isIPv4 || meta.isIPv6)) {
    drop(ctx, "non-IP packet to router");
    return;
  }
  if (meta.dstIP.isMulticast()) {
    drop(ctx, "IP multicast not modeled");
    return;
  }
  if (ctx.redirect != SAI_NULL_OBJECT_ID) {
    forwardToNextHop(ctx, std::move(pkt), meta, ctx.redirect);
    return;
  }
  if (const auto* vxlan = matchVxlanTerm(ctx, meta)) {
    pkt = decapVxlan(ctx, std::move(pkt), meta, *vxlan);
    if (!pkt) {
      return;
    }
  } else if (const auto* term = matchTunnelTerm(ctx, meta)) {
    pkt = decapIpInIp(ctx, std::move(pkt), meta, *term);
    if (!pkt) {
      return;
    }
    if (meta.dstIP.isMulticast()) {
      drop(ctx, "IP multicast not modeled");
      return;
    }
  }
  routeAndForward(ctx, std::move(pkt), meta);
}

void FakeSaiPipeline::routeAndForward(
    Context& ctx,
    std::unique_ptr<folly::IOBuf> pkt,
    PacketMetadata& meta) {
  const auto& db = ctx.db;
  // My SID table
  if (meta.isIPv6 && mySidFlow(ctx, pkt, meta)) {
    return;
  }
  // Router table
  auto route = routeLookup(db, ctx.vr(), meta.dstIP);
  if (!route) {
    drop(
        ctx,
        "no route",
        true,
        meta.isIPv4 ? SAI_IN_DROP_REASON_LPM4_MISS
                    : SAI_IN_DROP_REASON_LPM6_MISS);
    return;
  }
  countCounter(route->counter, meta.pktLen);
  if (route->neighborRif != SAI_NULL_OBJECT_ID) {
    routeToNeighbor(
        ctx, std::move(pkt), meta, route->neighborRif, meta.dstIP, false);
    return;
  }
  switch (route->action) {
    case SAI_PACKET_ACTION_DROP:
    case SAI_PACKET_ACTION_DENY:
      drop(ctx, "route action drop", true, SAI_IN_DROP_REASON_BLACKHOLE_ROUTE);
      return;
    case SAI_PACKET_ACTION_TRAP:
      puntToCpu(ctx, *pkt, meta);
      return;
    case SAI_PACKET_ACTION_COPY:
    case SAI_PACKET_ACTION_LOG:
      puntToCpu(ctx, *pkt, meta);
      break;
    default:
      break;
  }
  forwardToNextHop(ctx, std::move(pkt), meta, route->nextHop);
}

bool FakeSaiPipeline::routesToCpu(
    const Context& ctx,
    sai_object_id_t vr,
    const folly::IPAddress& dst) const {
  const auto* route = routeLookup(ctx.db, vr, dst);
  return route &&
      (route->action == SAI_PACKET_ACTION_TRAP ||
       route->nextHop == ctx.db.cpuPort);
}

void FakeSaiPipeline::forwardToNextHop(
    Context& ctx,
    std::unique_ptr<folly::IOBuf> pkt,
    PacketMetadata& meta,
    sai_object_id_t nextHop) {
  const auto& db = ctx.db;
  if (nextHop == SAI_NULL_OBJECT_ID) {
    drop(ctx, "route without next hop");
    return;
  }
  switch (sai_object_type_query(nextHop)) {
    case SAI_OBJECT_TYPE_PORT:
      if (nextHop == db.cpuPort) {
        puntToCpu(ctx, *pkt, meta);
      } else {
        drop(ctx, "route to non-CPU port");
      }
      return;
    case SAI_OBJECT_TYPE_ROUTER_INTERFACE:
      // Connected subnet: the destination itself is the neighbor
      routeToNeighbor(ctx, std::move(pkt), meta, nextHop, meta.dstIP, false);
      return;
    case SAI_OBJECT_TYPE_NEXT_HOP_GROUP: {
      // Next hop group table
      auto nhgIt = db.nextHopGroups.find(nextHop);
      if (nhgIt == db.nextHopGroups.end() || nhgIt->second.empty()) {
        drop(ctx, "empty next hop group");
        return;
      }
      const auto& members = nhgIt->second;
      nextHop = members
          [hashPacket(db.ecmpHashV4, db.ecmpHashV6, meta, ctx.ingressPort) %
           members.size()];
      break;
    }
    default:
      break;
  }

  // Next hop table
  auto nhIt = db.nextHops.find(nextHop);
  if (nhIt == db.nextHops.end()) {
    drop(ctx, "next hop not found");
    return;
  }
  if (nhIt->second.type == SAI_NEXT_HOP_TYPE_MPLS) {
    pushLabels(ctx, std::move(pkt), meta, nhIt->second);
    return;
  }
  if (nhIt->second.type == SAI_NEXT_HOP_TYPE_TUNNEL_ENCAP) {
    if (db.vxlanTunnels.count(nhIt->second.tunnel)) {
      encapVxlan(ctx, std::move(pkt), meta, nhIt->second);
    } else {
      encapIpInIp(ctx, std::move(pkt), meta, nhIt->second);
    }
    return;
  }
#if SAI_API_VERSION >= SAI_VERSION(1, 12, 0)
  if (nhIt->second.type == SAI_NEXT_HOP_TYPE_SRV6_SIDLIST) {
    srv6EncapFlow(ctx, std::move(pkt), meta, nextHop);
    return;
  }
#endif
  if (nhIt->second.type != SAI_NEXT_HOP_TYPE_IP) {
    drop(ctx, "next hop type not modeled");
    return;
  }
  routeToNeighbor(
      ctx,
      std::move(pkt),
      meta,
      nhIt->second.rif,
      nhIt->second.ip,
      nhIt->second.disableTtlDecrement);
}

void FakeSaiPipeline::routeToNeighbor(
    Context& ctx,
    std::unique_ptr<folly::IOBuf> pkt,
    PacketMetadata& meta,
    sai_object_id_t rifId,
    const folly::IPAddress& neighborIp,
    bool disableTtlDecrement) {
  const auto& db = ctx.db;
  auto rifIt = db.rifs.find(rifId);
  if (rifIt == db.rifs.end()) {
    drop(ctx, "egress router interface not found");
    return;
  }
  const auto& rif = rifIt->second;

  // Neighbor-Forwarding table
  auto nbrIt = db.neighbors.find(FwdNeighborKey{rifId, neighborIp});
  if (nbrIt == db.neighbors.end()) {
    applyTrap(
        ctx,
        SAI_HOSTIF_TRAP_TYPE_NEIGHBOR_MISS,
        *pkt,
        "neighbor miss",
        SAI_IN_DROP_REASON_UNRESOLVED_NEXT_HOP);
    return;
  }
  const auto& neighbor = nbrIt->second;
  if (!neighbor.isLocal) {
    drop(ctx, "remote neighbor: fabric egress not modeled");
    return;
  }
  // Neighbor-Encapsulation table
  auto dstMac = neighbor.dstMac;
  if (neighbor.encapIndex != 0) {
    auto encapIt = db.neighborEncap.find(neighbor.encapIndex);
    if (encapIt == db.neighborEncap.end()) {
      drop(ctx, "neighbor encap index not found");
      return;
    }
    dstMac = encapIt->second;
  }

  sai_object_id_t egressL2If = rif.l2If;
  auto sysPortIt = db.systemPortToPort.find(egressL2If);
  if (sysPortIt != db.systemPortToPort.end()) {
    egressL2If = sysPortIt->second;
  }
  auto egressPortIt = db.ports.find(egressL2If);
  if (ctx.skipTtlDecrement ||
      (egressPortIt != db.ports.end() &&
       egressPortIt->second.disableTtlDecrement)) {
    disableTtlDecrement = true;
  }

  // ERIF check table. A FORWARD action on the TTL error trap is FBOSS's
  // TTL_0 rx reason (SAI_TTL0_PACKET_FORWARD_ENABLE): forward, TTL floors at 0.
  if (!disableTtlDecrement && meta.ttl <= 1) {
    auto ttlTrapIt = db.traps.find(SAI_HOSTIF_TRAP_TYPE_TTL_ERROR);
    if (ttlTrapIt == db.traps.end() ||
        ttlTrapIt->second.action != SAI_PACKET_ACTION_FORWARD) {
      applyTrap(
          ctx,
          SAI_HOSTIF_TRAP_TYPE_TTL_ERROR,
          *pkt,
          "TTL expired",
          SAI_IN_DROP_REASON_TTL);
      return;
    }
    disableTtlDecrement = meta.ttl == 0;
  }
  if (rif.mtu != 0 && meta.l3Len() > rif.mtu) {
    applyTrap(
        ctx,
        SAI_HOSTIF_TRAP_TYPE_L3_MTU_ERROR,
        *pkt,
        "MTU exceeded",
        SAI_IN_DROP_REASON_EXCEEDS_L3_MTU);
    return;
  }

  // Packet rewrite + Egress_L3_interface table
  pkt->unshare();
  auto srcMac = rif.srcMac.u64HBO() == 0 ? db.switchSrcMac : rif.srcMac;
  writeMacs(*pkt, dstMac, srcMac);
  meta.dstMac = dstMac;
  meta.srcMac = srcMac;
  if (!disableTtlDecrement) {
    decrementTtl(*pkt, meta);
    meta.ttl--;
  }

  if (rif.type == SAI_ROUTER_INTERFACE_TYPE_VLAN) {
    if (auto fdb = fdbLookup(db, rif.vid, dstMac)) {
      bridgePortEgress(ctx, std::move(pkt), meta, fdb->bridgePort, rif.vid);
    } else {
      ctx.ingressBridgePort = SAI_NULL_OBJECT_ID;
      flood(ctx, *pkt, meta, rif.vid);
    }
    return;
  }
  if (db.systemPortToPort.empty() ||
      sai_object_type_query(rif.l2If) != SAI_OBJECT_TYPE_SYSTEM_PORT ||
      sysPortIt != db.systemPortToPort.end()) {
    pkt = setVlanTag(std::move(pkt), meta, std::nullopt);
    l2InterfaceEgress(ctx, std::move(pkt), meta, egressL2If);
    return;
  }
  drop(ctx, "system port has no local port");
}

// --- Egress ---

void FakeSaiPipeline::bridgePortEgress(
    Context& ctx,
    std::unique_ptr<folly::IOBuf> pkt,
    PacketMetadata meta,
    sai_object_id_t bridgePort,
    uint16_t vid) {
  const auto& db = ctx.db;
  auto bpIt = db.bridgePorts.find(bridgePort);
  if (bpIt == db.bridgePorts.end() || !bpIt->second.adminState) {
    drop(ctx, "egress bridge port down", false);
    return;
  }
  // Egress vlan filtering table: tagging mode of the member
  bool tagged = false;
  auto vlanIt = db.vlans.find(vid);
  if (vlanIt != db.vlans.end()) {
    for (const auto& member : vlanIt->second.members) {
      if (member.bridgePort == bridgePort) {
        tagged = member.tagged;
        break;
      }
    }
  }
  pkt = setVlanTag(
      std::move(pkt),
      meta,
      tagged ? std::optional<uint16_t>(vid) : std::nullopt);
  l2InterfaceEgress(ctx, std::move(pkt), meta, bpIt->second.l2If);
}

void FakeSaiPipeline::l2InterfaceEgress(
    Context& ctx,
    std::unique_ptr<folly::IOBuf> pkt,
    PacketMetadata meta,
    sai_object_id_t l2If) {
  if (isLagObject(l2If)) {
    // Egress LAG table
    auto lagIt = ctx.db.lags.find(l2If);
    if (lagIt == ctx.db.lags.end() || lagIt->second.egressMembers.empty()) {
      drop(ctx, "LAG has no egress members", false);
      return;
    }
    const auto& members = lagIt->second.egressMembers;
    l2If = members
        [hashPacket(ctx.db.lagHashV4, ctx.db.lagHashV6, meta, ctx.ingressPort) %
         members.size()];
  }
  if (!isPortObject(l2If)) {
    drop(ctx, "egress interface is not a port", false);
    return;
  }
  portEgress(ctx, std::move(pkt), meta, l2If, true);
}

void FakeSaiPipeline::portEgress(
    Context& ctx,
    std::unique_ptr<folly::IOBuf> pkt,
    const PacketMetadata& meta,
    sai_object_id_t port,
    bool applyEgressAcl) {
  const auto& db = ctx.db;
  auto portIt = db.ports.find(port);
  if (portIt == db.ports.end()) {
    drop(ctx, "egress port not found", false);
    return;
  }
  if (!portIt->second.adminState) {
    fs_->stats.add(port, SAI_PORT_STAT_IF_OUT_DISCARDS);
    drop(ctx, "egress port down", false);
    return;
  }
  AclDecision egressAcl;
  if (applyEgressAcl) {
    egressAcl = evaluateAcls(ctx, db.egressAclTables, meta, port);
    if (egressAcl.drop) {
      fs_->stats.add(port, SAI_PORT_STAT_IF_OUT_DISCARDS);
      drop(ctx, "egress ACL drop", false);
      return;
    }
  }

  const auto& egressPort = portIt->second;
  if (egressPort.mtu != 0 && meta.pktLen + kFcsBytes > egressPort.mtu) {
    fs_->stats.add(port, SAI_PORT_STAT_IF_OUT_DISCARDS);
    drop(ctx, "port MTU exceeded", false);
    return;
  }
  auto queueMapId = egressPort.tcToQueueMap;
  if (queueMapId == SAI_NULL_OBJECT_ID) {
    queueMapId = egressPort.systemPortTcToQueueMap != SAI_NULL_OBJECT_ID
        ? egressPort.systemPortTcToQueueMap
        : db.switchTcToQueueMap;
  }
  auto queueMapIt = db.tcToQueue.find(queueMapId);
  uint8_t queue =
      queueMapIt == db.tcToQueue.end() || ctx.tc >= queueMapIt->second.size()
      ? ctx.tc
      : queueMapIt->second[ctx.tc];
  countQueue(db, port, queue, meta.pktLen);

  fs_->stats.add(port, SAI_PORT_STAT_IF_OUT_OCTETS, meta.pktLen + kFcsBytes);
  if (meta.dstMac.isBroadcast()) {
    fs_->stats.add(port, SAI_PORT_STAT_IF_OUT_BROADCAST_PKTS);
  } else if (meta.dstMac.isMulticast()) {
    fs_->stats.add(port, SAI_PORT_STAT_IF_OUT_MULTICAST_PKTS);
  } else {
    fs_->stats.add(port, SAI_PORT_STAT_IF_OUT_UCAST_PKTS);
  }

  if (!ctx.mirrorCopy) {
    egressMirrorAndSample(
        ctx, *pkt, port, portIt->second, egressAcl.egressMirrors);
  }

  if (egressPort.loopback) {
    loopbackQueue_.push_back({port, std::move(pkt), ctx.depth + 1});
    return;
  }
  ctx.result.egress.push_back({port, std::move(pkt)});
}

} // namespace facebook::fboss
