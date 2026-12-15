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

const FakeQosMap* FOLLY_NULLABLE
findQosMap(const FakeSai& fs, sai_object_id_t mapId, int32_t type) {
  auto it = fs.qosMapManager.map().find(mapId);
  if (it == fs.qosMapManager.map().end() || it->second.type != type) {
    return nullptr;
  }
  return &it->second;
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

} // namespace facebook::fboss
