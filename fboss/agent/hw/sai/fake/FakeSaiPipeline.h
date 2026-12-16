// Copyright (c) Meta Platforms, Inc. and affiliates.
//
// This source code is licensed under the BSD-style license found in the
// LICENSE file in the root directory of this source tree.
#pragma once

#include <folly/CppAttributes.h>
#include <folly/MacAddress.h>
#include <folly/container/F14Map.h>
#include <folly/io/IOBuf.h>

#include "fboss/agent/hw/sai/fake/FakeSaiForwardingDb.h"
#include "fboss/agent/hw/sai/fake/FakeSaiParser.h"

#include <array>
#include <deque>
#include <memory>
#include <optional>
#include <string>
#include <vector>

extern "C" {
#include <sai.h>
}

namespace facebook::fboss {

struct FakeSai;

struct EgressPacket {
  sai_object_id_t port{SAI_NULL_OBJECT_ID};
  std::unique_ptr<folly::IOBuf> packet;
};

struct PuntPacket {
  sai_object_id_t trapId{SAI_NULL_OBJECT_ID};
  sai_object_id_t ingressPort{SAI_NULL_OBJECT_ID};
  sai_object_id_t ingressLag{SAI_NULL_OBJECT_ID};
  std::unique_ptr<folly::IOBuf> packet;
  uint8_t queue{0}; // CPU queue
};

// A MAC move reports AGED on the old bridge port, then LEARNED on the new one.
struct FdbLearnEvent {
  sai_object_id_t vlan{SAI_NULL_OBJECT_ID};
  folly::MacAddress mac;
  sai_object_id_t bridgePort{SAI_NULL_OBJECT_ID};
  sai_fdb_event_t event{SAI_FDB_EVENT_LEARNED};
};

// Everything one packet produced. A packet can fan out (flood, CPU copy,
// internal loopback), so each outcome is a list.
struct PipelineResult {
  std::vector<EgressPacket> egress;
  std::vector<PuntPacket> punts;
  std::vector<FdbLearnEvent> learned;
  std::vector<std::string> drops;
};

// Software dataplane for FakeSai following the OCP SAI behavioral model
// (pipeline_v11): ingress port/LAG, .1Q bridge, .1Q uni-router (with the VOQ
// split neighbor tables), ACLs, egress LAG/port. Callers must serialize calls
// with SAI object changes, as FBOSS's SaiApi lock does.
class FakeSaiPipeline {
 public:
  explicit FakeSaiPipeline(FakeSai* fs);

  // Packet received on a front panel port.
  PipelineResult processPacket(
      sai_object_id_t ingressPort,
      std::unique_ptr<folly::IOBuf> packet);

  // SAI_HOSTIF_TX_TYPE_PIPELINE_LOOKUP: forwarded as if received from the CPU.
  PipelineResult injectFromCpu(std::unique_ptr<folly::IOBuf> packet);

  // SAI_HOSTIF_TX_TYPE_PIPELINE_BYPASS: sent straight out of a port or LAG.
  PipelineResult sendBypass(
      sai_object_id_t portOrLag,
      std::unique_ptr<folly::IOBuf> packet);

  const ForwardingDb& forwardingDb();

  // A routed packet loops at most once per TTL value, but an L2 loop runs
  // forever on hardware, so both the passes per packet and the looped copies
  // per call are bounded.
  static constexpr int kMaxLoopbackDepth = 300;
  static constexpr size_t kMaxLoopbackPackets = 4096;
  // Packets carry no FCS, but port octet counters include it
  static constexpr uint64_t kFcsBytes = 4;

 private:
  struct Context;
  struct AclDecision;

  void ingress(Context& ctx, std::unique_ptr<folly::IOBuf> pkt);
  void bridgeFlow(
      Context& ctx,
      std::unique_ptr<folly::IOBuf> pkt,
      PacketMetadata& meta);
  void routerFlow(
      Context& ctx,
      std::unique_ptr<folly::IOBuf> pkt,
      PacketMetadata& meta);
  void routeAndForward(
      Context& ctx,
      std::unique_ptr<folly::IOBuf> pkt,
      PacketMetadata& meta);
  // True if the route for dst in vr traps to or points at the CPU port
  bool routesToCpu(
      const Context& ctx,
      sai_object_id_t vr,
      const folly::IPAddress& dst) const;
  void forwardToNextHop(
      Context& ctx,
      std::unique_ptr<folly::IOBuf> pkt,
      PacketMetadata& meta,
      sai_object_id_t nextHop);
  void routeToNeighbor(
      Context& ctx,
      std::unique_ptr<folly::IOBuf> pkt,
      PacketMetadata& meta,
      sai_object_id_t rif,
      const folly::IPAddress& neighborIp,
      bool disableTtlDecrement);
  // queue overrides the CPU queue of the trap's trap group.
  void punt(
      Context& ctx,
      sai_object_id_t trapId,
      const folly::IOBuf& pkt,
      std::optional<uint8_t> queue = std::nullopt);
  // Resolves the CPU queue of a punt and counts the packet on it.
  uint8_t countCpuQueue(
      Context& ctx,
      sai_object_id_t trapId,
      const folly::IOBuf& pkt,
      std::optional<uint8_t> queue);
  void
  puntToCpu(Context& ctx, const folly::IOBuf& pkt, const PacketMetadata& meta);
  // Returns false if the trap consumed the packet.
  bool applyTrap(
      Context& ctx,
      sai_int32_t trapType,
      const folly::IOBuf& pkt,
      const char* dropReason = nullptr,
      std::optional<sai_in_drop_reason_t> inDropReason = std::nullopt);
  // inDropReason classifies the drop for the debug counters that list it
  void drop(
      Context& ctx,
      std::string reason,
      bool ingress = true,
      std::optional<sai_in_drop_reason_t> inDropReason = std::nullopt);
  void countInDrop(const Context& ctx, sai_in_drop_reason_t reason);

