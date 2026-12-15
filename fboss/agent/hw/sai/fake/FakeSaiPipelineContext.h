// Copyright (c) Meta Platforms, Inc. and affiliates.
//
// This source code is licensed under the BSD-style license found in the
// LICENSE file in the root directory of this source tree.
#pragma once

// Per-packet state shared by the FakeSaiPipeline*.cpp feature files. Not part
// of the pipeline's public interface.

#include "fboss/agent/hw/sai/fake/FakeSaiPipeline.h"

#include <optional>
#include <vector>

namespace facebook::fboss {

struct FakeSaiPipeline::Context {
  const ForwardingDb& db;
  PipelineResult& result;
  int depth{0};
  // Null when the packet was injected by the CPU
  sai_object_id_t ingressPort{SAI_NULL_OBJECT_ID};
  sai_object_id_t ingressLag{SAI_NULL_OBJECT_ID};
  sai_object_id_t l2If{SAI_NULL_OBJECT_ID};
  sai_object_id_t ingressBridgePort{SAI_NULL_OBJECT_ID};
  sai_object_id_t ingressRif{SAI_NULL_OBJECT_ID};
  uint16_t vid{0};
  uint8_t tc{0};
  bool punted{false};
  // Sessions an ingress ACL mirrors the packet to as it leaves each port
  std::vector<sai_object_id_t> aclEgressMirrors{};
  // Set while a mirror copy is sent, so copies are never mirrored or sampled
  bool mirrorCopy{false};
  // VR of the MPLS router interface an in-segment entry popped into
  std::optional<sai_object_id_t> vrOverride;
  // SAI_ACL_ENTRY_ATTR_ACTION_REDIRECT: next hop or group replacing the route
  sai_object_id_t redirect{SAI_NULL_OBJECT_ID};
  // Set once a tunnel encap has built the outer header, whose TTL the encap
  // already chose
  bool skipTtlDecrement{false};

  sai_object_id_t vr() const {
    if (vrOverride) {
      return *vrOverride;
    }
    auto it = db.rifs.find(ingressRif);
    return it == db.rifs.end() ? db.defaultVr : it->second.vr;
  }
};

struct FakeSaiPipeline::AclDecision {
  bool drop{false};
  bool trap{false};
  bool copy{false};
  std::optional<uint8_t> tc;
  std::optional<uint8_t> dscp;
  sai_object_id_t userTrap{SAI_NULL_OBJECT_ID};
  sai_object_id_t redirect{SAI_NULL_OBJECT_ID};
  std::vector<sai_object_id_t> ingressMirrors;
  std::vector<sai_object_id_t> egressMirrors;
};

} // namespace facebook::fboss
