// Copyright (c) Meta Platforms, Inc. and affiliates.
//
// This source code is licensed under the BSD-style license found in the
// LICENSE file in the root directory of this source tree.
#include "fboss/agent/hw/sai/fake/FakeSai.h"
#include "fboss/agent/hw/sai/fake/FakeSaiPipeline.h"
#include "fboss/agent/hw/sai/fake/FakeSaiPipelineContext.h"

#include <cstring>

namespace facebook::fboss {

#if SAI_API_VERSION >= SAI_VERSION(1, 12, 0)

using namespace fake_pkt;

namespace {

constexpr uint8_t kIpProtoIpInIp = 4;
constexpr uint8_t kIpProtoIPv6 = 41;
// SAI_TUNNEL_ATTR_ENCAP_TTL_VAL default; FBOSS never sets it
constexpr uint8_t kEncapPipeTtl = 255;

using Uint128 = unsigned __int128;

Uint128 toUint128(const folly::IPAddressV6& ip) {
  Uint128 value = 0;
  for (auto byte : ip.toByteArray()) {
    value = (value << 8) | byte;
  }
  return value;
}

folly::IPAddressV6 fromUint128(Uint128 value) {
  folly::ByteArray16 bytes;
  for (int i = 15; i >= 0; --i) {
    bytes[i] = static_cast<uint8_t>(value);
    value >>= 8;
  }
  return folly::IPAddressV6(bytes);
}

// Bits of an address after the first `bits` bits
Uint128 bitsAfter(unsigned bits) {
  return bits >= 128 ? 0 : ~Uint128(0) >> bits;
}

// Drops the usidLen-bit uSID that follows the locator block and shifts the
// rest of the carrier up behind the block.
folly::IPAddressV6
usidShift(const folly::IPAddressV6& dst, unsigned blockLen, unsigned usidLen) {
  auto value = toUint128(dst);
  auto rest = (value & bitsAfter(blockLen + usidLen)) << usidLen;
  return fromUint128((value & ~bitsAfter(blockLen)) | rest);
}

bool hasPsp(sai_int32_t flavor) {
  return flavor == SAI_MY_SID_ENTRY_ENDPOINT_BEHAVIOR_FLAVOR_PSP ||
      flavor == SAI_MY_SID_ENTRY_ENDPOINT_BEHAVIOR_FLAVOR_PSP_AND_USP ||
      flavor == SAI_MY_SID_ENTRY_ENDPOINT_BEHAVIOR_FLAVOR_PSP_AND_USD ||
      flavor == SAI_MY_SID_ENTRY_ENDPOINT_BEHAVIOR_FLAVOR_PSP_AND_USP_AND_USD;
}

bool hasUsd(sai_int32_t flavor) {
  return flavor == SAI_MY_SID_ENTRY_ENDPOINT_BEHAVIOR_FLAVOR_USD ||
      flavor == SAI_MY_SID_ENTRY_ENDPOINT_BEHAVIOR_FLAVOR_USD_AND_USP ||
      flavor == SAI_MY_SID_ENTRY_ENDPOINT_BEHAVIOR_FLAVOR_PSP_AND_USD ||
      flavor == SAI_MY_SID_ENTRY_ENDPOINT_BEHAVIOR_FLAVOR_PSP_AND_USP_AND_USD;
}

const FwdRoute* FOLLY_NULLABLE lookupRoute(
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

// Resolves a next hop group to one member; other next hops pass through.
sai_object_id_t
pickMember(const ForwardingDb& db, sai_object_id_t nextHop, uint32_t hash) {
  if (sai_object_type_query(nextHop) != SAI_OBJECT_TYPE_NEXT_HOP_GROUP) {
    return nextHop;
  }
  auto it = db.nextHopGroups.find(nextHop);
  if (it == db.nextHopGroups.end() || it->second.empty()) {
    return SAI_NULL_OBJECT_ID;
  }
  return it->second[hash % it->second.size()];
}

uint8_t* writableL3(folly::IOBuf& pkt, const PacketMetadata& meta) {
  pkt.unshare();
  pkt.coalesce();
  return pkt.writableData() + meta.l3Offset;
}

void writeIPv6TrafficClass(uint8_t* l3, uint8_t tclass) {
  l3[0] = (l3[0] & 0xF0) | (tclass >> 4);
  l3[1] = (l3[1] & 0x0F) | ((tclass & 0x0F) << 4);
}

void writeTtlAndTos(
    folly::IOBuf& pkt,
    PacketMetadata& meta,
    uint8_t ttl,
    uint8_t dscp,
    uint8_t ecn) {
  auto* l3 = writableL3(pkt, meta);
  uint8_t tos = (dscp << 2) | (ecn & 0x03);
  if (meta.isIPv4) {
    l3[1] = tos;
    l3[kIPv4TtlOffset] = ttl;
    recalcIPv4Checksum(pkt, meta.l3Offset);
  } else {
    writeIPv6TrafficClass(l3, tos);
    l3[kIPv6HopLimitOffset] = ttl;
  }
  meta.ttl = ttl;
  meta.dscp = dscp;
  meta.ecn = ecn & 0x03;
}

void setDstIp(
    folly::IOBuf& pkt,
    PacketMetadata& meta,
    const folly::IPAddressV6& dst) {
  std::memcpy(writableL3(pkt, meta) + kIPv6DstOffset, dst.bytes(), 16);
  meta.dstIP = dst;
}

void setSegmentsLeft(folly::IOBuf& pkt, PacketMetadata& meta, uint8_t sl) {
  writableL3(pkt, meta);
  pkt.writableData()[meta.srhOffset + kSrhSegmentsLeftOffset] = sl;
  meta.srhSegmentsLeft = sl;
}

// Replaces bytes [begin, end) (at or after l3Offset) with insert and sets the
// ethertype in front of the L3 header. meta still describes the input.
std::unique_ptr<folly::IOBuf> spliceL3(
    folly::IOBuf& pkt,
    const PacketMetadata& meta,
    size_t begin,
    size_t end,
    folly::ByteRange insert,
    uint16_t etherType) {
  pkt.coalesce();
  const uint8_t* data = pkt.data();
  size_t len = pkt.length();
  size_t newLen = len - (end - begin) + insert.size();
  auto out = folly::IOBuf::create(newLen);
  uint8_t* dst = out->writableData();
  std::memcpy(dst, data, begin);
  if (!insert.empty()) {
    std::memcpy(dst + begin, insert.data(), insert.size());
  }
  std::memcpy(dst + begin + insert.size(), data + end, len - end);
  out->append(newLen);
  dst[meta.l3Offset - 2] = etherType >> 8;
  dst[meta.l3Offset - 1] = etherType & 0xFF;
  return out;
}

// Removes the outer IPv6 header and SRH. Null if the payload is not IP.
std::unique_ptr<folly::IOBuf> stripOuterIPv6(
    folly::IOBuf& pkt,
    PacketMetadata& meta) {
  uint16_t etherType;
  switch (meta.payloadProto()) {
    case kIpProtoIpInIp:
      etherType = kEtherTypeIPv4;
      break;
    case kIpProtoIPv6:
      etherType = kEtherTypeIPv6;
      break;
    default:
      return nullptr;
  }
  auto out = spliceL3(pkt, meta, meta.l3Offset, meta.l4Offset, {}, etherType);
  meta = parsePacket(*out);
  return out;
}

std::unique_ptr<folly::IOBuf> removeSrh(
    folly::IOBuf& pkt,
    PacketMetadata& meta) {
  auto out = spliceL3(
      pkt,
      meta,
      meta.srhOffset,
      meta.srhOffset + meta.srhLen,
      {},
      kEtherTypeIPv6);
  uint8_t* l3 = out->writableData() + meta.l3Offset;
  l3[kIPv6NextHeaderOffset] = meta.srhNextHeader;
  uint16_t payloadLen =
      ((l3[kIPv6PayloadLenOffset] << 8) | l3[kIPv6PayloadLenOffset + 1]) -
      meta.srhLen;
  l3[kIPv6PayloadLenOffset] = payloadLen >> 8;
  l3[kIPv6PayloadLenOffset + 1] = payloadLen & 0xFF;
  meta = parsePacket(*out);
  return out;
}

// Outer IPv6 header plus SRH. The reduced SRH omits the first segment, which
// only appears as the DA, and is left out entirely for a single segment.
std::vector<uint8_t> buildSrv6Header(
    const folly::IPAddressV6& src,
    const std::vector<folly::IPAddressV6>& segments,
    bool reduced,
    uint8_t payloadProto,
    size_t payloadLen,
    uint8_t hopLimit,
    uint8_t tclass,
    uint32_t flowLabel) {
  size_t srhSegments = reduced ? segments.size() - 1 : segments.size();
  size_t srhLen = srhSegments ? kSrhFixedLen + 16 * srhSegments : 0;
  std::vector<uint8_t> hdr(kIPv6HeaderLen + srhLen, 0);
  uint8_t* p = hdr.data();
  p[0] = 0x60 | (tclass >> 4);
  p[1] = ((tclass & 0x0F) << 4) | ((flowLabel >> 16) & 0x0F);
  p[2] = (flowLabel >> 8) & 0xFF;
  p[3] = flowLabel & 0xFF;
  auto ipPayloadLen = static_cast<uint16_t>(srhLen + payloadLen);
  p[kIPv6PayloadLenOffset] = ipPayloadLen >> 8;
  p[kIPv6PayloadLenOffset + 1] = ipPayloadLen & 0xFF;
  p[kIPv6NextHeaderOffset] = srhLen ? kIpProtoRouting : payloadProto;
  p[kIPv6HopLimitOffset] = hopLimit;
  std::memcpy(p + kIPv6SrcOffset, src.bytes(), 16);
  std::memcpy(p + kIPv6DstOffset, segments.front().bytes(), 16);
  if (srhLen) {
    uint8_t* srh = p + kIPv6HeaderLen;
    srh[0] = payloadProto;
    srh[1] = (srhLen - kSrhFixedLen) / 8;
    srh[2] = kRoutingTypeSrh;
    srh[kSrhSegmentsLeftOffset] = segments.size() - 1;
    srh[4] = srhSegments - 1; // last entry
    // Segment List[0] is the final segment
    for (size_t i = 0; i < srhSegments; ++i) {
      std::memcpy(
          srh + kSrhFixedLen + 16 * i,
          segments[segments.size() - 1 - i].bytes(),
          16);
    }
  }
  return hdr;
}

} // namespace

bool FakeSaiPipeline::mySidFlow(
    Context& ctx,
    std::unique_ptr<folly::IOBuf>& pkt,
    PacketMetadata& meta) {
  auto tableIt = ctx.db.mySidTables.find(ctx.vr());
  if (tableIt == ctx.db.mySidTables.end()) {
    return false;
  }
  auto it = tableIt->second.longestMatch(meta.dstIP, meta.dstIP.bitCount());
  if (it == tableIt->second.end()) {
    return false;
  }
  const auto& entry = it->value();
  switch (entry.packetAction) {
    case SAI_PACKET_ACTION_DROP:
    case SAI_PACKET_ACTION_DENY:
      drop(
          ctx,
          "my SID action drop",
          true,
          SAI_IN_DROP_REASON_SRV6_LOCAL_SID_DROP);
      return true;
    case SAI_PACKET_ACTION_TRAP:
      puntToCpu(ctx, *pkt, meta);
      return true;
    case SAI_PACKET_ACTION_COPY:
    case SAI_PACKET_ACTION_LOG:
      puntToCpu(ctx, *pkt, meta);
      break;
    default:
      break;
  }
  switch (entry.behavior) {
    case SAI_MY_SID_ENTRY_ENDPOINT_BEHAVIOR_UN:
    case SAI_MY_SID_ENTRY_ENDPOINT_BEHAVIOR_UA:
      srv6EndpointShift(ctx, std::move(pkt), meta, entry);
      break;
#if SAI_API_VERSION >= SAI_VERSION(1, 16, 1)
    case SAI_MY_SID_ENTRY_ENDPOINT_BEHAVIOR_UDT46:
      srv6DecapAndLookup(ctx, std::move(pkt), meta, entry);
      break;
#endif
    case SAI_MY_SID_ENTRY_ENDPOINT_BEHAVIOR_B6_ENCAPS_RED:
      srv6BindingEncap(ctx, std::move(pkt), meta, entry);
      break;
    default:
      drop(
          ctx,
          "my SID behavior not modeled",
          true,
          SAI_IN_DROP_REASON_SRV6_LOCAL_SID_DROP);
      break;
  }
  return true;
}

void FakeSaiPipeline::srv6EndpointShift(
    Context& ctx,
    std::unique_ptr<folly::IOBuf> pkt,
    PacketMetadata& meta,
    const FwdMySid& entry) {
  if (meta.ttl <= 1) {
    applyTrap(
        ctx,
        SAI_HOSTIF_TRAP_TYPE_TTL_ERROR,
        *pkt,
        "TTL expired",
        SAI_IN_DROP_REASON_TTL);
    return;
  }
  const auto& dst = meta.dstIP.asV6();
  if (toUint128(dst) & bitsAfter(entry.prefixLen())) {
    setDstIp(
        *pkt,
        meta,
        usidShift(dst, entry.blockLen, entry.nodeLen + entry.functionLen));
  } else if (meta.hasSrh && meta.srhSegmentsLeft > 0) {
    // End of the uSID carrier: the next carrier comes from the SRH
    uint8_t segmentsLeft = meta.srhSegmentsLeft - 1;
    if (segmentsLeft > meta.srhLastEntry) {
      drop(
          ctx,
          "my SID: segments left beyond last entry",
          true,
          SAI_IN_DROP_REASON_SRV6_LOCAL_SID_DROP);
      return;
    }
    auto next = srhSegment(*pkt, meta, segmentsLeft);
    setSegmentsLeft(*pkt, meta, segmentsLeft);
    setDstIp(*pkt, meta, next);
    if (segmentsLeft == 0 && hasPsp(entry.flavor)) {
      pkt = removeSrh(*pkt, meta);
    }
  } else if (hasUsd(entry.flavor)) {
    auto inner = stripOuterIPv6(*pkt, meta);
    if (!inner) {
      drop(
          ctx,
          "my SID: USD payload is not IP",
          true,
          SAI_IN_DROP_REASON_SRV6_LOCAL_SID_DROP);
      return;
    }
    routeAndForward(ctx, std::move(inner), meta);
    return;
  } else {
    drop(
        ctx,
        "my SID: no segment left",
        true,
        SAI_IN_DROP_REASON_SRV6_LOCAL_SID_DROP);
    return;
  }

  if (entry.nextHop != SAI_NULL_OBJECT_ID) {
    forwardToNextHop(ctx, std::move(pkt), meta, entry.nextHop);
  } else if (entry.behavior == SAI_MY_SID_ENTRY_ENDPOINT_BEHAVIOR_UN) {
    routeAndForward(ctx, std::move(pkt), meta);
  } else {
    drop(
        ctx,
        "my SID: uA without next hop",
        true,
        SAI_IN_DROP_REASON_SRV6_LOCAL_SID_DROP);
  }
}

void FakeSaiPipeline::srv6DecapAndLookup(
    Context& ctx,
    std::unique_ptr<folly::IOBuf> pkt,
    PacketMetadata& meta,
    const FwdMySid& entry) {
  const auto& db = ctx.db;
  if ((toUint128(meta.dstIP.asV6()) & bitsAfter(entry.prefixLen())) ||
      (meta.hasSrh && meta.srhSegmentsLeft > 0)) {
    drop(
        ctx,
        "my SID: decap SID is not the last segment",
        true,
        SAI_IN_DROP_REASON_SRV6_LOCAL_SID_DROP);
    return;
  }
  const FwdSrv6Tunnel* tunnel = nullptr;
  if (auto tunnelIt = db.srv6Tunnels.find(entry.tunnel);
      tunnelIt != db.srv6Tunnels.end()) {
    tunnel = &tunnelIt->second;
  }
  FwdSrv6Tunnel defaults;
  if (!tunnel) {
    tunnel = &defaults;
  }

  uint8_t outerTtl = meta.ttl;
  uint8_t outerDscp = meta.dscp;
  uint8_t outerEcn = meta.ecn;
  auto outerMeta = meta;
  auto inner = stripOuterIPv6(*pkt, meta);
  if (!inner) {
    drop(
        ctx,
        "my SID: decap payload is not IP",
        true,
        SAI_IN_DROP_REASON_SRV6_LOCAL_SID_DROP);
    return;
  }
  // TH5 punts an inner packet for the switch before decapsulating it; FBOSS
  // strips the outer header in software (IPv6Handler).
  if (routesToCpu(ctx, entry.vrf, meta.dstIP)) {
    puntToCpu(ctx, *pkt, outerMeta);
    return;
  }
  uint8_t ttl = tunnel->decapTtlMode == SAI_TUNNEL_TTL_MODE_UNIFORM_MODEL
      ? outerTtl
      : meta.ttl;
  uint8_t dscp = tunnel->decapDscpMode == SAI_TUNNEL_DSCP_MODE_UNIFORM_MODEL
      ? outerDscp
      : meta.dscp;
  uint8_t ecn = meta.ecn;
  if (tunnel->decapEcnMode == SAI_TUNNEL_DECAP_ECN_MODE_COPY_FROM_OUTER) {
    ecn = outerEcn;
  } else if (outerEcn == 0x03 && ecn != 0) {
    ecn = 0x03;
  }
  writeTtlAndTos(*inner, meta, ttl, dscp, ecn);

  auto mapIt = db.dscpToTc.find(tunnel->decapDscpToTcMap);
  if (mapIt != db.dscpToTc.end()) {
    ctx.tc = mapIt->second[dscp & 0x3F];
  }
  ctx.vrOverride = entry.vrf;
  routeAndForward(ctx, std::move(inner), meta);
}

void FakeSaiPipeline::srv6BindingEncap(
    Context& ctx,
    std::unique_ptr<folly::IOBuf> pkt,
    PacketMetadata& meta,
    const FwdMySid& entry) {
  if (meta.ttl <= 1) {
    applyTrap(
        ctx,
        SAI_HOSTIF_TRAP_TYPE_TTL_ERROR,
        *pkt,
        "TTL expired",
        SAI_IN_DROP_REASON_TTL);
    return;
  }
  // The new outer header inherits hop limit and traffic class from the one
  // it replaces.
  uint8_t hopLimit = meta.ttl - 1;
  uint8_t tclass = (meta.dscp << 2) | meta.ecn;
  auto inner = stripOuterIPv6(*pkt, meta);
  if (!inner) {
    drop(
        ctx,
        "my SID: B6 payload is not IP",
        true,
        SAI_IN_DROP_REASON_SRV6_LOCAL_SID_DROP);
    return;
  }
  auto nextHop = pickMember(
      ctx.db,
      entry.nextHop,
      hashPacket(ctx.db.ecmpHashV4, ctx.db.ecmpHashV6, meta, ctx.ingressPort));
  if (!ctx.db.srv6NextHops.count(nextHop)) {
    drop(
        ctx,
        "my SID: B6 next hop is not an SRv6 SID list",
        true,
        SAI_IN_DROP_REASON_SRV6_LOCAL_SID_DROP);
    return;
  }
  srv6Encap(ctx, std::move(inner), meta, nextHop, hopLimit, tclass);
}

void FakeSaiPipeline::srv6EncapFlow(
    Context& ctx,
    std::unique_ptr<folly::IOBuf> pkt,
    PacketMetadata& meta,
    sai_object_id_t srv6NextHop) {
  if (ctx.skipTtlDecrement) {
    drop(ctx, "nested tunnel encap not modeled");
    return;
  }
  auto nhIt = ctx.db.nextHops.find(srv6NextHop);
  if (nhIt == ctx.db.nextHops.end() || !nhIt->second.disableTtlDecrement) {
    if (meta.ttl <= 1) {
      applyTrap(
          ctx,
          SAI_HOSTIF_TRAP_TYPE_TTL_ERROR,
          *pkt,
          "TTL expired",
          SAI_IN_DROP_REASON_TTL);
      return;
    }
    writeTtlAndTos(*pkt, meta, meta.ttl - 1, meta.dscp, meta.ecn);
  }
  srv6Encap(
      ctx,
      std::move(pkt),
      meta,
      srv6NextHop,
      meta.ttl,
      (meta.dscp << 2) | meta.ecn);
}

void FakeSaiPipeline::srv6Encap(
    Context& ctx,
    std::unique_ptr<folly::IOBuf> pkt,
    PacketMetadata& meta,
    sai_object_id_t srv6NextHop,
    uint8_t hopLimit,
    uint8_t trafficClass) {
  const auto& db = ctx.db;
  auto nhIt = db.srv6NextHops.find(srv6NextHop);
  if (nhIt == db.srv6NextHops.end()) {
    drop(ctx, "SRv6 next hop not found");
    return;
  }
  auto sidListIt = db.srv6SidLists.find(nhIt->second.sidList);
  if (sidListIt == db.srv6SidLists.end() ||
      sidListIt->second.segments.empty()) {
    drop(ctx, "SRv6 SID list empty");
    return;
  }
  const auto& sidList = sidListIt->second;
  bool reduced = sidList.type == SAI_SRV6_SIDLIST_TYPE_ENCAPS_RED;
  if (!reduced && sidList.type != SAI_SRV6_SIDLIST_TYPE_ENCAPS) {
    drop(ctx, "SRv6 SID list type not modeled");
    return;
  }
  auto tunnelIt = db.srv6Tunnels.find(nhIt->second.tunnel);
  if (tunnelIt == db.srv6Tunnels.end()) {
    drop(ctx, "SRv6 tunnel not found");
    return;
  }
  const auto& tunnel = tunnelIt->second;
  if (!(meta.isIPv4 || meta.isIPv6)) {
    drop(ctx, "SRv6 encap of non-IP packet");
    return;
  }

  // The inner flow drives both the flow label and underlay ECMP.
  auto hash = hashPacket(db.ecmpHashV4, db.ecmpHashV6, meta, ctx.ingressPort);
  uint32_t flowLabel = hash & 0xFFFFF;
  if (flowLabel == 0) {
    flowLabel = 1;
  }
  if (tunnel.encapTtlMode == SAI_TUNNEL_TTL_MODE_PIPE_MODEL) {
    hopLimit = kEncapPipeTtl;
  }
  if (tunnel.encapDscpMode == SAI_TUNNEL_DSCP_MODE_PIPE_MODEL) {
    // SAI_TUNNEL_ATTR_ENCAP_DSCP_VAL defaults to 0; ECN is still copied
    trafficClass &= 0x03;
  }
  auto header = buildSrv6Header(
      tunnel.encapSrcIp,
      sidList.segments,
      reduced,
      meta.isIPv4 ? kIpProtoIpInIp : kIpProtoIPv6,
      meta.l3Len(),
      hopLimit,
      trafficClass,
      flowLabel);
  pkt = spliceL3(
      *pkt,
      meta,
      meta.l3Offset,
      meta.l3Offset,
      folly::ByteRange(header.data(), header.size()),
      kEtherTypeIPv6);
  meta = parsePacket(*pkt);

  // Underlay NH set: Fwd_To_NH. The outer hop limit is already final.
  if (sidList.underlayNextHop != SAI_NULL_OBJECT_ID) {
    auto underlayIt = db.nextHops.find(sidList.underlayNextHop);
    if (underlayIt == db.nextHops.end() ||
        underlayIt->second.type != SAI_NEXT_HOP_TYPE_IP) {
      drop(ctx, "SRv6 underlay next hop not modeled");
      return;
    }
    routeToNeighbor(
        ctx,
        std::move(pkt),
        meta,
        underlayIt->second.rif,
        underlayIt->second.ip,
        true);
    return;
  }
  // Otherwise Fwd_To_VRF: route the outer header
  auto rifIt = db.rifs.find(tunnel.underlayRif);
  srv6RouteOuter(
      ctx,
      std::move(pkt),
      meta,
      rifIt == db.rifs.end() ? ctx.vr() : rifIt->second.vr,
      hash);
}

void FakeSaiPipeline::srv6RouteOuter(
    Context& ctx,
    std::unique_ptr<folly::IOBuf> pkt,
    PacketMetadata& meta,
    sai_object_id_t vr,
    uint32_t hash) {
  const auto& db = ctx.db;
  auto route = lookupRoute(db, vr, meta.dstIP);
  if (!route || route->action == SAI_PACKET_ACTION_DROP ||
      route->action == SAI_PACKET_ACTION_DENY) {
    drop(ctx, "SRv6 underlay: no route");
    return;
  }
  countCounter(route->counter, meta.pktLen);
  if (route->neighborRif != SAI_NULL_OBJECT_ID) {
    routeToNeighbor(
        ctx, std::move(pkt), meta, route->neighborRif, meta.dstIP, true);
    return;
  }
  if (sai_object_type_query(route->nextHop) ==
      SAI_OBJECT_TYPE_ROUTER_INTERFACE) {
    routeToNeighbor(
        ctx, std::move(pkt), meta, route->nextHop, meta.dstIP, true);
    return;
  }
  auto nhIt = db.nextHops.find(pickMember(db, route->nextHop, hash));
  if (nhIt == db.nextHops.end() || nhIt->second.type != SAI_NEXT_HOP_TYPE_IP) {
    drop(ctx, "SRv6 underlay: next hop not modeled");
    return;
  }
  routeToNeighbor(
      ctx, std::move(pkt), meta, nhIt->second.rif, nhIt->second.ip, true);
}

#else

bool FakeSaiPipeline::mySidFlow(
    Context& /* ctx */,
    std::unique_ptr<folly::IOBuf>& /* pkt */,
    PacketMetadata& /* meta */) {
  return false;
}

#endif

} // namespace facebook::fboss
