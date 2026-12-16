// Copyright (c) Meta Platforms, Inc. and affiliates.
//
// This source code is licensed under the BSD-style license found in the
// LICENSE file in the root directory of this source tree.
#pragma once

#include <folly/IPAddress.h>
#include <folly/MacAddress.h>
#include <folly/container/F14Map.h>

#include "fboss/agent/hw/sai/fake/FakeSaiAcl.h"
#include "fboss/lib/RadixTree.h"

#include <array>
#include <memory>
#include <optional>
#include <vector>

extern "C" {
#include <sai.h>
}

namespace facebook::fboss {

struct FakeSai;

// Tables of the OCP SAI behavioral model (pipeline_v11: .1Q bridge and .1Q
// uni-router flows), compiled from the FakeSai object stores. Only the tables
// that FBOSS programs are modeled.

// ENHANCED_REMOTE (ERSPAN) and SFLOW sessions carry the outer headers; a LOCAL
// (SPAN) session only has the monitor port.
struct FwdMirrorSession {
  sai_int32_t type{SAI_MIRROR_SESSION_TYPE_LOCAL};
  // Local front panel port; a system port monitor port is resolved to it
  sai_object_id_t monitorPort{SAI_NULL_OBJECT_ID};
  sai_uint16_t truncateSize{0}; // 0: no truncation
  sai_uint32_t sampleRate{0}; // 0 or 1: every packet
  folly::MacAddress srcMac;
  folly::MacAddress dstMac;
  folly::IPAddress srcIp;
  folly::IPAddress dstIp;
  uint8_t tos{0};
  uint8_t ttl{0};
  sai_uint16_t greProtocolType{0};
  sai_uint16_t udpSrcPort{0};
  sai_uint16_t udpDstPort{0};
};

struct FwdSamplePacket {
  sai_int32_t type{SAI_SAMPLEPACKET_TYPE_SLOW_PATH};
  sai_uint32_t sampleRate{0};
};

// Mirror and sample bindings of one port direction
struct FwdPortMirror {
  std::vector<sai_object_id_t> mirrorSessions;
  std::optional<FwdSamplePacket> sample;
  // Destinations of SAI_SAMPLEPACKET_TYPE_MIRROR_SESSION samples
  std::vector<sai_object_id_t> sampleMirrorSessions;
};

struct FwdDebugCounter {
  sai_uint32_t index{0};
  sai_debug_counter_type_t type{SAI_DEBUG_COUNTER_TYPE_PORT_IN_DROP_REASONS};
  std::vector<int32_t> reasons;
};

struct FwdPort {
  bool adminState{false};
  uint16_t pvid{0};
  // SAI_PORT_ATTR_LOOPBACK_MODE (PHY/MAC) or the older INTERNAL_LOOPBACK_MODE
  bool loopback{false};
  // SAI_PORT_ATTR_MTU: maximum frame size including FCS
  sai_uint32_t mtu{0};
  // Egress queue (unicast, or multicast on the CPU port) OIDs by index
  std::array<sai_object_id_t, 16> queues{};
  bool disableTtlDecrement{false};
  sai_uint32_t userMeta{0};
  // Ingress LAG table
  sai_object_id_t lag{SAI_NULL_OBJECT_ID};
  sai_object_id_t dscpToTcMap{SAI_NULL_OBJECT_ID};
  sai_object_id_t tcToQueueMap{SAI_NULL_OBJECT_ID};
  // VOQ switches program TC to queue on the system port
  sai_object_id_t systemPortTcToQueueMap{SAI_NULL_OBJECT_ID};
  std::vector<sai_object_id_t> ingressAclTables;
  FwdPortMirror ingressMirror;
  FwdPortMirror egressMirror;
};

struct FwdLag {
  // Egress LAG table: members with egress enabled
  std::vector<sai_object_id_t> egressMembers;
};

// l2_if is a port or a LAG
struct FwdBridgePort {
  sai_object_id_t l2If{SAI_NULL_OBJECT_ID};
  bool adminState{false};
  sai_int32_t learningMode{SAI_BRIDGE_PORT_FDB_LEARNING_MODE_HW};
};

struct FwdVlanMember {
  sai_object_id_t bridgePort{SAI_NULL_OBJECT_ID};
  bool tagged{false};
};

struct FwdVlan {
  sai_object_id_t oid{SAI_NULL_OBJECT_ID};
  std::vector<FwdVlanMember> members;
  sai_object_id_t rif{SAI_NULL_OBJECT_ID};
};

struct FwdRif {
  sai_int32_t type{SAI_ROUTER_INTERFACE_TYPE_PORT};
  sai_object_id_t vr{SAI_NULL_OBJECT_ID};
  folly::MacAddress srcMac;
  sai_uint32_t mtu{0};
  // PORT RIF: port, LAG or system port. VLAN RIF: the VLAN id.
  sai_object_id_t l2If{SAI_NULL_OBJECT_ID};
  uint16_t vid{0};
};

struct FwdMyMac {
  folly::MacAddress mac;
  folly::MacAddress mask;
  uint16_t vid{0}; // 0 matches any VLAN
};

struct FwdFdbKey {
  uint16_t vid;
  folly::MacAddress mac;
  bool operator==(const FwdFdbKey& other) const {
    return vid == other.vid && mac == other.mac;
  }
};

struct FwdFdbKeyHash {
  size_t operator()(const FwdFdbKey& k) const {
    return std::hash<uint64_t>()((k.mac.u64HBO() << 12) | k.vid);
  }
};

struct FwdFdbEntry {
  sai_object_id_t bridgePort{SAI_NULL_OBJECT_ID};
  sai_uint32_t metadata{0};
  bool isStatic{true};
};

struct FwdRoute {
  sai_int32_t action{SAI_PACKET_ACTION_FORWARD};
  sai_object_id_t nextHop{SAI_NULL_OBJECT_ID};
  sai_uint32_t metadata{0};
  sai_object_id_t counter{SAI_NULL_OBJECT_ID};
  // Set for the host route a neighbor entry installs (unless NO_HOST_ROUTE)
  sai_object_id_t neighborRif{SAI_NULL_OBJECT_ID};
};

struct FwdNextHop {
  sai_int32_t type{SAI_NEXT_HOP_TYPE_IP};
  sai_object_id_t rif{SAI_NULL_OBJECT_ID};
  folly::IPAddress ip;
  bool disableTtlDecrement{false};
  // MPLS next hop: bottom label first, back() is the outermost label
  std::vector<sai_uint32_t> labelStack{};
  // SAI_NEXT_HOP_TYPE_TUNNEL_ENCAP
  sai_object_id_t tunnel{SAI_NULL_OBJECT_ID};
  // VXLAN encap: inner DMAC and VNI; unset falls back to the switch VXLAN
  // router MAC and the tunnel's VR to VNI map
  std::optional<folly::MacAddress> tunnelMac;
  sai_uint32_t tunnelVni{0};
};

// In-segment table entry. NUM_OF_POP labels are popped, then nextHop's label
// stack (if any) is pushed: a swap is pop 1 + push 1.
struct FwdInSegEntry {
  sai_int32_t action{SAI_PACKET_ACTION_FORWARD};
  sai_object_id_t nextHop{SAI_NULL_OBJECT_ID};
  uint8_t numPop{0};
};

struct FwdNeighborKey {
  sai_object_id_t rif;
  folly::IPAddress ip;
  bool operator==(const FwdNeighborKey& other) const {
    return rif == other.rif && ip == other.ip;
  }
};

struct FwdNeighborKeyHash {
  size_t operator()(const FwdNeighborKey& k) const {
    return std::hash<sai_object_id_t>()(k.rif) ^ (k.ip.hash() << 1);
  }
};

// Neighbor-Forwarding table entry. A non-zero encapIndex points into the
// Neighbor-Encapsulation table (VOQ switches); otherwise dstMac is used.
struct FwdNeighbor {
  folly::MacAddress dstMac;
  sai_uint32_t encapIndex{0};
  bool isLocal{true};
  sai_uint32_t metadata{0};
};

struct FwdTrap {
  sai_object_id_t oid{SAI_NULL_OBJECT_ID};
  sai_int32_t action{SAI_PACKET_ACTION_TRAP};
};

struct FwdAclRange {
  sai_int32_t type{SAI_ACL_RANGE_TYPE_L4_SRC_PORT_RANGE};
  sai_u32_range_t limit{};
};

struct FwdAclTable {
  sai_int32_t stage{SAI_ACL_STAGE_INGRESS};
  // Sorted by descending priority
  std::vector<FakeAclEntry> entries;
};

struct FwdIpInIpTunnel {
  sai_object_id_t underlayRif{SAI_NULL_OBJECT_ID};
  sai_object_id_t overlayRif{SAI_NULL_OBJECT_ID};
  sai_int32_t decapTtlMode{SAI_TUNNEL_TTL_MODE_UNIFORM_MODEL};
  sai_int32_t decapDscpMode{SAI_TUNNEL_DSCP_MODE_UNIFORM_MODEL};
  sai_int32_t decapEcnMode{SAI_TUNNEL_DECAP_ECN_MODE_STANDARD};
  std::optional<folly::IPAddress> encapSrcIp;
  sai_int32_t encapTtlMode{SAI_TUNNEL_TTL_MODE_UNIFORM_MODEL};
  sai_int32_t encapDscpMode{SAI_TUNNEL_DSCP_MODE_UNIFORM_MODEL};
  sai_int32_t encapEcnMode{SAI_TUNNEL_ENCAP_ECN_MODE_STANDARD};
};

// Tunnel termination table entry. Masks are all ones where SAI makes the
// field exact match; a missing source matches any source.
struct FwdTunnelTerm {
  sai_object_id_t oid{SAI_NULL_OBJECT_ID};
  sai_int32_t type{SAI_TUNNEL_TERM_TABLE_ENTRY_TYPE_P2MP};
  sai_object_id_t vr{SAI_NULL_OBJECT_ID};
  folly::IPAddress dstIp;
  folly::IPAddress dstMask;
  std::optional<folly::IPAddress> srcIp;
  folly::IPAddress srcMask;
  sai_object_id_t tunnel{SAI_NULL_OBJECT_ID};
};

// VXLAN tunnel with its VNI maps and P2MP termination address
struct FwdVxlanTunnel {
  sai_object_id_t underlayRif{SAI_NULL_OBJECT_ID};
  folly::IPAddress encapSrcIp;
  sai_int32_t encapTtlMode{SAI_TUNNEL_TTL_MODE_UNIFORM_MODEL};
  sai_int32_t encapDscpMode{SAI_TUNNEL_DSCP_MODE_UNIFORM_MODEL};
  sai_int32_t encapEcnMode{SAI_TUNNEL_ENCAP_ECN_MODE_STANDARD};
  sai_int32_t decapTtlMode{SAI_TUNNEL_TTL_MODE_UNIFORM_MODEL};
  sai_int32_t decapDscpMode{SAI_TUNNEL_DSCP_MODE_UNIFORM_MODEL};
  sai_int32_t decapEcnMode{SAI_TUNNEL_DECAP_ECN_MODE_STANDARD};
  folly::F14FastMap<sai_object_id_t, sai_uint32_t> vrToVni;
  folly::F14FastMap<sai_uint32_t, sai_object_id_t> vniToVr;
  std::optional<folly::IPAddress> termDstIp;
};

// Bitmask over sai_native_hash_field_t values; empty means the default 5-tuple.
struct FwdHash {
  uint64_t fields{0};
  uint32_t seed{0};
};

using FwdRouteTable = facebook::network::RadixTree<folly::IPAddress, FwdRoute>;

// SRv6 (SAI >= 1.12). SID list type and endpoint behavior/flavor hold the
// sai_srv6_sidlist_type_t / sai_my_sid_entry_endpoint_behavior[_flavor]_t
// values.

// set_srv6_path table
struct FwdSrv6SidList {
  sai_int32_t type{0};
  // segments[0] is the first segment visited (the outer DA)
  std::vector<folly::IPAddressV6> segments;
  sai_object_id_t underlayNextHop{SAI_NULL_OBJECT_ID};
};

// Tunnel table: encap params, and decap modes for decap tunnels
struct FwdSrv6Tunnel {
  sai_object_id_t underlayRif{SAI_NULL_OBJECT_ID};
  folly::IPAddressV6 encapSrcIp;
  sai_int32_t encapTtlMode{SAI_TUNNEL_TTL_MODE_UNIFORM_MODEL};
  sai_int32_t encapDscpMode{SAI_TUNNEL_DSCP_MODE_UNIFORM_MODEL};
  sai_int32_t decapTtlMode{SAI_TUNNEL_TTL_MODE_UNIFORM_MODEL};
  sai_int32_t decapDscpMode{SAI_TUNNEL_DSCP_MODE_UNIFORM_MODEL};
  sai_int32_t decapEcnMode{SAI_TUNNEL_DECAP_ECN_MODE_STANDARD};
  sai_object_id_t decapDscpToTcMap{SAI_NULL_OBJECT_ID};
};

// Next hop table entries of type SRV6_SIDLIST
struct FwdSrv6NextHop {
  sai_object_id_t tunnel{SAI_NULL_OBJECT_ID};
  sai_object_id_t sidList{SAI_NULL_OBJECT_ID};
};

// My SID table entry, matched on the locator block + node + function bits.
struct FwdMySid {
  uint8_t blockLen{0};
  uint8_t nodeLen{0};
  uint8_t functionLen{0};
  uint8_t argsLen{0};
  sai_int32_t behavior{0};
  sai_int32_t flavor{0};
  sai_object_id_t nextHop{SAI_NULL_OBJECT_ID};
  sai_object_id_t vrf{SAI_NULL_OBJECT_ID};
  sai_int32_t packetAction{SAI_PACKET_ACTION_FORWARD};
  sai_object_id_t tunnel{SAI_NULL_OBJECT_ID};

