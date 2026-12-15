// Copyright (c) Meta Platforms, Inc. and affiliates.
//
// This source code is licensed under the BSD-style license found in the
// LICENSE file in the root directory of this source tree.
#include "fboss/agent/hw/sai/fake/FakeSai.h"
#include "fboss/agent/hw/sai/fake/FakeSaiPipeline.h"
#include "fboss/agent/hw/sai/fake/FakeSaiPipelineContext.h"

#include <algorithm>
#include <cstring>
#include <vector>

// MPLS as FBOSS programs it: in-segment entries always FORWARD with
// NUM_OF_POP 1, next hops leave the outseg TTL/EXP modes at their UNIFORM
// defaults, and EXP<->TC maps are switch wide.

namespace facebook::fboss {

using namespace fake_pkt;

namespace {

uint32_t loadBE32(const uint8_t* p) {
  return (uint32_t{p[0]} << 24) | (uint32_t{p[1]} << 16) |
      (uint32_t{p[2]} << 8) | uint32_t{p[3]};
}

void storeBE32(uint8_t* p, uint32_t value) {
  p[0] = value >> 24;
  p[1] = value >> 16;
  p[2] = value >> 8;
  p[3] = value;
}

void storeEtherType(folly::IOBuf& pkt, const PacketMetadata& meta) {
  auto* p = pkt.writableData() + meta.l3Offset - 2;
  p[0] = meta.etherType >> 8;
  p[1] = meta.etherType & 0xFF;
}

void setIpTtl(folly::IOBuf& pkt, size_t ipOffset, bool isV4, uint8_t ttl) {
  auto ttlOffset = isV4 ? kIPv4TtlOffset : kIPv6HopLimitOffset;
  pkt.writableData()[ipOffset + ttlOffset] = ttl;
  if (isV4) {
    recalcIPv4Checksum(pkt, ipOffset);
  }
}

// Replaces removeLen bytes at offset with insert, in a new unshared buffer.
std::unique_ptr<folly::IOBuf> spliceBytes(
    std::unique_ptr<folly::IOBuf> pkt,
    size_t offset,
    size_t removeLen,
    folly::ByteRange insert) {
  pkt->coalesce();
  const uint8_t* data = pkt->data();
  size_t tailLen = pkt->length() - offset - removeLen;
  size_t newLen = offset + insert.size() + tailLen;
  auto out = folly::IOBuf::create(newLen);
  uint8_t* dst = out->writableData();
  std::memcpy(dst, data, offset);
  if (!insert.empty()) {
    std::memcpy(dst + offset, insert.data(), insert.size());
  }
  std::memcpy(dst + offset + insert.size(), data + offset + removeLen, tailLen);
  out->append(newLen);
  return out;
}

// Pops numPop labels, then pushes push (bottom label first). Pushed labels
// take ttl and exp; under uniform TTL mode a label or IP header exposed by
// the pop takes ttl. Callers ensure an IP payload when the stack empties.
std::unique_ptr<folly::IOBuf> rewriteLabels(
    std::unique_ptr<folly::IOBuf> pkt,
    PacketMetadata& meta,
    size_t numPop,
    const std::vector<sai_uint32_t>& push,
    uint8_t ttl,
    uint8_t exp) {
  size_t depth = meta.isMpls ? meta.mplsDepth : 0;
  numPop = std::min(numPop, depth);
  size_t remaining = depth - numPop;

  std::vector<uint8_t> labels(push.size() * kMplsLabelLen);
  for (size_t i = 0; i < push.size(); ++i) {
    bool bottomOfStack = i + 1 == push.size() && remaining == 0;
    uint32_t entry = ((push[push.size() - 1 - i] & 0xFFFFF) << 12) |
        ((exp & 0x07) << 9) | (bottomOfStack ? 0x100 : 0) | ttl;
    storeBE32(labels.data() + i * kMplsLabelLen, entry);
  }
  size_t removeLen = numPop * kMplsLabelLen;
  pkt = spliceBytes(
      std::move(pkt),
      meta.l3Offset,
      removeLen,
      folly::ByteRange(labels.data(), labels.size()));

  ssize_t delta =
      static_cast<ssize_t>(labels.size()) - static_cast<ssize_t>(removeLen);
  meta.pktLen += delta;
  if (meta.l4Offset != 0) {
    meta.l4Offset += delta;
  }

  size_t newDepth = remaining + push.size();
  if (newDepth == 0) {
    meta.isMpls = false;
    meta.isIPv4 = meta.mplsInnerIpVersion == 4;
    meta.isIPv6 = meta.mplsInnerIpVersion == 6;
    meta.mplsInnerIpVersion = 0;
    meta.mplsDepth = 0;
    meta.mplsLabel = 0;
    meta.mplsExp = 0;
    meta.mplsTtl = 0;
    meta.etherType = meta.isIPv4 ? kEtherTypeIPv4 : kEtherTypeIPv6;
    storeEtherType(*pkt, meta);
    setIpTtl(*pkt, meta.l3Offset, meta.isIPv4, ttl);
    meta.ttl = ttl;
    return pkt;
  }
  if (!meta.isMpls) {
    meta.mplsInnerIpVersion = meta.isIPv4 ? 4 : (meta.isIPv6 ? 6 : 0);
    meta.isIPv4 = false;
    meta.isIPv6 = false;
    meta.isMpls = true;
    meta.etherType = kEtherTypeMpls;
    storeEtherType(*pkt, meta);
  }
  uint8_t* top = pkt->writableData() + meta.l3Offset;
  if (push.empty()) {
    top[3] = ttl;
  }
  auto entry = loadBE32(top);
  meta.mplsLabel = entry >> 12;
  meta.mplsExp = (entry >> 9) & 0x07;
  meta.mplsTtl = entry & 0xFF;
  meta.mplsDepth = static_cast<uint8_t>(newDepth);
  return pkt;
}

const FakeQosMap* FOLLY_NULLABLE
findQosMap(const FakeSai& fs, sai_object_id_t mapId, int32_t type) {
  auto it = fs.qosMapManager.map().find(mapId);
  if (it == fs.qosMapManager.map().end() || it->second.type != type) {
    return nullptr;
  }
  return &it->second;
}

uint8_t egressExp(const ForwardingDb& db, uint8_t tc, uint8_t uniformExp) {
  return db.tcToMplsExp ? (*db.tcToMplsExp)[tc & 0x0F] : uniformExp;
}

} // namespace

void compileMpls(ForwardingDb& db, const FakeSai& fs) {
  for (const auto& [key, entry] : fs.inSegEntryManager.map()) {
    db.inSegEntries[key.sai_inseg_entry.label] = FwdInSegEntry{
        static_cast<sai_int32_t>(entry.action), entry.nexthop, entry.popcount};
  }
  for (const auto& [nhId, nh] : fs.nextHopManager.map()) {
    if (nh.type != SAI_NEXT_HOP_TYPE_MPLS) {
      continue;
    }
    auto it = db.nextHops.find(nhId);
    if (it != db.nextHops.end()) {
      it->second.labelStack = nh.labelStack;
    }
  }
  for (const auto& [rifId, rif] : fs.routeInterfaceManager.map()) {
    if (rif.type == SAI_ROUTER_INTERFACE_TYPE_MPLS_ROUTER) {
      db.mplsRouterRifs[rifId] = rif.virtualRouterId;
    }
  }

  // FBOSS programs the EXP maps on the switch only
  if (fs.switchManager.map().empty()) {
    return;
  }
  const auto& sw = fs.switchManager.map().begin()->second;
  if (auto qosMap =
          findQosMap(fs, sw.expToTc(), SAI_QOS_MAP_TYPE_MPLS_EXP_TO_TC)) {
    auto& table = db.mplsExpToTc.emplace();
    table.fill(0);
    for (const auto& entry : qosMap->mapToValueList) {
      table[entry.key.mpls_exp & 0x07] = entry.value.tc;
    }
  }
  if (auto qosMap = findQosMap(
          fs, sw.tcToExp(), SAI_QOS_MAP_TYPE_TC_AND_COLOR_TO_MPLS_EXP)) {
    auto& table = db.tcToMplsExp.emplace();
    table.fill(0);
    for (const auto& entry : qosMap->mapToValueList) {
      if (entry.key.color == SAI_PACKET_COLOR_GREEN) {
        table[entry.key.tc & 0x0F] = entry.value.mpls_exp & 0x07;
      }
    }
  }
}

uint32_t FakeSaiPipeline::hashMpls(
    const FwdHash& v4,
    const FwdHash& v6,
    const PacketMetadata& meta,
    sai_object_id_t ingressPort) const {
  // The configured IP fields are taken from the payload under the stack
  auto payload = meta;
  payload.isMpls = false;
  payload.isIPv4 = meta.mplsInnerIpVersion == 4;
  payload.isIPv6 = meta.mplsInnerIpVersion == 6;
  return hashPacket(v4, v6, payload, ingressPort);
}

void FakeSaiPipeline::mplsFlow(
    Context& ctx,
    std::unique_ptr<folly::IOBuf> pkt,
    PacketMetadata& meta) {
  const auto& db = ctx.db;

  // In-segment table
  auto inSegIt = db.inSegEntries.find(meta.mplsLabel);
  if (inSegIt == db.inSegEntries.end()) {
    drop(ctx, "MPLS label miss", true, SAI_IN_DROP_REASON_MPLS_MISS);
    return;
  }
  const auto& inSeg = inSegIt->second;
  if (inSeg.action == SAI_PACKET_ACTION_DROP ||
      inSeg.action == SAI_PACKET_ACTION_DENY) {
    drop(ctx, "in-segment action drop");
    return;
  }
  if (inSeg.action != SAI_PACKET_ACTION_FORWARD) {
    drop(ctx, "in-segment packet action not modeled");
    return;
  }
  auto nextHop = inSeg.nextHop;
  if (nextHop == SAI_NULL_OBJECT_ID) {
    drop(ctx, "in-segment entry without next hop");
    return;
  }

  switch (sai_object_type_query(nextHop)) {
    case SAI_OBJECT_TYPE_ROUTER_INTERFACE: {
      // Pop and lookup: the exposed IP header is routed in the VR of the
      // MPLS router interface, which then applies the IP TTL check.
      auto rifIt = db.mplsRouterRifs.find(nextHop);
      if (rifIt == db.mplsRouterRifs.end()) {
        drop(ctx, "in-segment router interface is not MPLS_ROUTER");
        return;
      }
      if (meta.mplsDepth != inSeg.numPop) {
        drop(ctx, "pop and lookup on an inner label not modeled");
        return;
      }
      if (meta.mplsInnerIpVersion == 0) {
        drop(ctx, "MPLS payload is not IP");
        return;
      }
      pkt = rewriteLabels(
          std::move(pkt), meta, inSeg.numPop, {}, meta.mplsTtl, 0);
      ctx.vrOverride = rifIt->second;
      routerFlow(ctx, std::move(pkt), meta);
      return;
    }
    case SAI_OBJECT_TYPE_NEXT_HOP_GROUP: {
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

  auto nhIt = db.nextHops.find(nextHop);
  if (nhIt == db.nextHops.end()) {
    drop(ctx, "next hop not found");
    return;
  }
  const auto& nh = nhIt->second;
  uint8_t ttl = meta.mplsTtl;
  if (!nh.disableTtlDecrement) {
    if (ttl <= 1) {
      applyTrap(
          ctx,
          SAI_HOSTIF_TRAP_TYPE_MPLS_TTL_ERROR,
          *pkt,
          "MPLS TTL expired",
          SAI_IN_DROP_REASON_TTL);
      return;
    }
    --ttl;
  }
  // An IP next hop is PHP; an MPLS next hop swaps (pop 1 + push its stack)
  mplsEgress(
      ctx,
      std::move(pkt),
      meta,
      nh,
      inSeg.numPop,
      ttl,
      egressExp(db, ctx.tc, meta.mplsExp));
}

void FakeSaiPipeline::pushLabels(
    Context& ctx,
    std::unique_ptr<folly::IOBuf> pkt,
    PacketMetadata& meta,
    const FwdNextHop& nextHop) {
  if (nextHop.labelStack.empty()) {
    routeToNeighbor(
        ctx,
        std::move(pkt),
        meta,
        nextHop.rif,
        nextHop.ip,
        nextHop.disableTtlDecrement);
    return;
  }
  // Uniform TTL mode: the pushed labels copy the decremented IP TTL
  uint8_t ttl = meta.ttl;
  if (!nextHop.disableTtlDecrement) {
    if (ttl <= 1) {
      applyTrap(
          ctx,
          SAI_HOSTIF_TRAP_TYPE_TTL_ERROR,
          *pkt,
          "TTL expired",
          SAI_IN_DROP_REASON_TTL);
      return;
    }
    --ttl;
    pkt->unshare();
    pkt->coalesce();
    setIpTtl(*pkt, meta.l3Offset, meta.isIPv4, ttl);
    meta.ttl = ttl;
  }
  mplsEgress(
      ctx, std::move(pkt), meta, nextHop, 0, ttl, egressExp(ctx.db, ctx.tc, 0));
}

void FakeSaiPipeline::mplsEgress(
    Context& ctx,
    std::unique_ptr<folly::IOBuf> pkt,
    PacketMetadata& meta,
    const FwdNextHop& nextHop,
    size_t numPop,
    uint8_t ttl,
    uint8_t exp) {
  if (nextHop.type != SAI_NEXT_HOP_TYPE_IP &&
      nextHop.type != SAI_NEXT_HOP_TYPE_MPLS) {
    drop(ctx, "next hop type not modeled");
    return;
  }
  size_t depth = meta.isMpls ? meta.mplsDepth : 0;
  numPop = std::min(numPop, depth);
  size_t newDepth = depth - numPop + nextHop.labelStack.size();
  if (newDepth > kMaxMplsDepth) {
    drop(ctx, "MPLS label stack too deep");
    return;
  }
  if (newDepth == 0 && meta.isMpls && meta.mplsInnerIpVersion == 0) {
    drop(ctx, "MPLS payload is not IP");
    return;
  }
  pkt =
      rewriteLabels(std::move(pkt), meta, numPop, nextHop.labelStack, ttl, exp);
  // TTL was handled above, so the IP TTL stage of the egress path is skipped
  routeToNeighbor(ctx, std::move(pkt), meta, nextHop.rif, nextHop.ip, true);
}

} // namespace facebook::fboss
