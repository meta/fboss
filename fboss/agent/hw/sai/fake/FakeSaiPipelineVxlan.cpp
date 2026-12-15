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

namespace facebook::fboss {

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

} // namespace facebook::fboss