  unsigned prefixLen() const {
    return blockLen + nodeLen + functionLen;
  }
};

using FwdMySidTable = facebook::network::RadixTree<folly::IPAddress, FwdMySid>;

struct ForwardingDb {
  sai_object_id_t switchId{SAI_NULL_OBJECT_ID};
  sai_object_id_t cpuPort{SAI_NULL_OBJECT_ID};
  sai_object_id_t defaultVr{SAI_NULL_OBJECT_ID};
  folly::MacAddress switchSrcMac;

  folly::F14FastMap<sai_object_id_t, FwdPort> ports;
  folly::F14FastMap<sai_object_id_t, FwdLag> lags;
  folly::F14FastMap<sai_object_id_t, sai_object_id_t> systemPortToPort;

  // Ingress l2 interface type table
  folly::F14FastMap<sai_object_id_t, sai_object_id_t> l2IfToBridgePort;
  folly::F14FastMap<sai_object_id_t, sai_object_id_t> l2IfToPortRif;

  folly::F14FastMap<sai_object_id_t, FwdBridgePort> bridgePorts;
  folly::F14FastMap<uint16_t, FwdVlan> vlans;
  folly::F14FastMap<sai_object_id_t, uint16_t> vlanOidToVid;
  folly::F14FastMap<FwdFdbKey, FwdFdbEntry, FwdFdbKeyHash> fdb;

