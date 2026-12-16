// Copyright (c) Meta Platforms, Inc. and affiliates.
//
// This source code is licensed under the BSD-style license found in the
// LICENSE file in the root directory of this source tree.

// VXLAN (RFC 7348) L3 tunnels, limited to what FBOSS programs: VR <-> VNI
// tunnel maps, a P2MP termination entry on the local VTEP, and tunnel encap
// next hops carrying the inner DMAC and VNI.

#include "fboss/agent/hw/sai/api/AddressUtil.h"
#include "fboss/agent/hw/sai/fake/FakeSai.h"
#include "fboss/agent/hw/sai/fake/FakeSaiForwardingDb.h"
#include "fboss/agent/hw/sai/fake/FakeSaiPipeline.h"
#include "fboss/agent/hw/sai/fake/FakeSaiPipelineContext.h"

#include <algorithm>
#include <cstring>

namespace facebook::fboss {

using namespace fake_pkt;

namespace {

constexpr size_t kUdpHeaderLen = 8;
constexpr size_t kVxlanHeaderLen = 8;
// RFC 7348: the I flag marks a valid VNI
constexpr uint8_t kVxlanFlagI = 0x08;
// SAI_TUNNEL_ATTR_ENCAP_TTL_VAL / ENCAP_DSCP_VAL defaults
constexpr uint8_t kEncapPipeTtl = 255;
constexpr uint8_t kEncapPipeDscp = 0;
// RFC 7348: the UDP source port carries flow entropy from the dynamic range
constexpr uint16_t kVxlanSrcPortBase = 49152;

void put16(uint8_t* p, uint16_t v) {
  p[0] = v >> 8;
  p[1] = v & 0xFF;
}

} // namespace

void compileVxlan(ForwardingDb& db, const FakeSai& fs) {
  if (!fs.switchManager.map().empty()) {
    const auto& sw = fs.switchManager.map().begin()->second;
    db.vxlanUdpPort = sw.getVxlanDefaultPort();
    if (sw.vxlanDefaultRouterMac() != folly::MacAddress()) {
      db.vxlanRouterMac = sw.vxlanDefaultRouterMac();
    }
  }
  folly::F14FastMap<sai_object_id_t, sai_object_id_t> mapToTunnel;
  for (const auto& [tunnelId, tunnel] : fs.tunnelManager.map()) {
    if (tunnel.type != SAI_TUNNEL_TYPE_VXLAN || !tunnel.encapSrcIp) {
      continue;
    }
    auto& fwd = db.vxlanTunnels[tunnelId];
    fwd.underlayRif = tunnel.underlay;
    fwd.encapSrcIp = fromSaiIpAddress(*tunnel.encapSrcIp);
    fwd.encapTtlMode =
        tunnel.encapTtlMode.value_or(SAI_TUNNEL_TTL_MODE_UNIFORM_MODEL);
    fwd.encapDscpMode =
        tunnel.encapDscpMode.value_or(SAI_TUNNEL_DSCP_MODE_UNIFORM_MODEL);
    fwd.encapEcnMode =
        tunnel.encapEcnMode.value_or(SAI_TUNNEL_ENCAP_ECN_MODE_STANDARD);
    fwd.decapTtlMode =
        tunnel.ttlMode.value_or(SAI_TUNNEL_TTL_MODE_UNIFORM_MODEL);
    fwd.decapDscpMode =
        tunnel.dscpMode.value_or(SAI_TUNNEL_DSCP_MODE_UNIFORM_MODEL);
    fwd.decapEcnMode =
        tunnel.ecnMode.value_or(SAI_TUNNEL_DECAP_ECN_MODE_STANDARD);
    for (auto map : tunnel.encapMappers) {
      mapToTunnel[map] = tunnelId;
    }
    for (auto map : tunnel.decapMappers) {
      mapToTunnel[map] = tunnelId;
    }
  }
  for (const auto& [_, entry] : fs.tunnelMapEntryManager.map()) {
    auto it = mapToTunnel.find(entry.mapId);
    if (it == mapToTunnel.end()) {
      continue;
    }
    auto& tunnel = db.vxlanTunnels[it->second];
    if (entry.type == SAI_TUNNEL_MAP_TYPE_VIRTUAL_ROUTER_ID_TO_VNI) {
      tunnel.vrToVni[entry.vrKey] = entry.vniValue;
    } else if (entry.type == SAI_TUNNEL_MAP_TYPE_VNI_TO_VIRTUAL_ROUTER_ID) {
      tunnel.vniToVr[entry.vniKey] = entry.vrValue;
    }
  }
  for (const auto& [_, term] : fs.tunnelTermManager.map()) {
    auto it = db.vxlanTunnels.find(term.tunnelId);
    if (term.tunnelType == SAI_TUNNEL_TYPE_VXLAN &&
        term.type == SAI_TUNNEL_TERM_TABLE_ENTRY_TYPE_P2MP &&
        it != db.vxlanTunnels.end()) {
      it->second.termDstIp = fromSaiIpAddress(term.dstIp);
    }
  }
#if SAI_API_VERSION >= SAI_VERSION(1, 12, 0)
  for (const auto& [nhId, nh] : fs.nextHopManager.map()) {
    auto it = db.nextHops.find(nhId);
    if (nh.type != SAI_NEXT_HOP_TYPE_TUNNEL_ENCAP || it == db.nextHops.end() ||
        !db.vxlanTunnels.count(nh.tunnelId)) {
      continue;
    }
    it->second.tunnel = nh.tunnelId;
    it->second.tunnelMac = nh.overlayDstMac;
    it->second.tunnelVni = nh.tunnelVni;
  }
#endif
}

// --- VXLAN termination ---

const FwdVxlanTunnel* FOLLY_NULLABLE FakeSaiPipeline::matchVxlanTerm(
    const Context& ctx,
    const PacketMetadata& meta) const {
  if (ctx.db.vxlanTunnels.empty() || meta.isFragment ||
      meta.ipProto != kIpProtoUdp || meta.l4DstPort != ctx.db.vxlanUdpPort) {
    return nullptr;
  }
  // The P2MP entry is in the default VR, but hardware (TH5) terminates the
  // packet in whichever VR it enters.
  for (const auto& [_, tunnel] : ctx.db.vxlanTunnels) {
    if (tunnel.termDstIp == meta.dstIP) {
      return &tunnel;
    }
  }
  return nullptr;
}

std::unique_ptr<folly::IOBuf> FakeSaiPipeline::decapVxlan(
    Context& ctx,
    std::unique_ptr<folly::IOBuf> pkt,
    PacketMetadata& meta,
    const FwdVxlanTunnel& tunnel) {
  if (meta.pktLen - meta.l4Offset <
      kUdpHeaderLen + kVxlanHeaderLen + kEthHeaderLen) {
    drop(ctx, "malformed VXLAN packet");
    return nullptr;
  }
  pkt->coalesce();
  const uint8_t* data = pkt->data();
  const uint8_t* udp = data + meta.l4Offset;
  size_t innerOffset = meta.l4Offset + kUdpHeaderLen + kVxlanHeaderLen;
  size_t udpLen =
      std::min<size_t>((udp[4] << 8) | udp[5], meta.pktLen - meta.l4Offset);
  if (udpLen < kUdpHeaderLen + kVxlanHeaderLen + kEthHeaderLen) {
    drop(ctx, "malformed VXLAN packet");
    return nullptr;
  }
  const uint8_t* vxlan = udp + kUdpHeaderLen;
  if (!(vxlan[0] & kVxlanFlagI)) {
    drop(ctx, "VXLAN I flag not set");
    return nullptr;
  }
  sai_uint32_t vni = (vxlan[4] << 16) | (vxlan[5] << 8) | vxlan[6];
  auto vrIt = tunnel.vniToVr.find(vni);
  if (vrIt == tunnel.vniToVr.end()) {
    drop(ctx, "VXLAN VNI not mapped");
    return nullptr;
  }
  uint8_t outerTos = readTos(data + meta.l3Offset, meta.isIPv4);
  uint8_t outerTtl = meta.ttl;

  auto out = folly::IOBuf::copyBuffer(
      data + innerOffset, udpLen - kUdpHeaderLen - kVxlanHeaderLen);
  meta = parsePacket(*out);
  if (!(meta.isIPv4 || meta.isIPv6)) {
    drop(ctx, "VXLAN inner packet is not IP");
    return nullptr;
  }
  if (!ctx.db.isRouterMac(meta.dstMac, SAI_NULL_OBJECT_ID, 0) &&
      meta.dstMac != ctx.db.vxlanRouterMac) {
    drop(ctx, "VXLAN inner DMAC is not a router MAC");
    return nullptr;
  }
  uint8_t* inner = out->writableData() + meta.l3Offset;
  uint8_t dscp = tunnel.decapDscpMode == SAI_TUNNEL_DSCP_MODE_UNIFORM_MODEL
      ? outerTos >> 2
      : meta.dscp;
  uint8_t ecn = meta.ecn;
  if (tunnel.decapEcnMode == SAI_TUNNEL_DECAP_ECN_MODE_STANDARD) {
    auto merged = decapEcn(outerTos & 0x03, ecn);
    if (!merged) {
      drop(ctx, "VXLAN decap: CE outer over not-ECT inner");
      return nullptr;
    }
    ecn = *merged;
  } else if (tunnel.decapEcnMode == SAI_TUNNEL_DECAP_ECN_MODE_COPY_FROM_OUTER) {
    ecn = outerTos & 0x03;
  }
  writeTos(inner, meta.isIPv4, static_cast<uint8_t>((dscp << 2) | ecn));
  if (tunnel.decapTtlMode == SAI_TUNNEL_TTL_MODE_UNIFORM_MODEL) {
    writeTtl(inner, meta.isIPv4, outerTtl);
  }
  if (meta.isIPv4) {
    recalcIPv4Checksum(*out, meta.l3Offset);
  }
  meta = parsePacket(*out);
  ctx.vrOverride = vrIt->second;
  return out;
}

// --- VXLAN encap next hop ---

void FakeSaiPipeline::encapVxlan(
    Context& ctx,
    std::unique_ptr<folly::IOBuf> pkt,
    PacketMetadata& meta,
    const FwdNextHop& nextHop) {
  if (ctx.skipTtlDecrement) {
    drop(ctx, "nested tunnel encap not modeled");
    return;
  }
  const auto& db = ctx.db;
  const auto& tunnel = db.vxlanTunnels.at(nextHop.tunnel);
  if (tunnel.encapSrcIp.isV4() != nextHop.ip.isV4()) {
    drop(ctx, "VXLAN encap address family mismatch");
    return;
  }
  sai_uint32_t vni = nextHop.tunnelVni;
  if (vni == 0) {
    auto it = tunnel.vrToVni.find(ctx.vr());
    if (it == tunnel.vrToVni.end()) {
      drop(ctx, "VXLAN encap VR has no VNI");
      return;
    }
    vni = it->second;
  }
  if (!(meta.isIPv4 || meta.isIPv6)) {
    drop(ctx, "VXLAN encap of non-IP packet");
    return;
  }
  // The inner packet is routed (TTL checked and decremented) before encap
  if (!nextHop.disableTtlDecrement && meta.ttl <= 1) {
    applyTrap(
        ctx,
        SAI_HOSTIF_TRAP_TYPE_TTL_ERROR,
        *pkt,
        "TTL expired",
        SAI_IN_DROP_REASON_TTL);
    return;
  }
  uint8_t innerTtl = nextHop.disableTtlDecrement
      ? meta.ttl
      : static_cast<uint8_t>(meta.ttl - 1);
  auto innerDstMac =
      nextHop.tunnelMac.value_or(db.vxlanRouterMac.value_or(db.switchSrcMac));
  uint32_t entropy =
      hashPacket(db.ecmpHashV4, db.ecmpHashV6, meta, ctx.ingressPort);

  pkt->coalesce();
  const uint8_t* data = pkt->data();
  size_t l2Len = meta.l3Offset;
  size_t innerIpLen = meta.l3Len();
  bool outerV4 = tunnel.encapSrcIp.isV4();
  size_t outerIpLen = outerV4 ? kIPv4MinHeaderLen : kIPv6HeaderLen;
  size_t udpLen = kUdpHeaderLen + kVxlanHeaderLen + kEthHeaderLen + innerIpLen;
  auto out = folly::IOBuf::create(l2Len + outerIpLen + udpLen);
  out->append(l2Len + outerIpLen + udpLen);
  uint8_t* o = out->writableData();
  std::memset(o, 0, out->length());

  // Outer L2: the egress rewrites the MACs
  std::memcpy(o, data, l2Len - 2);
  put16(o + l2Len - 2, outerV4 ? kEtherTypeIPv4 : kEtherTypeIPv6);
  uint8_t* outer = o + l2Len;
  if (outerV4) {
    outer[0] = 0x45;
    put16(outer + 2, static_cast<uint16_t>(outerIpLen + udpLen));
    outer[9] = kIpProtoUdp;
    std::memcpy(outer + 12, tunnel.encapSrcIp.bytes(), 4);
    std::memcpy(outer + 16, nextHop.ip.bytes(), 4);
  } else {
    outer[0] = 0x60;
    put16(outer + kIPv6PayloadLenOffset, static_cast<uint16_t>(udpLen));
    outer[kIPv6NextHeaderOffset] = kIpProtoUdp;
    std::memcpy(outer + kIPv6SrcOffset, tunnel.encapSrcIp.bytes(), 16);
    std::memcpy(outer + kIPv6DstOffset, nextHop.ip.bytes(), 16);
  }
  uint8_t dscp = tunnel.encapDscpMode == SAI_TUNNEL_DSCP_MODE_PIPE_MODEL
      ? kEncapPipeDscp
      : meta.dscp;
  // Standard (RFC 6040 normal mode) copies the inner ECN to the outer header
  uint8_t ecn =
      tunnel.encapEcnMode == SAI_TUNNEL_ENCAP_ECN_MODE_STANDARD ? meta.ecn : 0;
  writeTos(outer, outerV4, static_cast<uint8_t>((dscp << 2) | ecn));
  writeTtl(
      outer,
      outerV4,
      tunnel.encapTtlMode == SAI_TUNNEL_TTL_MODE_PIPE_MODEL ? kEncapPipeTtl
                                                            : innerTtl);

  // UDP checksum 0: allowed for VXLAN over IPv6 (RFC 6935)
  uint8_t* udp = outer + outerIpLen;
  put16(udp, static_cast<uint16_t>(kVxlanSrcPortBase | (entropy & 0x3FFF)));
  put16(udp + 2, db.vxlanUdpPort);
  put16(udp + 4, static_cast<uint16_t>(udpLen));
  uint8_t* vxlan = udp + kUdpHeaderLen;
  vxlan[0] = kVxlanFlagI;
  vxlan[4] = (vni >> 16) & 0xFF;
  vxlan[5] = (vni >> 8) & 0xFF;
  vxlan[6] = vni & 0xFF;

  uint8_t* innerEth = vxlan + kVxlanHeaderLen;
  std::memcpy(innerEth, innerDstMac.bytes(), 6);
  std::memcpy(innerEth + 6, db.switchSrcMac.bytes(), 6);
  put16(innerEth + 12, meta.isIPv4 ? kEtherTypeIPv4 : kEtherTypeIPv6);
  uint8_t* innerIp = innerEth + kEthHeaderLen;
  std::memcpy(innerIp, data + meta.l3Offset, innerIpLen);
  writeTtl(innerIp, meta.isIPv4, innerTtl);
  size_t innerIpOffset = innerIp - o;
  if (meta.isIPv4) {
    recalcIPv4Checksum(*out, innerIpOffset);
  }
  if (outerV4) {
    recalcIPv4Checksum(*out, l2Len);
  }

  meta = parsePacket(*out);
  auto rifIt = db.rifs.find(tunnel.underlayRif);
  ctx.ingressRif = tunnel.underlayRif;
  ctx.vrOverride = rifIt == db.rifs.end() ? db.defaultVr : rifIt->second.vr;
  ctx.skipTtlDecrement = true;
  routeAndForward(ctx, std::move(out), meta);
}

} // namespace facebook::fboss