  AclDecision evaluateAcls(
      Context& ctx,
      const std::vector<sai_object_id_t>& tables,
      const PacketMetadata& meta,
      sai_object_id_t outPort);
  // Returns false if the ACL dropped or trapped the packet.
  bool applyIngressAcls(Context& ctx, folly::IOBuf& pkt, PacketMetadata& meta);

  void learn(
      Context& ctx,
      const FwdVlan& vlan,
      uint16_t vid,
      const PacketMetadata& meta);
  const FwdFdbEntry* fdbLookup(
      const ForwardingDb& db,
      uint16_t vid,
      const folly::MacAddress& mac) const;
  void flood(
      Context& ctx,
      const folly::IOBuf& pkt,
      const PacketMetadata& meta,
      uint16_t vid);
  void bridgePortEgress(
      Context& ctx,
      std::unique_ptr<folly::IOBuf> pkt,
      PacketMetadata meta,
      sai_object_id_t bridgePort,
      uint16_t vid);
  void l2InterfaceEgress(
      Context& ctx,
      std::unique_ptr<folly::IOBuf> pkt,
      PacketMetadata meta,
      sai_object_id_t l2If);
  void portEgress(
      Context& ctx,
      std::unique_ptr<folly::IOBuf> pkt,
      const PacketMetadata& meta,
      sai_object_id_t port,
      bool applyEgressAcl);

  struct LoopedPacket {
    sai_object_id_t port;
    std::unique_ptr<folly::IOBuf> packet;
    int depth;
  };
  // Runs packets sent out of loopback ports back through ingress iteratively,
  // so long loops do not grow the stack
  void drainLoopback(PipelineResult& result);
  void countIngress(sai_object_id_t port, const PacketMetadata& meta);
  // Counts a packet on the egress queue with this index of the port
  void countQueue(
      const ForwardingDb& db,
      sai_object_id_t port,
      uint8_t queue,
      uint64_t bytes);
  // Counts a packet on a SAI counter object (COUNTER_ID); no-op for null
  void countCounter(sai_object_id_t counter, uint64_t bytes);
  uint32_t hashPacket(
      const FwdHash& v4,
      const FwdHash& v6,
      const PacketMetadata& meta,
      sai_object_id_t ingressPort) const;
  uint8_t trafficClass(
      const ForwardingDb& db,
      sai_object_id_t ingressPort,
      const PacketMetadata& meta) const;

  // Mirroring and sFlow (FakeSaiPipelineMirror.cpp)
  void ingressMirrorAndSample(
      Context& ctx,
      const folly::IOBuf& pkt,
      const FwdPort& port);
  void egressMirrorAndSample(
      Context& ctx,
      const folly::IOBuf& pkt,
      sai_object_id_t portId,
      const FwdPort& port,
      const std::vector<sai_object_id_t>& egressAclMirrors);
  void mirrorAndSample(
      Context& ctx,
      const folly::IOBuf& pkt,
      sai_object_id_t portId,
      const FwdPortMirror& binding,
      folly::F14FastMap<sai_object_id_t, uint64_t>& sampleCounts);
  // A sampled copy skips the session's own sample rate: the samplepacket
  // already selected it.
  void emitMirrorCopy(
      Context& ctx,
      sai_object_id_t sessionId,
      const folly::IOBuf& pkt,
      bool sampled);
  void puntSample(Context& ctx, const folly::IOBuf& pkt);