  // L3 interface table: router MACs
  folly::F14FastMap<sai_object_id_t, FwdRif> rifs;
  std::vector<FwdMyMac> myMacs;

  folly::F14NodeMap<sai_object_id_t, FwdRouteTable> routeTables;
  folly::F14FastMap<sai_object_id_t, std::vector<sai_object_id_t>>
      nextHopGroups; // members repeated by weight
  folly::F14FastMap<sai_object_id_t, FwdNextHop> nextHops;
  folly::F14FastMap<FwdNeighborKey, FwdNeighbor, FwdNeighborKeyHash> neighbors;
  folly::F14FastMap<sai_uint32_t, folly::MacAddress> neighborEncap;

  folly::F14FastMap<sai_int32_t, FwdTrap> traps;
  // Drop reason counters, read as port / switch stat RANGE_BASE + index
  std::vector<FwdDebugCounter> debugCounters;
  // Hostif and user defined trap -> CPU queue of its trap group
  folly::F14FastMap<sai_object_id_t, uint8_t> trapQueues;
  folly::F14FastMap<sai_object_id_t, FwdAclTable> aclTables;
  folly::F14FastMap<sai_object_id_t, FwdAclRange> aclRanges;
  std::vector<sai_object_id_t> switchIngressAclTables;
  std::vector<sai_object_id_t> egressAclTables;

