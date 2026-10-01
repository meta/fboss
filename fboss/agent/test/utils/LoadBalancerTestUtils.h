// (c) Meta Platforms, Inc. and affiliates. Confidential and proprietary.

#pragma once

#include "fboss/agent/SwitchIdScopeResolver.h"
#include "fboss/agent/Utils.h"
#include "fboss/agent/hw/switch_asics/HwAsic.h"
#include "fboss/agent/state/PortDescriptor.h"
#include "fboss/agent/state/RouteNextHop.h"
#include "fboss/agent/state/SwitchState.h"
#include "fboss/agent/test/TestEnsembleIf.h"

#include <folly/gen/Base.h>

DECLARE_string(load_balance_traffic_src);

namespace facebook::fboss {
class SwSwitch;
}
namespace facebook::fboss::utility {

struct SendPktFunc {
  using FuncType3 = std::function<void(
      std::unique_ptr<TxPacket>,
      std::optional<PortDescriptor>,
      std::optional<uint8_t>)>;

  explicit SendPktFunc(FuncType3 func) : func3_(std::move(func)) {}

  void operator()(
      std::unique_ptr<TxPacket> pkt,
      std::optional<PortDescriptor> port = std::nullopt,
      std::optional<uint8_t> queue = std::nullopt);

 private:
  const FuncType3 func3_;
};
SendPktFunc getSendPktFunc(TestEnsembleIf* ensemble);
SendPktFunc getSendPktFunc(
    SwSwitch* sw,
    const std::optional<SwitchID>& switchId = std::nullopt);

using AllocatePktFunc = std::function<std::unique_ptr<TxPacket>(uint32_t size)>;
AllocatePktFunc getAllocatePktFn(TestEnsembleIf* ensemble);
AllocatePktFunc getAllocatePktFn(SwSwitch* sw);

size_t pumpTraffic(
    bool isV6,
    const AllocatePktFunc& allocateFn,
    SendPktFunc sendFn,
    folly::MacAddress dstMac,
    const std::optional<VlanID>& vlan,
    std::optional<PortID> frontPanelPortToLoopTraffic = std::nullopt,
    int hopLimit = 255,
    int numPackets = 10000,
    std::optional<folly::MacAddress> srcMac = std::nullopt);

size_t pumpTrafficWithFlowLabel(
    const AllocatePktFunc& allocateFn,
    SendPktFunc sendFn,
    folly::MacAddress dstMac,
    const std::optional<VlanID>& vlan,
    std::optional<PortID> frontPanelPortToLoopTraffic = std::nullopt,
    int hopLimit = 255,
    int numPackets = 10000,
    std::optional<folly::MacAddress> srcMac = std::nullopt);

std::vector<uint8_t> makeRocePayload(
    uint8_t roceOpcode,
    uint8_t reserved,
    const std::optional<std::vector<uint8_t>>& nextHdr,
    int dstQueueIds);

size_t pumpRoCETraffic(
    bool isV6,
    const AllocatePktFunc& allocateFn,
    SendPktFunc sendFn,
    folly::MacAddress dstMac,
    const std::optional<VlanID>& vlan,
    const std::optional<PortID>& frontPanelPortToLoopTraffic,
    int roceDestPort = kUdfL4DstPort, /* RoCE fixed dst port */
    int hopLimit = 255,
    std::optional<folly::MacAddress> srcMacAddr = std::nullopt,
    int packetCount = 200000,
    uint8_t roceOpcode = kUdfRoceOpcodeAck,
    uint8_t reserved = kRoceReserved,
    const std::optional<std::vector<uint8_t>>& nextHdr =
        std::optional<std::vector<uint8_t>>(),
    bool sameDstQueue = false);

size_t pumpRoCETraffic(
    bool isV6,
    const AllocatePktFunc& allocateFn,
    SendPktFunc sendFn,
    folly::MacAddress dstMac,
    const std::optional<VlanID>& vlan,
    const std::optional<PortID>& frontPanelPortToLoopTraffic,
    const folly::IPAddress& srcIp,
    const folly::IPAddress& dstIp,
    int roceDestPort = kUdfL4DstPort, /* RoCE fixed dst port */
    int hopLimit = 255,
    std::optional<folly::MacAddress> srcMacAddr = std::nullopt,
    int packetCount = 200000,
    uint8_t roceOpcode = kUdfRoceOpcodeAck,
    uint8_t reserved = kRoceReserved,
    const std::optional<std::vector<uint8_t>>& nextHdr =
        std::optional<std::vector<uint8_t>>(),
    bool sameDstQueue = false);

// VXLAN-encapsulated RoCE with fixed header fields (IPv6 only),
// following pumpRoCETraffic: the convenience form uses fixed
// outer/inner addresses and VNI, the full form takes them all.
size_t pumpVxlanRoCETraffic(
    const AllocatePktFunc& allocateFn,
    SendPktFunc sendFn,
    folly::MacAddress dstMac,
    const std::optional<VlanID>& vlan,
    const std::optional<PortID>& frontPanelPortToLoopTraffic,
    int destPort = kUdfL4DstPort, /* inner RoCE dst port */
    int hopLimit = 255,
    std::optional<folly::MacAddress> srcMacAddr = std::nullopt,
    int packetCount = 200000,
    uint8_t roceOpcode = kUdfRoceOpcodeAck,
    uint8_t reserved = kRoceReserved,
    const std::optional<std::vector<uint8_t>>& nextHdr =
        std::optional<std::vector<uint8_t>>(),
    bool sameDstQueue = false,
    uint16_t innerSrcPort = kRandomUdfL4SrcPort);

size_t pumpVxlanRoCETraffic(
    const AllocatePktFunc& allocateFn,
    SendPktFunc sendFn,
    folly::MacAddress dstMac,
    const std::optional<VlanID>& vlan,
    const std::optional<PortID>& frontPanelPortToLoopTraffic,
    const folly::IPAddressV6& outerSrcIp,
    const folly::IPAddressV6& outerDstIp,
    const folly::IPAddressV6& innerSrcIp,
    const folly::IPAddressV6& innerDstIp,
    uint32_t vni,
    int destPort = kUdfL4DstPort, /* inner RoCE dst port */
    int hopLimit = 255,
    std::optional<folly::MacAddress> srcMacAddr = std::nullopt,
    int packetCount = 200000,
    uint8_t roceOpcode = kUdfRoceOpcodeAck,
    uint8_t reserved = kRoceReserved,
    const std::optional<std::vector<uint8_t>>& nextHdr =
        std::optional<std::vector<uint8_t>>(),
    bool sameDstQueue = false,
    uint16_t innerSrcPort = kRandomUdfL4SrcPort);

size_t pumpTrafficWithSourceFile(
    const AllocatePktFunc& allocateFn,
    SendPktFunc sendFn,
    folly::MacAddress dstMac,
    const std::optional<VlanID>& vlan,
    std::optional<PortID> frontPanelPortToLoopTraffic = std::nullopt,
    int hopLimit = 255,
    std::optional<folly::MacAddress> srcMacAddr = std::nullopt);

void pumpTraffic(
    const AllocatePktFunc& allocateFn,
    SendPktFunc sendFn,
    folly::MacAddress dstMac,
    const std::vector<folly::IPAddress>& srcIp,
    const std::vector<folly::IPAddress>& dstIp,
    uint16_t srcPort,
    uint16_t dstPort,
    uint8_t streams,
    const std::optional<VlanID>& vlan,
    std::optional<PortID> frontPanelPortToLoopTraffic = std::nullopt,
    int hopLimit = 255,
    std::optional<folly::MacAddress> srcMac = std::nullopt,
    int numPkts = 1000);

void pumpDeterministicRandomTraffic(
    bool isV6,
    const AllocatePktFunc& allocateFn,
    SendPktFunc sendFn,
    folly::MacAddress intfMac,
    VlanID vlan,
    std::optional<PortID> frontPanelPortToLoopTraffic = std::nullopt,
    int hopLimit = 255);

void pumpMplsTraffic(
    bool isV6,
    const AllocatePktFunc& allocateFn,
    SendPktFunc sendFn,
    uint32_t label,
    folly::MacAddress intfMac,
    const VlanID& vlanId,
    std::optional<PortID> frontPanelPortToLoopTraffic = std::nullopt);

template <typename PortIdT, typename PortStatsT>
std::set<uint64_t> getSortedPortBytes(
    const std::map<PortIdT, PortStatsT>& portIdToStats);

template <typename PortIdT, typename PortStatsT>
std::set<uint64_t> getSortedPortBytesIncrement(
    const std::map<PortIdT, PortStatsT>& beforePortIdToStats,
    const std::map<PortIdT, PortStatsT>& afterPortIdToStats);

template <typename PortIdT, typename PortStatsT>
std::pair<uint64_t, uint64_t> getHighestAndLowestBytes(
    const std::map<PortIdT, PortStatsT>& portIdToStats);

template <typename PortIdT, typename PortStatsT>
std::pair<uint64_t, uint64_t> getHighestAndLowestBytesIncrement(
    const std::map<PortIdT, PortStatsT>& beforePortIdToStats,
    const std::map<PortIdT, PortStatsT>& afterPortIdToStats);

bool isDeviationWithinThreshold(
    int64_t lowest,
    int64_t highest,
    int maxDeviationPct,
    bool noTrafficOk = false);

<<<<<<< HEAD
=======
/*
 * Bounds each ECMP member's egress traffic must fall within, expressed as a
 * percentage of the fair share (total traffic / number of members).
 *
 * TH5 requires the ports in loopback mode to be in the same core to load
 * balance packets correctly. facebook/fboss 1212ea9dfc lowered the spray ecmp
 * width from 8 to 6 for this reason. That keeps the members within one core
 * only where a platform's first 6 master logical ports share one - where they
 * land on separate cores the split is uneven, deterministic and reproducible,
 * so no fixed width works across platforms.
 *
 * So assert participation rather than an equal split: the floor catches a
 * starved or dead member (and a group that never sprayed at all), the ceiling
 * catches one member hogging traffic while the rest stay just above the floor.
 */
struct MemberShareBounds {
  int floorPct{25};
  int ceilPct{200};
};

/*
 * The same fair share check as isTrafficSprayedImpl, for callers that have
 * already reduced their stats to one counter per member - typically the
 * increment over a burst, in packets or in bytes.
 *
 * A member expected to carry nothing, such as an ingress a split horizon group
 * has pruned, must be left out by the caller: it would fail the floor, and it
 * would also pull the fair share down for the members that do forward.
 */
bool isWithinMemberShareBounds(
    const std::map<std::string, uint64_t>& memberCounters,
    const MemberShareBounds& bounds);

template <typename PortStatsT>
uint64_t getPortOutBytes(const PortStatsT& stats);

template <typename PortIdT, typename PortStatsT>
bool isTrafficSprayedImpl(
    const std::map<PortIdT, PortStatsT>& portIdToStats,
    const MemberShareBounds& bounds);

template <typename PortIdT, typename PortStatsT>
std::vector<PortIdT> ecmpPortIds(const std::vector<PortDescriptor>& ecmpPorts) {
  return folly::gen::from(ecmpPorts) |
      folly::gen::map([](const auto& portDesc) {
           if constexpr (std::is_same_v<PortStatsT, HwPortStats>) {
             return portDesc.phyPortID();
           } else if constexpr (std::is_same_v<PortStatsT, HwSysPortStats>) {
             return portDesc.sysPortID();
           }
           throw FbossError("Unsupported port stats type in ecmpPortIds");
         }) |
      folly::gen::as<std::vector<PortIdT>>();
}

template <typename PortIdT, typename PortStatsT>
bool isTrafficSprayed(
    const std::vector<PortDescriptor>& ecmpPorts,
    const std::function<std::map<PortIdT, PortStatsT>(
        const std::vector<PortIdT>&)>& getPortStatsFn,
    const MemberShareBounds& bounds) {
  auto portIdToStats =
      getPortStatsFn(ecmpPortIds<PortIdT, PortStatsT>(ecmpPorts));
  return isTrafficSprayedImpl(portIdToStats, bounds);
}

>>>>>>> a3648604f0 (NOS-17824: Assert ECMP balance as share of fair share, not min/max deviation (#2224))
template <typename PortIdT, typename PortStatsT>
bool isLoadBalancedImpl(
    const std::map<PortIdT, PortStatsT>& portIdToStats,
    const std::vector<NextHopWeight>& weights,
    int maxDeviationPct,
    bool noTrafficOk);

template <typename PortStatsT>
bool isLoadBalanced(
    const std::map<std::string, PortStatsT>& portStats,
    const std::vector<NextHopWeight>& weights,
    int maxDeviationPct,
    /* Flag to control whether having no traffic on a link is ok */
    bool noTrafficOk = false) {
  return isLoadBalancedImpl(portStats, weights, maxDeviationPct, noTrafficOk);
}

template <typename PortIdT, typename PortStatsT>
bool isLoadBalanced(
    const std::map<PortIdT, PortStatsT>& portStats,
    const std::vector<NextHopWeight>& weights,
    int maxDeviationPct,
    /* Flag to control whether having no traffic on a link is ok */
    bool noTrafficOk = false) {
  return isLoadBalancedImpl(portStats, weights, maxDeviationPct, noTrafficOk);
}

template <typename PortIdT, typename PortStatsT>
bool isLoadBalanced(
    const std::vector<PortDescriptor>& ecmpPorts,
    const std::vector<NextHopWeight>& weights,
    const std::function<std::map<PortIdT, PortStatsT>(
        const std::vector<PortIdT>&)>& getPortStatsFn,
    int maxDeviationPct,
    bool noTrafficOk = false) {
  auto portIDs =
      folly::gen::from(ecmpPorts) | folly::gen::map([](const auto& portDesc) {
        if constexpr (std::is_same_v<PortStatsT, HwPortStats>) {
          return portDesc.phyPortID();
        } else if constexpr (std::is_same_v<PortStatsT, HwSysPortStats>) {
          return portDesc.sysPortID();
        }
        throw FbossError("Unsupported port stats type in isLoadBalanced");
      }) |
      folly::gen::as<std::vector<PortIdT>>();
  auto portIdToStats = getPortStatsFn(portIDs);
  return isLoadBalancedImpl(
      portIdToStats, weights, maxDeviationPct, noTrafficOk);
}

template <typename PortIdT, typename PortStatsT>
bool isLoadBalanced(
    const std::map<PortIdT, PortStatsT>& portStats,
    int maxDeviationPct) {
  return isLoadBalanced(
      portStats, std::vector<NextHopWeight>(), maxDeviationPct);
}

template <typename PortStatsT>
bool isLoadBalanced(
    const std::map<std::string, PortStatsT>& portStats,
    int maxDeviationPct) {
  return isLoadBalanced(
      portStats, std::vector<NextHopWeight>(), maxDeviationPct);
}

inline const int kScalingFactorSai(10);
inline const int kScalingFactor(100);
inline const int kLoadWeight(70);
inline const int kQueueWeight(30);

struct FlowletAlternateSteering {
  std::optional<int64_t> hashBit;
};

cfg::FlowletSwitchingConfig getDefaultFlowletSwitchingConfig(
    bool isSai,
    cfg::SwitchingMode switchingMode = cfg::SwitchingMode::FLOWLET_QUALITY,
    cfg::SwitchingMode backupSwitchingMode =
        cfg::SwitchingMode::FIXED_ASSIGNMENT,
    bool supportsFuturePortLoad = true);
// With udfTable set, the entry matches only that UDF table (for
// VXLAN-encapsulated RoCE) instead of the plain RoCE header fields;
// install such an entry ahead of the plain flowlet ACL.
void addFlowletAcl(
    cfg::SwitchConfig& cfg,
    bool isSai,
    const std::string& aclName = kFlowletAclName,
    const std::string& aclCounterName = kFlowletAclCounterName,
    bool udfFlowlet = true,
    const std::optional<std::vector<cfg::AclUdfEntry>>& udfTable = std::nullopt,
    const std::optional<FlowletAlternateSteering>& alternateSteering =
        std::nullopt);

std::string flowletAlternateAclName(const std::string& aclName);
std::string flowletAlternateAclCounterName(const std::string& aclCounterName);
void addFlowletConfigs(
    cfg::SwitchConfig& cfg,
    const std::vector<PortID>& ports,
    bool isSai = false,
    cfg::SwitchingMode switchingMode = cfg::SwitchingMode::FLOWLET_QUALITY,
    cfg::SwitchingMode backupSwitchingMode =
        cfg::SwitchingMode::FIXED_ASSIGNMENT,
    bool supportsFuturePortLoad = true);

cfg::LoadBalancer getTrunkHalfHashConfig(
    const std::vector<const HwAsic*>& asics);
cfg::LoadBalancer getEcmpHalfHashConfig(
    const std::vector<const HwAsic*>& asics);
cfg::LoadBalancer getEcmpFullHashConfig(
    const std::vector<const HwAsic*>& asics);
cfg::LoadBalancer getEcmpFullWithFlowLabelHashConfig(
    const std::vector<const HwAsic*>& asics);
cfg::LoadBalancer getTrunkFullWithFlowLabelHashConfig(
    const std::vector<const HwAsic*>& asics);
cfg::LoadBalancer getEcmpFullUdfHashConfig(
    const std::vector<const HwAsic*>& asics);
std::vector<cfg::LoadBalancer> getEcmpFullTrunkHalfHashConfig(
    const std::vector<const HwAsic*>& asics);
std::vector<cfg::LoadBalancer> getEcmpHalfTrunkFullHashConfig(
    const std::vector<const HwAsic*>& asics);
std::vector<cfg::LoadBalancer> getEcmpFullTrunkFullHashConfig(
    const std::vector<const HwAsic*>& asics);
std::vector<cfg::LoadBalancer>
getEcmpFullWithFlowLabelTrunkFullWithFlowLabelHashConfig(
    const std::vector<const HwAsic*>& asics);

std::shared_ptr<SwitchState> setLoadBalancer(
    TestEnsembleIf* ensemble,
    const std::shared_ptr<SwitchState>& inputState,
    const cfg::LoadBalancer& loadBalancer,
    const SwitchIdScopeResolver& resolver);

std::shared_ptr<SwitchState> addLoadBalancers(
    TestEnsembleIf* ensemble,
    const std::shared_ptr<SwitchState>& inputState,
    const std::vector<cfg::LoadBalancer>& loadBalancers,
    const SwitchIdScopeResolver& resolver);

void pumpTrafficAndVerifyLoadBalanced(
    const std::function<void()>& pumpTraffic,
    const std::function<void()>& clearPortStats,
    const std::function<bool()>& isLoadBalanced,
    bool loadBalanceExpected = true,
    int maxRetries = 30);

void pumpTrafficAndVerifyLoadBalanced(
    const std::function<void()>& pumpTraffic,
    const std::function<void()>& clearPortStats,
    const std::function<std::optional<uint64_t>()>& getPortOutPackets,
    uint64_t numPacketsSent,
    const std::function<bool()>& isLoadBalanced,
    bool loadBalanceExpected = true);

/*
 * Used to determine whether full-hash or half-hash config should be used when
 * enabling load balancing via addLoadBalancerToConfig().
 *
 * (LBHash = Load Balancer Hash)
 */
enum class LBHash : uint8_t {
  FULL_HASH = 0,
  HALF_HASH = 1,
  FULL_HASH_UDF = 2,
};
void addLoadBalancerToConfig(
    cfg::SwitchConfig& config,
    const HwAsic* hwAsic,
    LBHash hashType);

} // namespace facebook::fboss::utility
