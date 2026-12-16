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

namespace facebook::fboss {

using namespace fake_pkt;

namespace {

constexpr size_t kUdpHeaderLen = 8;
constexpr size_t kVxlanHeaderLen = 8;
// RFC 7348: the I flag marks a valid VNI
constexpr uint8_t kVxlanFlagI = 0x08;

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
    fwd.decapTtlMode =
        tunnel.ttlMode.value_or(SAI_TUNNEL_TTL_MODE_UNIFORM_MODEL);
    fwd.decapDscpMode =
        tunnel.dscpMode.value_or(SAI_TUNNEL_DSCP_MODE_UNIFORM_MODEL);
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
  if (tunnel.decapDscpMode == SAI_TUNNEL_DSCP_MODE_UNIFORM_MODEL) {
    writeTos(
        inner,
        meta.isIPv4,
        static_cast<uint8_t>((outerTos & 0xFC) | (meta.ecn & 0x03)));
  }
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

} // namespace facebook::fboss