  folly::F14FastMap<sai_object_id_t, std::array<uint8_t, 64>> dscpToTc;
  folly::F14FastMap<sai_object_id_t, std::array<uint8_t, 16>> tcToQueue;
  // Switch wide maps, used by ports without their own (QOS_MAP_GLOBAL)
  sai_object_id_t switchDscpToTcMap{SAI_NULL_OBJECT_ID};
  sai_object_id_t switchTcToQueueMap{SAI_NULL_OBJECT_ID};

  folly::F14FastMap<sai_uint32_t, FwdInSegEntry> inSegEntries;
  // MPLS_ROUTER router interfaces (pop and lookup) and their VR
  folly::F14FastMap<sai_object_id_t, sai_object_id_t> mplsRouterRifs;
  std::optional<std::array<uint8_t, 8>> mplsExpToTc;
  std::optional<std::array<uint8_t, 16>> tcToMplsExp;

  folly::F14FastMap<sai_object_id_t, FwdMirrorSession> mirrorSessions;

  folly::F14FastMap<sai_object_id_t, FwdIpInIpTunnel> ipInIpTunnels;
  // Most specific first: P2P, MP2P, P2MP, MP2MP, then longer masks
  std::vector<FwdTunnelTerm> tunnelTerms;

  folly::F14FastMap<sai_object_id_t, FwdVxlanTunnel> vxlanTunnels;
  uint16_t vxlanUdpPort{4789};
  // Inner DMAC of encapsulated packets, also accepted as a router MAC on decap
  std::optional<folly::MacAddress> vxlanRouterMac;

