// Copyright (c) Meta Platforms, Inc. and affiliates.
//
// This source code is licensed under the BSD-style license found in the
// LICENSE file in the root directory of this source tree.
#include "fboss/agent/hw/sai/fake/FakeSai.h"
#include "fboss/agent/hw/sai/fake/FakeSaiPipeline.h"
#include "fboss/agent/hw/sai/fake/FakeSaiPipelineContext.h"

#include <folly/io/Cursor.h>

#include <algorithm>

// Port mirroring (SPAN, ERSPAN, sFlow encapsulation), ACL mirror actions and
// samplepacket sampling, limited to what FBOSS programs:
// - LOCAL sessions: the copy leaves the monitor port unchanged.
// - ENHANCED_REMOTE sessions with SAI_ERSPAN_ENCAPSULATION_TYPE_MIRROR_L3_GRE_
//   TUNNEL: Ethernet | IP | GRE (no ERSPAN header) | mirrored frame.
// - SFLOW sessions: Ethernet | IP | UDP | mirrored frame (no vendor shim, as
//   FakeAsic::getSflowShimHeaderSize() is 0).
// Samplers are deterministic: a 1:N sampler takes every Nth packet it sees.

namespace facebook::fboss {

using namespace fake_pkt;

namespace {

FwdPortMirror compileBinding(
    const FakeSai& fs,
    const std::vector<sai_object_id_t>& mirrors,
    sai_object_id_t samplePacket,
    const std::vector<sai_object_id_t>& sampleMirrors) {
  FwdPortMirror binding;
  binding.mirrorSessions = mirrors;
  if (samplePacket == SAI_NULL_OBJECT_ID) {
    return binding;
  }
  auto it = fs.samplePacketManager.map().find(samplePacket);
  if (it != fs.samplePacketManager.map().end()) {
    binding.sample = FwdSamplePacket{
        static_cast<sai_int32_t>(it->second.type), it->second.sampleRate};
    binding.sampleMirrorSessions = sampleMirrors;
  }
  return binding;
}

} // namespace

void compileMirrors(ForwardingDb& db, const FakeSai& fs) {
  for (const auto& [mirrorId, mirror] : fs.mirrorManager.map()) {
    if (mirror.type != SAI_MIRROR_SESSION_TYPE_LOCAL &&
        mirror.type != SAI_MIRROR_SESSION_TYPE_ENHANCED_REMOTE &&
        mirror.type != SAI_MIRROR_SESSION_TYPE_SFLOW) {
      continue;
    }
    FwdMirrorSession session;
    session.type = mirror.type;
    auto sysPortIt = db.systemPortToPort.find(mirror.monitorPort);
    session.monitorPort = sysPortIt == db.systemPortToPort.end()
        ? mirror.monitorPort
        : sysPortIt->second;
    // FakeMirror leaves the fields of the other session types uninitialized,
    // so only read the ones this type sets.
    if (mirror.type != SAI_MIRROR_SESSION_TYPE_LOCAL) {
      if (mirror.srcIp.isV6() != mirror.dstIp.isV6()) {
        continue;
      }
      session.truncateSize = mirror.truncateSize;
      session.sampleRate = mirror.sampleRate;
      session.srcMac = mirror.srcMac;
      session.dstMac = mirror.dstMac;
      session.srcIp = mirror.srcIp;
      session.dstIp = mirror.dstIp;
      session.tos = mirror.tos;
      session.ttl = mirror.ttl;
      if (mirror.type == SAI_MIRROR_SESSION_TYPE_ENHANCED_REMOTE) {
        session.greProtocolType = mirror.greProtocolType;
      } else {
        session.udpSrcPort = mirror.udpSrcPort;
        session.udpDstPort = mirror.udpDstPort;
      }
    }
    db.mirrorSessions.emplace(mirrorId, std::move(session));
  }
  for (const auto& [portId, port] : fs.portManager.map()) {
    auto& fwd = db.ports[portId];
    fwd.ingressMirror = compileBinding(
        fs,
        port.ingressMirrorList,
        port.ingressSamplePacket,
        port.ingressSampleMirrorList);
    fwd.egressMirror = compileBinding(
        fs,
        port.egressMirrorList,
        port.egressSamplePacket,
        port.egressSampleMirrorList);
  }
}

} // namespace facebook::fboss
