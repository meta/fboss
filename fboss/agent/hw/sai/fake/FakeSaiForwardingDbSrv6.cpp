// Copyright (c) Meta Platforms, Inc. and affiliates.
//
// This source code is licensed under the BSD-style license found in the
// LICENSE file in the root directory of this source tree.
#include "fboss/agent/hw/sai/api/AddressUtil.h"
#include "fboss/agent/hw/sai/fake/FakeSai.h"
#include "fboss/agent/hw/sai/fake/FakeSaiForwardingDb.h"

namespace facebook::fboss {

void compileSrv6(ForwardingDb& db, const FakeSai& fs) {
#if SAI_API_VERSION >= SAI_VERSION(1, 12, 0)
  for (const auto& [sidListId, sidList] : fs.srv6SidListManager.map()) {
    auto& fwd = db.srv6SidLists[sidListId];
    fwd.type = sidList.type;
    fwd.underlayNextHop = sidList.nextHopId;
    for (const auto& segment : sidList.segmentList) {
      fwd.segments.push_back(
          folly::IPAddressV6::fromBinary(
              folly::ByteRange(segment.data(), segment.size())));
    }
  }
  for (const auto& [tunnelId, tunnel] : fs.tunnelManager.map()) {
    if (tunnel.type != SAI_TUNNEL_TYPE_SRV6) {
      continue;
    }
    auto& fwd = db.srv6Tunnels[tunnelId];
    fwd.underlayRif = tunnel.underlay;
    if (tunnel.encapSrcIp) {
      auto srcIp = fromSaiIpAddress(*tunnel.encapSrcIp);
      if (srcIp.isV6()) {
        fwd.encapSrcIp = srcIp.asV6();
      }
    }
    fwd.encapTtlMode =
        tunnel.encapTtlMode.value_or(SAI_TUNNEL_TTL_MODE_UNIFORM_MODEL);
    fwd.encapDscpMode =
        tunnel.encapDscpMode.value_or(SAI_TUNNEL_DSCP_MODE_UNIFORM_MODEL);
    fwd.decapTtlMode =
        tunnel.ttlMode.value_or(SAI_TUNNEL_TTL_MODE_UNIFORM_MODEL);
    fwd.decapDscpMode =
        tunnel.dscpMode.value_or(SAI_TUNNEL_DSCP_MODE_UNIFORM_MODEL);
    fwd.decapEcnMode =
        tunnel.ecnMode.value_or(SAI_TUNNEL_DECAP_ECN_MODE_STANDARD);
    fwd.decapDscpToTcMap =
        tunnel.decapQosDscpToTcMap.value_or(SAI_NULL_OBJECT_ID);
  }
  for (const auto& [nhId, nh] : fs.nextHopManager.map()) {
    if (nh.type == SAI_NEXT_HOP_TYPE_SRV6_SIDLIST) {
      db.srv6NextHops[nhId] = {nh.tunnelId, nh.srv6SidlistId};
    }
  }
  for (const auto& [key, attrs] : fs.mySidEntryManager.map()) {
    const auto& entry = key.sai_my_sid_entry;
    FwdMySid fwd;
    fwd.blockLen = entry.locator_block_len;
    fwd.nodeLen = entry.locator_node_len;
    fwd.functionLen = entry.function_len;
    fwd.argsLen = entry.args_len;
    fwd.behavior = attrs.endpointBehavior;
    fwd.flavor = attrs.endpointBehaviorFlavor;
    fwd.nextHop = attrs.nextHopId;
    fwd.vrf = attrs.vrf;
    fwd.packetAction = attrs.packetAction;
    fwd.tunnel = attrs.tunnelId;
    if (fwd.prefixLen() > 128) {
      continue;
    }
    auto sid = folly::IPAddressV6::fromBinary(
        folly::ByteRange(entry.sid, sizeof(entry.sid)));
    auto prefixLen = static_cast<uint8_t>(fwd.prefixLen());
    db.mySidTables[entry.vr_id].insert(
        folly::IPAddress(sid), prefixLen, std::move(fwd));
  }
#endif
}

} // namespace facebook::fboss