  folly::F14FastMap<sai_object_id_t, FwdSrv6SidList> srv6SidLists;
  folly::F14FastMap<sai_object_id_t, FwdSrv6Tunnel> srv6Tunnels;
  folly::F14FastMap<sai_object_id_t, FwdSrv6NextHop> srv6NextHops;
  folly::F14NodeMap<sai_object_id_t, FwdMySidTable> mySidTables; // by VR

  FwdHash ecmpHashV4;
  FwdHash ecmpHashV6;
  FwdHash lagHashV4;
  FwdHash lagHashV6;

  bool isRouterMac(
      const folly::MacAddress& mac,
      sai_object_id_t rif,
      uint16_t vid) const;
};

class ForwardingDbManager {
 public:
  // Returns a snapshot consistent with fs, recompiling it first if any
  // forwarding object changed since the last build.
  const ForwardingDb& get(const FakeSai& fs);

  static std::unique_ptr<ForwardingDb> build(const FakeSai& fs);

 private:
  std::unique_ptr<ForwardingDb> db_;
  uint64_t builtGeneration_{0};
};

// Mirror sessions and per-port mirror/sample bindings, defined in
// FakeSaiPipelineMirror.cpp. Runs after ports and system ports are compiled.
void compileMirrors(ForwardingDb& db, const FakeSai& fs);

// In FakeSaiPipelineMpls.cpp; runs after the routing tables are compiled.
void compileMpls(ForwardingDb& db, const FakeSai& fs);

// IP-in-IP tunnels, terms and encap next hops, in FakeSaiPipelineTunnel.cpp;
// runs after the routing tables are compiled.
void compileIpInIpTunnels(ForwardingDb& db, const FakeSai& fs);

// VXLAN tunnels, VNI maps, terms and next hop overlay fields, in
// FakeSaiPipelineVxlan.cpp; runs after the routing tables are compiled.
void compileVxlan(ForwardingDb& db, const FakeSai& fs);

// SID lists, SRv6 tunnels and next hops, my SID entries. In
// FakeSaiForwardingDbSrv6.cpp; runs after the routing tables are compiled.
void compileSrv6(ForwardingDb& db, const FakeSai& fs);

} // namespace facebook::fboss