  // MPLS (FakeSaiPipelineMpls.cpp)
  void mplsFlow(
      Context& ctx,
      std::unique_ptr<folly::IOBuf> pkt,
      PacketMetadata& meta);
  void pushLabels(
      Context& ctx,
      std::unique_ptr<folly::IOBuf> pkt,
      PacketMetadata& meta,
      const FwdNextHop& nextHop);
  void mplsEgress(
      Context& ctx,
      std::unique_ptr<folly::IOBuf> pkt,
      PacketMetadata& meta,
      const FwdNextHop& nextHop,
      size_t numPop,
      uint8_t ttl,
      uint8_t exp);
  // IP-in-IP tunnels (FakeSaiPipelineTunnel.cpp)
  const FwdTunnelTerm* FOLLY_NULLABLE
  matchTunnelTerm(const Context& ctx, const PacketMetadata& meta) const;
  // Strips the outer header and moves the packet to the overlay router
  // interface. Returns null if the packet was dropped.
  std::unique_ptr<folly::IOBuf> decapIpInIp(
      Context& ctx,
      std::unique_ptr<folly::IOBuf> pkt,
      PacketMetadata& meta,
      const FwdTunnelTerm& term);
  void encapIpInIp(
      Context& ctx,
      std::unique_ptr<folly::IOBuf> pkt,
      PacketMetadata& meta,
      const FwdNextHop& nextHop);

  // VXLAN (FakeSaiPipelineVxlan.cpp)
  // The tunnel whose local VTEP terminates this UDP packet, if any
  const FwdVxlanTunnel* FOLLY_NULLABLE
  matchVxlanTerm(const Context& ctx, const PacketMetadata& meta) const;
  // Strips the outer headers and selects the VR mapped from the VNI. Returns
  // null if the packet was dropped.
  std::unique_ptr<folly::IOBuf> decapVxlan(
      Context& ctx,
      std::unique_ptr<folly::IOBuf> pkt,
      PacketMetadata& meta,
      const FwdVxlanTunnel& tunnel);
  // Wraps the routed inner packet in Ethernet | IP | UDP | VXLAN and routes
  // the outer packet in the underlay VR
  void encapVxlan(
      Context& ctx,
      std::unique_ptr<folly::IOBuf> pkt,
      PacketMetadata& meta,
      const FwdNextHop& nextHop);

  uint32_t hashMpls(
      const FwdHash& v4,
      const FwdHash& v6,
      const PacketMetadata& meta,
      sai_object_id_t ingressPort) const;

  // SRv6 (FakeSaiPipelineSrv6.cpp)
  // My SID table in ctx.vr(). Returns false, leaving pkt untouched, if no
  // entry matches.
  bool mySidFlow(
      Context& ctx,
      std::unique_ptr<folly::IOBuf>& pkt,
      PacketMetadata& meta);
  // H.Encaps.Red for a routed packet whose next hop is an SRv6 SID list.
  void srv6EncapFlow(
      Context& ctx,
      std::unique_ptr<folly::IOBuf> pkt,
      PacketMetadata& meta,
      sai_object_id_t srv6NextHop);
  // Pushes the outer IPv6 header (+ SRH) and forwards to the underlay.
  void srv6Encap(
      Context& ctx,
      std::unique_ptr<folly::IOBuf> pkt,
      PacketMetadata& meta,
      sai_object_id_t srv6NextHop,
      uint8_t hopLimit,
      uint8_t trafficClass);
  // Routes an encapsulated packet without decrementing the outer hop limit.
  void srv6RouteOuter(
      Context& ctx,
      std::unique_ptr<folly::IOBuf> pkt,
      PacketMetadata& meta,
      sai_object_id_t vr,
      uint32_t hash);
  // uN / uA
  void srv6EndpointShift(
      Context& ctx,
      std::unique_ptr<folly::IOBuf> pkt,
      PacketMetadata& meta,
      const FwdMySid& entry);
  // uDT46
  void srv6DecapAndLookup(
      Context& ctx,
      std::unique_ptr<folly::IOBuf> pkt,
      PacketMetadata& meta,
      const FwdMySid& entry);
  // End.B6.Encaps.Red
  void srv6BindingEncap(
      Context& ctx,
      std::unique_ptr<folly::IOBuf> pkt,
      PacketMetadata& meta,
      const FwdMySid& entry);

  FakeSai* fs_;
  ForwardingDbManager fwdDbMgr_;

  // Entries learned in hardware learning mode, until FBOSS programs them.
  folly::F14FastMap<FwdFdbKey, sai_object_id_t, FwdFdbKeyHash> learnedFdb_;

  std::deque<LoopedPacket> loopbackQueue_;

  // Packets seen by the deterministic 1:N samplers: per port for
  // samplepackets, per session for a mirror session's own sample rate.
  folly::F14FastMap<sai_object_id_t, uint64_t> ingressSampleCounts_;
  folly::F14FastMap<sai_object_id_t, uint64_t> egressSampleCounts_;
  folly::F14FastMap<sai_object_id_t, uint64_t> sessionSampleCounts_;
};

} // namespace facebook::fboss
