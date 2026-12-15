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
      applyTrap(ctx, SAI_HOSTIF_TRAP_TYPE_TTL_ERROR, *pkt, "TTL expired");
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
  if (route->counter != SAI_NULL_OBJECT_ID) {
    auto& counter = counterStats_[route->counter];
    counter.packets++;
    counter.bytes += meta.pktLen;
  }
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

#endif

} // namespace facebook::fboss
