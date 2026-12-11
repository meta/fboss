// Copyright (c) Meta Platforms, Inc. and affiliates.

// VXLAN encap/decap hardware tests (IPv6 only). The overlay
// is in a non-default VRF; the underlay is in the default VRF.
//
// Counter tests check egress port stats: on a standalone switch
// the forwarded frame leaves with the underlay neighbor MAC, so
// a snooper never sees it. Packet-level checks live in
// AgentVxlanSnoopTest, which mirrors egress to a snooper.

#include "fboss/agent/AgentFeatures.h"
#include "fboss/agent/SwSwitchRouteUpdateWrapper.h"
#include "fboss/agent/gen-cpp2/switch_config_types.h"
#include "fboss/agent/hw/test/ConfigFactory.h"
#include "fboss/agent/packet/PktFactory.h"
#include "fboss/agent/state/RouteNextHop.h"
#include "fboss/agent/state/VxlanTunnelMap.h"
#include "fboss/agent/test/AgentHwTest.h"
#include "fboss/agent/test/EcmpSetupHelper.h"
#include "fboss/agent/test/TestUtils.h"
#include "fboss/agent/test/utils/ConfigUtils.h"
#include "fboss/agent/test/utils/LoadBalancerTestUtils.h"
#include "fboss/agent/test/utils/MirrorTestUtils.h"
#include "fboss/agent/test/utils/OlympicTestUtils.h"
#include "fboss/agent/test/utils/PacketSnooper.h"
#include "fboss/agent/test/utils/UdfTestUtils.h"
#include "fboss/agent/test/utils/VxlanTestUtils.h"

namespace facebook::fboss {

class AgentVxlanTest : public AgentHwTest {
 protected:
  // Overlay VRFs, each mapped 1:1 to a VNI on the tunnel. The
  // underlay stays in the default VRF.
  static inline const RouterID kOverlayVrf{1001};
  static constexpr uint32_t kVni{10001};
  static inline const RouterID kOverlayVrf2{1002};
  static constexpr uint32_t kVni2{10002};
  static inline const std::string kTunnelId{"vxlantunnel0"};
  static inline const folly::MacAddress kRemoteMac{"02:00:00:00:00:64"};
  static inline const folly::MacAddress kHostMac{"02:01:02:03:04:05"};
  static inline const folly::MacAddress kTestVxlanRouterMac{
      "00:12:B5:CE:B0:0C"};
  static constexpr int64_t kVxlanOverhead = 70;
  static inline const folly::IPAddressV6 kLocalVtep{"10::1"};
  static inline const folly::IPAddressV6 kRemoteVtep{"10::2"};
  static inline const folly::IPAddressV6 kOverlayPrefix{"100::"};
  static inline const folly::IPAddressV6 kOverlayDst{"100::1"};

  cfg::SwitchConfig interfaceConfig(const AgentEnsemble& ensemble) const {
    return utility::onePortPerInterfaceConfig(
        ensemble.getSw(), ensemble.masterLogicalPortIds(), true);
  }

  cfg::VxLanTunnel tunnelConfig(
      const cfg::SwitchConfig& cfg,
      const folly::IPAddressV6& localVtep,
      const folly::IPAddressV6& remoteVtep) const {
    return utility::makeVxlanTunnelConfig(
        kTunnelId,
        InterfaceID(cfg.interfaces()[0].intfID().value()),
        localVtep,
        remoteVtep);
  }

  // Overlay VRFs and the indexes of the logical ports in them
  using VrfPorts = std::map<RouterID, std::vector<size_t>>;

  // Decapped traffic egresses on ports 1-4 in the first overlay
  // VRF and on port 5 in the second. Port 0 stays in the
  // default VRF as the VXLAN ingress.
  static inline const VrfPorts kDecapVrfPorts{
      {kOverlayVrf, {1, 2, 3, 4}},
      {kOverlayVrf2, {5}}};

  static uint32_t vni(RouterID vrf) {
    return vrf == kOverlayVrf2 ? kVni2 : kVni;
  }

  // Add the VRFs with their VNIs and move the interfaces of the ports into
  // them. Done in cold boot setup only: the VRFs, VNIs and bindings persist
  // across warm boot.
  void bindVrfPorts(const VrfPorts& vrfPorts) {
    std::vector<VrfEntry> vrfs;
    for (const auto& [vrf, portIdxs] : vrfPorts) {
      if (!getProgrammedState()->getVrfs()->getNodeIf(vrf)) {
        auto& entry = vrfs.emplace_back();
        entry.vrfId() = vrf;
        entry.vni() = vni(vrf);
      }
    }
    getSw()->addVrfs(vrfs);
    std::map<InterfaceID, RouterID> interfaceVrfs;
    for (const auto& [vrf, portIdxs] : vrfPorts) {
      for (const auto& port : logicalPorts(portIdxs)) {
        interfaceVrfs.emplace(
            getProgrammedState()->getInterfaceIDForPort(PortDescriptor(port)),
            vrf);
      }
    }
    getSw()->updateInterfaceVrfs(interfaceVrfs);
  }

  std::vector<PortID> logicalPorts(const std::vector<size_t>& idxs) const {
    std::vector<PortID> ports;
    ports.reserve(idxs.size());
    for (auto idx : idxs) {
      ports.push_back(logicalPort(idx));
    }
    return ports;
  }

  std::vector<PortID> firstNLogicalPorts(size_t n) const {
    std::vector<size_t> idxs;
    idxs.reserve(n);
    for (size_t i = 0; i < n; ++i) {
      idxs.push_back(i);
    }
    return logicalPorts(idxs);
  }

  cfg::SwitchConfig vxlanConfig(
      const AgentEnsemble& ensemble,
      const folly::IPAddressV6& localVtep,
      const folly::IPAddressV6& remoteVtep) const {
    auto cfg = interfaceConfig(ensemble);
    cfg.vxlanTunnels() = {tunnelConfig(cfg, localVtep, remoteVtep)};
    cfg.switchSettings()->vxlanRouterMac() = kTestVxlanRouterMac.toString();
    // Decap DSCP UNIFORM copies through the PHB DSCP->TC map;
    // without a QoS map in config the SDK leaves the inner DSCP
    // unchanged.
    utility::addOlympicQosMaps(cfg, ensemble.getL3Asics());
    return cfg;
  }

  PortID logicalPort(size_t idx) const {
    return PortID(this->masterLogicalPortIds()[idx]);
  }

  folly::MacAddress intfMac() {
    return getMacForFirstInterfaceWithPortsForTesting(
        this->getProgrammedState());
  }

  utility::EcmpSetupAnyNPorts<folly::IPAddressV6> makeEcmpHelper() {
    return utility::EcmpSetupAnyNPorts<folly::IPAddressV6>(
        this->getProgrammedState());
  }

  auto resolvedNhops(int count, bool useLinkLocal = false) {
    auto helper = makeEcmpHelper();
    // The underlay routes below use the subnet address itself, so
    // that neighbor must be resolved, not just the link-local.
    this->resolveNeighbors(helper, count, useLinkLocal);
    return helper;
  }

  void setCmdLineFlagOverrides() const override {
    AgentHwTest::setCmdLineFlagOverrides();
    FLAGS_enable_hierarchical_ecmp = true;
  }

  // Explicit level 0 for underlay routes when hierarchical ECMP is
  // enabled, mirroring the explicit level 1 on overlay routes. The
  // explicit-0/unset distinction only reaches the SAI layer once
  // route-level preservation lands (D133331397); until then this
  // is indistinguishable from unset.
  std::optional<int32_t> underlayLevel() const {
    return FLAGS_enable_hierarchical_ecmp ? std::optional<int32_t>(0)
                                          : std::nullopt;
  }

  // Overlay routes pass level 1 against the level 0 underlay, so
  // the VXLAN next hop resolves in the next level and keeps its
  // VTEP address and tunnel fields instead of flattening onto
  // the underlay. Underlay routes pass the level from
  // underlayLevel(): explicit 0 when hierarchical ECMP is enabled,
  // unset otherwise. The level is passed through as given, so an
  // explicit 0 stays explicit.
  void addBgpRoute(
      RouterID vrf,
      const folly::IPAddress& prefix,
      uint8_t prefixLength,
      const RouteNextHopSet& nextHops,
      std::optional<int32_t> level = std::nullopt) {
    auto routeUpdater = this->getSw()->getRouteUpdater();
    routeUpdater.addRoute(
        vrf,
        prefix,
        prefixLength,
        ClientID::BGPD,
        RouteNextHopEntry(nextHops, AdminDistance::EBGP),
        std::nullopt,
        level);
    routeUpdater.program();
  }

  void removeBgpRoute(
      RouterID vrf,
      const folly::IPAddress& prefix,
      uint8_t prefixLength) {
    auto routeUpdater = this->getSw()->getRouteUpdater();
    routeUpdater.delRoute(vrf, prefix, prefixLength, ClientID::BGPD);
    routeUpdater.program();
  }

  // One route with a plain next hop on each listed port.
  void addEcmpRoute(
      const folly::IPAddress& prefix,
      uint8_t prefixLength,
      const std::vector<int>& memberIdx) {
    auto nhops = resolvedNhops(4);
    RouteNextHopSet nextHops;
    for (int idx : memberIdx) {
      auto nhop = nhops.nhop(idx);
      nextHops.insert(plainNextHop(folly::IPAddress(nhop.ip), nhop.intf));
    }
    addBgpRoute(RouterID(0), prefix, prefixLength, nextHops, underlayLevel());
  }

  ResolvedNextHop plainNextHop(const folly::IPAddress& addr, InterfaceID intf)
      const {
    return ResolvedNextHop(addr, intf, ECMP_WEIGHT);
  }

  ResolvedNextHop vxlanNextHop(
      const folly::IPAddressV6& vtep,
      InterfaceID intf,
      std::optional<folly::MacAddress> overlayDstMac = std::nullopt,
      std::optional<int32_t> tunnelVni = std::nullopt) const {
    return ResolvedNextHop(
        folly::IPAddress(vtep),
        intf,
        ECMP_WEIGHT,
        std::nullopt,
        std::nullopt,
        std::nullopt,
        std::nullopt,
        {},
        TunnelType::VXLAN,
        kTunnelId,
        std::nullopt,
        NextHopRole::PRIMARY,
        // The remote VTEP resolves in the default (underlay)
        // VRF, not in the overlay VRF of the route.
        RouterID(0),
        false /* resolvedInNextLevel */,
        overlayDstMac,
        tunnelVni);
  }

  // One overlay next hop to the VTEP, resolved by one underlay
  // next hop. The underlay route comes first: the SDK resolves
  // the remote VTEP through it at next hop creation.
  void addVxlanRoute(
      int nhopIdx,
      const folly::IPAddressV6& vtep,
      const folly::IPAddressV6& overlayPrefix,
      std::optional<folly::MacAddress> overlayDstMac = std::nullopt,
      std::optional<int32_t> tunnelVni = std::nullopt) {
    auto nhops = resolvedNhops(nhopIdx + 1);
    auto nhop = nhops.nhop(nhopIdx);
    addBgpRoute(
        RouterID(0),
        folly::IPAddress(vtep),
        128,
        {plainNextHop(folly::IPAddress(nhop.ip), nhop.intf)},
        underlayLevel());
    addBgpRoute(
        kOverlayVrf,
        folly::IPAddress(overlayPrefix),
        64,
        {vxlanNextHop(vtep, nhop.intf, overlayDstMac, tunnelVni)},
        1);
  }

  // The decap tunnel term destination must be a switch-owned
  // IP or the ASIC does not terminate on it.
  static inline const folly::IPAddressV6 kDecapLocalVtep{"1::"};
  static inline const folly::IPAddressV6 kDecapRemoteVtep{"11::2"};
  static inline const folly::IPAddressV6 kDecapInnerSrcIp{"100::2"};
  static inline const folly::IPAddressV6 kDecapInnerDstIp{"100::1"};
  static inline const folly::IPAddressV6 kDecapOverlayPrefix{"101::"};

  cfg::SwitchConfig decapConfig(const AgentEnsemble& ensemble) const {
    return vxlanConfig(ensemble, kDecapLocalVtep, kDecapRemoteVtep);
  }

  // Route the decapped inner destination out the second port in
  // the first overlay VRF and out the sixth port in the second,
  // so each VNI's decapped traffic has its own egress.
  void addDecapRoute() {
    auto nhops = resolvedNhops(6, true /*useLinkLocal*/);
    auto nhop1 = nhops.nhop(1);
    CHECK(nhop1.linkLocalNhopIp.has_value());
    addBgpRoute(
        kOverlayVrf,
        folly::IPAddress(kDecapInnerDstIp),
        128,
        {plainNextHop(folly::IPAddress(*nhop1.linkLocalNhopIp), nhop1.intf)});
    auto nhop5 = nhops.nhop(5);
    CHECK(nhop5.linkLocalNhopIp.has_value());
    addBgpRoute(
        kOverlayVrf2,
        folly::IPAddress(kDecapInnerDstIp),
        128,
        {plainNextHop(folly::IPAddress(*nhop5.linkLocalNhopIp), nhop5.intf)});
  }

  // The tunnel DMAC is written as the inner DMAC of an
  // encapped packet, and a terminated packet is routed only
  // when its inner DMAC is the my-station MAC (the switch
  // base MAC), so all tests program this as the tunnel DMAC.
  folly::MacAddress stationMac() {
    auto switchId = this->getAgentEnsemble()
                        ->scopeResolver()
                        .scope(logicalPort(0))
                        .switchId();
    return this->getSw()->getLocalMac(switchId);
  }

  // Without a load balancer config no SAI hash object is
  // created, and neither ECMP level spreads these flows.
  void programHashObject(cfg::SwitchConfig& cfg) {
    auto ensemble = this->getAgentEnsemble();
    auto asic = checkSameAndGetAsicForTesting(ensemble->getL3Asics());
    cfg.loadBalancers()->push_back(utility::getEcmpFullHashConfig({asic}));
  }

  // Adds the RoCE BTH destination queue pair, a UDF on UDP
  // dport 4791 only, to the full hash fields.
  void programQueuePairHashObject(cfg::SwitchConfig& cfg) {
    auto ensemble = this->getAgentEnsemble();
    auto asic = checkSameAndGetAsicForTesting(ensemble->getL3Asics());
    cfg.udfConfig() = utility::addUdfHashConfig(asic->getAsicType());
    cfg.loadBalancers()->push_back(utility::getEcmpFullUdfHashConfig({asic}));
  }

  void applyHashConfig() {
    auto cfg = this->initialConfig(*this->getAgentEnsemble());
    programHashObject(cfg);
    this->applyNewConfig(cfg);
  }

  std::unique_ptr<TxPacket> makeInnerPacket(
      const folly::IPAddressV6& srcIp,
      const folly::IPAddressV6& dstIp,
      uint16_t srcPort,
      uint16_t dstPort,
      uint8_t trafficClass = 0,
      uint8_t hopLimit = 64,
      std::optional<std::vector<uint8_t>> payload = std::nullopt) {
    return utility::makeUDPTxPacket(
        this->getSw(),
        this->getVlanIDForTx(),
        kHostMac,
        intfMac(),
        folly::IPAddress(srcIp),
        folly::IPAddress(dstIp),
        srcPort,
        dstPort,
        trafficClass,
        hopLimit,
        std::move(payload));
  }

  int64_t innerPacketLength(const folly::IPAddressV6& dstIp) {
    auto packet =
        makeInnerPacket(folly::IPAddressV6("100::10"), dstIp, 8000, 8001);
    return static_cast<int64_t>(packet->buf()->computeChainDataLength());
  }

  std::map<PortID, HwPortStats> portStatsSnapshot(
      const std::vector<PortID>& ports) {
    std::map<PortID, HwPortStats> stats;
    for (const auto& port : ports) {
      stats[port] = getLatestPortStats(port);
    }
    return stats;
  }

  // Per-port egress packet deltas once totalPackets have egressed.
  std::map<PortID, int64_t> egressPacketDeltas(
      const std::vector<PortID>& ports,
      const std::map<PortID, HwPortStats>& before,
      int64_t totalPackets) {
    std::map<PortID, int64_t> packets;
    WITH_RETRIES({
      int64_t total = 0;
      for (auto port : ports) {
        auto after = getLatestPortStats(port);
        packets[port] =
            *after.outUnicastPkts_() - *before.at(port).outUnicastPkts_();
        total += packets[port];
      }
      EXPECT_EVENTUALLY_EQ(total, totalPackets);
    });
    return packets;
  }

  // Load balance verification for the ECMP tests, following the
  // utility::pumpTrafficAndVerifyLoadBalanced shape: pump many
  // distinct flows in one burst, wait once at the end for all of
  // them to egress, then check the spread. Pumping 10000 flows
  // (the ECMP default count) keeps a 25% deviation bound
  // meaningful; 64 flows cannot distinguish a skewed hash from
  // sampling noise. Flows vary over a 100 x 100 grid of inner
  // source addresses and source ports so the two hash fields vary
  // independently. Waiting after each packet, as
  // ensureSendPacketOutOfPort does, costs 2s per packet and must
  // not come back here.
  static constexpr int kLoadBalanceGridSize = 100;
  static constexpr int kLoadBalanceFlowCount =
      kLoadBalanceGridSize * kLoadBalanceGridSize;
  static constexpr int kLoadBalanceDeviationPct = 25;

  // Per-port egress deltas for one burst: packet counts and
  // outBytes, both measured from before/after snapshots so
  // background traffic cannot keep a clear-wait from finishing.
  struct EgressDeltas {
    std::map<PortID, int64_t> packets;
    std::map<PortID, int64_t> bytes;
  };

  // Send the load balance flows out of ingressPort in one burst,
  // with no per-packet wait, and return per-port deltas once all
  // flows have egressed.
  EgressDeltas sendLoadBalanceFlowsAndCountEgress(
      const folly::IPAddressV6& dst,
      const std::vector<PortID>& ports,
      PortID ingressPort) {
    auto before = portStatsSnapshot(ports);
    for (int srcIdx = 0; srcIdx < kLoadBalanceGridSize; ++srcIdx) {
      for (int sportIdx = 0; sportIdx < kLoadBalanceGridSize; ++sportIdx) {
        auto packet = makeInnerPacket(
            folly::IPAddressV6("100::" + std::to_string(10 + srcIdx)),
            dst,
            static_cast<uint16_t>(8000 + sportIdx),
            8001);
        getAgentEnsemble()->sendPacketAsync(
            std::move(packet), PortDescriptor(ingressPort), std::nullopt);
      }
    }
    auto packets = egressPacketDeltas(ports, before, kLoadBalanceFlowCount);
    auto after = portStatsSnapshot(ports);
    std::map<PortID, int64_t> bytes;
    for (const auto& port : ports) {
      bytes[port] = *after[port].outBytes_() - *before[port].outBytes_();
    }
    return {packets, bytes};
  }

  EgressDeltas sendDecapLoadBalanceFlowsAndCountEgress(
      const std::vector<PortID>& ports,
      PortID ingressPort,
      int64_t& outerLen) {
    auto before = portStatsSnapshot(ports);
    outerLen = 0;
    for (int srcIdx = 0; srcIdx < kLoadBalanceGridSize; ++srcIdx) {
      for (int sportIdx = 0; sportIdx < kLoadBalanceGridSize; ++sportIdx) {
        auto txPacket = utility::makeVxlanTxPacket(
            utility::makeAllocator(this->getSw()),
            this->getVlanIDForTx(),
            kRemoteMac,
            intfMac(),
            kDecapRemoteVtep,
            kDecapLocalVtep,
            kVni,
            kHostMac,
            stationMac(),
            folly::IPAddressV6("100::" + std::to_string(10 + srcIdx)),
            kDecapInnerDstIp,
            static_cast<uint16_t>(8000 + sportIdx),
            8001);
        outerLen =
            static_cast<int64_t>(txPacket->buf()->computeChainDataLength());
        getAgentEnsemble()->sendPacketAsync(
            std::move(txPacket), PortDescriptor(ingressPort), std::nullopt);
      }
    }
    auto packets = egressPacketDeltas(ports, before, kLoadBalanceFlowCount);
    auto after = portStatsSnapshot(ports);
    std::map<PortID, int64_t> bytes;
    for (const auto& port : ports) {
      bytes[port] = *after[port].outBytes_() - *before[port].outBytes_();
    }
    return {packets, bytes};
  }

  // Every packet must land on a member, and member egress must sit
  // within 25% deviation, as in the ECMP load balance tests.
  // Balance is judged on the burst deltas, not the absolute
  // counters, so no stats are cleared or waited on.
  void expectBalancedEgress(
      const std::vector<PortID>& ports,
      const std::set<int>& memberIdx,
      const EgressDeltas& deltas) {
    std::vector<PortID> memberPorts;
    for (size_t i = 0; i < ports.size(); ++i) {
      if (memberIdx.count(static_cast<int>(i))) {
        EXPECT_GT(deltas.packets.at(ports[i]), 0)
            << "expected underlay egress on port " << ports[i];
        memberPorts.push_back(ports[i]);
      } else {
        EXPECT_EQ(deltas.packets.at(ports[i]), 0)
            << "unexpected underlay egress on port " << ports[i];
      }
    }
    std::map<PortID, HwPortStats> memberStats;
    for (const auto& port : memberPorts) {
      HwPortStats stats;
      stats.outBytes_() = deltas.bytes.at(port);
      memberStats[port] = stats;
    }
    EXPECT_TRUE(utility::isLoadBalanced(memberStats, kLoadBalanceDeviationPct))
        << "egress not balanced within 25% across members";
  }

  PortID mirrorPort() const {
    return logicalPort(2);
  }

  // Mirrored copies loop back into the mirror port and are
  // trapped to the CPU: the only way to observe an egressed
  // frame on a standalone switch.
  void applyEgressMirror(
      cfg::SwitchConfig cfg,
      const std::vector<PortID>& egressPorts) {
    auto ensemble = this->getAgentEnsemble();
    utility::addMirrorConfig<folly::IPAddressV6>(
        &cfg,
        *ensemble,
        utility::kEgressSpan,
        false /*truncate*/,
        utility::kDscpDefault,
        2 /*mirrorToPortIndex*/);
    for (auto port : egressPorts) {
      utility::findCfgPort(cfg, port)->egressMirror() = utility::kEgressSpan;
    }
    auto asic = checkSameAndGetAsicForTesting(ensemble->getL3Asics());
    utility::configureTrapAcl(asic, cfg, mirrorPort());
    this->applyNewConfig(cfg);
  }
};

class AgentVxlanEncapTest : public AgentVxlanTest {
 protected:
  static inline const folly::IPAddressV6 kRemoteVtep2{"10::3"};
  static inline const folly::IPAddressV6 kOverlayPrefix2{"101::"};
  static inline const folly::IPAddressV6 kOverlayDst2{"101::1"};
  static inline const folly::IPAddressV6 kOverlayPrefixEcmp{"104::"};
  static inline const folly::IPAddressV6 kOverlayDstEcmp{"104::1"};
  static inline const folly::IPAddressV6 kRemoteVtep3{"10::4"};
  static inline const folly::IPAddressV6 kOverlayPrefix3{"102::"};
  static inline const folly::IPAddressV6 kOverlayDst3{"102::1"};
  static inline const folly::IPAddressV6 kRemoteVtep4{"10::5"};
  static inline const folly::IPAddressV6 kOverlayPrefix4{"103::"};
  static inline const folly::IPAddressV6 kOverlayDst4{"103::1"};
  static inline const folly::IPAddressV6 kReresolutionVtep{"10::1:0:0:2"};
  static inline const folly::IPAddressV6 kLessSpecificPrefix{"10::"};
  static inline const folly::IPAddressV6 kMoreSpecificPrefix{"10::1:0:0:0"};
  // Inner traffic ingresses on port 4, outside the underlay
  // egress set, so its interface is in the overlay VRF.
  static inline const VrfPorts kEncapVrfPorts{{kOverlayVrf, {4}}};

  std::vector<ProductionFeature> getProductionFeaturesVerified()
      const override {
    return {ProductionFeature::VXLAN_ENCAP, ProductionFeature::MULTI_VRF};
  }

  void setCmdLineFlagOverrides() const override {
    AgentVxlanTest::setCmdLineFlagOverrides();
    // Managed VXLAN next hops resolve through next hop IDs.
    FLAGS_enable_nexthop_id_manager = true;
    FLAGS_resolve_nexthops_from_id = true;
  }

  cfg::SwitchConfig initialConfig(
      const AgentEnsemble& ensemble) const override {
    return vxlanConfig(ensemble, kLocalVtep, kRemoteVtep);
  }

  void verifyEncapOnPort(
      const folly::IPAddressV6& overlayDst,
      PortID expectPort,
      const std::vector<PortID>& otherPorts) {
    auto txPacket =
        makeInnerPacket(folly::IPAddressV6("100::10"), overlayDst, 8000, 8001);
    auto innerLen =
        static_cast<int64_t>(txPacket->buf()->computeChainDataLength());
    auto expectBefore = getLatestPortStats(expectPort);
    std::map<PortID, HwPortStats> othersBefore;
    for (const auto& otherPort : otherPorts) {
      othersBefore[otherPort] = getLatestPortStats(otherPort);
    }
    // Inject on the overlay VRF ingress port, so the inner
    // lookup happens in the overlay VRF.
    this->getAgentEnsemble()->ensureSendPacketOutOfPort(
        std::move(txPacket), logicalPort(4));
    WITH_RETRIES({
      auto statsNow = getLatestPortStats(expectPort);
      EXPECT_EVENTUALLY_TRUE(*statsNow.outBytes_() > *expectBefore.outBytes_());
    });
    auto expectAfter = getNextUpdatedPortStats(expectPort);
    EXPECT_EQ(
        *expectAfter.outUnicastPkts_() - *expectBefore.outUnicastPkts_(), 1);
    EXPECT_EQ(
        *expectAfter.outBytes_() - *expectBefore.outBytes_(),
        innerLen + kVxlanOverhead);
    EXPECT_EQ(
        *expectAfter.inBytes_() - *expectBefore.inBytes_(),
        innerLen + kVxlanOverhead);
    for (const auto& otherPort : otherPorts) {
      auto otherAfter = getLatestPortStats(otherPort);
      EXPECT_EQ(*otherAfter.outBytes_(), *othersBefore[otherPort].outBytes_());
      EXPECT_EQ(
          *otherAfter.outUnicastPkts_(),
          *othersBefore[otherPort].outUnicastPkts_());
    }
  }

  void verifyFourVteps() {
    auto ports = firstNLogicalPorts(4);
    const std::vector<folly::IPAddressV6> dsts{
        kOverlayDst, kOverlayDst2, kOverlayDst3, kOverlayDst4};
    for (int i = 0; i < 4; ++i) {
      std::vector<PortID> others;
      for (int j = 0; j < 4; ++j) {
        if (j != i) {
          others.push_back(ports[j]);
        }
      }
      verifyEncapOnPort(dsts[i], ports[i], others);
    }
  }

  void setupOverlayEcmp() {
    bindVrfPorts(kEncapVrfPorts);
    addVxlanRoute(0, kRemoteVtep, kOverlayPrefix, stationMac(), kVni);
    addVxlanRoute(1, kRemoteVtep2, kOverlayPrefix2, stationMac(), kVni);
    addVxlanRoute(2, kRemoteVtep3, kOverlayPrefix3, stationMac(), kVni);
    addVxlanRoute(3, kRemoteVtep4, kOverlayPrefix4, stationMac(), kVni);
    auto nhops = resolvedNhops(4);
    const std::vector<folly::IPAddressV6> vteps{
        kRemoteVtep, kRemoteVtep2, kRemoteVtep3, kRemoteVtep4};
    std::vector<ResolvedNextHop> members;
    members.reserve(vteps.size());
    for (int i = 0; i < 4; ++i) {
      members.push_back(
          vxlanNextHop(vteps[i], nhops.nhop(i).intf, stationMac(), kVni));
    }
    RouteNextHopSet nextHops(members.begin(), members.end());
    addBgpRoute(
        kOverlayVrf, folly::IPAddress(kOverlayPrefixEcmp), 64, nextHops, 1);
  }

  void verifyOverlayEcmp() {
    // Prove each member on its own first, so a balancing
    // failure cannot be a misconfigured member.
    verifyFourVteps();
    auto ports = firstNLogicalPorts(4);
    // Inject on a port outside the ECMP member set, so the
    // member counters see only encapped egress.
    auto deltas = sendLoadBalanceFlowsAndCountEgress(
        kOverlayDstEcmp, ports, logicalPort(4));
    int64_t encappedLen = innerPacketLength(kOverlayDstEcmp) + kVxlanOverhead;
    for (const auto& port : ports) {
      EXPECT_EQ(deltas.bytes[port], deltas.packets[port] * encappedLen);
    }
    expectBalancedEgress(ports, {0, 1, 2, 3}, deltas);
  }

  void setupUnderlayEcmp() {
    bindVrfPorts(kEncapVrfPorts);
    applyHashConfig();
    addEcmpRoute(folly::IPAddress(kRemoteVtep), 128, {0, 1, 2, 3});
    auto nhops = resolvedNhops(1);
    addBgpRoute(
        kOverlayVrf,
        folly::IPAddress(kOverlayPrefix),
        64,
        {vxlanNextHop(kRemoteVtep, nhops.nhop(0).intf, stationMac(), kVni)},
        1);
  }

  void verifyUnderlayEcmp() {
    auto ports = firstNLogicalPorts(4);
    auto deltas =
        sendLoadBalanceFlowsAndCountEgress(kOverlayDst, ports, logicalPort(4));
    expectBalancedEgress(ports, {0, 1, 2, 3}, deltas);
  }

  void setupUnderlayReresolution() {
    bindVrfPorts(kEncapVrfPorts);
    applyHashConfig();
    addEcmpRoute(folly::IPAddress(kLessSpecificPrefix), 64, {0, 1});
    // The overlay next hop is created after the less specific
    // underlay route, so the SDK resolves the VTEP through it.
    auto nhops = resolvedNhops(1);
    addBgpRoute(
        kOverlayVrf,
        folly::IPAddress(kOverlayPrefix),
        64,
        {vxlanNextHop(
            kReresolutionVtep, nhops.nhop(0).intf, stationMac(), kVni)},
        1);
  }

  void verifyUnderlayLb(const std::set<int>& memberIdx) {
    auto ports = firstNLogicalPorts(4);
    auto deltas =
        sendLoadBalanceFlowsAndCountEgress(kOverlayDst, ports, logicalPort(4));
    expectBalancedEgress(ports, memberIdx, deltas);
  }

  void verifyUnderlayReresolution() {
    // Resolved through the less specific /64: ports 0,1.
    verifyUnderlayLb({0, 1});
    addEcmpRoute(folly::IPAddress(kMoreSpecificPrefix), 96, {2, 3});
    // The more specific /96 takes over the underlay resolution.
    verifyUnderlayLb({2, 3});
    removeBgpRoute(RouterID(0), folly::IPAddress(kMoreSpecificPrefix), 96);
    // Removing it falls back to the /64 resolution.
    verifyUnderlayLb({0, 1});
  }
};

// host [overlay vrf] - local-vtep - tunnel [default vrf]
//   - remote-vtep-a - host-a (port0)
//   - remote-vtep-b - host-b (port1)
TEST_F(AgentVxlanEncapTest, encapOnCorrectEgressPortPerVtep) {
  auto setup = [this]() {
    bindVrfPorts(kEncapVrfPorts);
    addVxlanRoute(0, kRemoteVtep, kOverlayPrefix, stationMac(), kVni);
    addVxlanRoute(1, kRemoteVtep2, kOverlayPrefix2, stationMac(), kVni);
  };
  auto verify = [this]() {
    verifyEncapOnPort(kOverlayDst, logicalPort(0), {logicalPort(1)});
    verifyEncapOnPort(kOverlayDst2, logicalPort(1), {logicalPort(0)});
  };
  verifyAcrossWarmBoots(setup, verify);
}

// host [overlay vrf] - local-vtep - tunnel [default vrf] - remote-vteps - hosts
// (ports 0-3)
TEST_F(AgentVxlanEncapTest, encapOverlayEcmp) {
  auto setup = [this]() {
    applyHashConfig();
    setupOverlayEcmp();
  };
  auto verify = [this]() { verifyOverlayEcmp(); };
  verifyAcrossWarmBoots(setup, verify);
}

// host [overlay vrf] - local-vtep - tunnel [default vrf, 4 underlay paths] -
// remote-vtep - host
TEST_F(AgentVxlanEncapTest, encapUnderlayEcmp) {
  auto setup = [this]() { setupUnderlayEcmp(); };
  auto verify = [this]() { verifyUnderlayEcmp(); };
  verifyAcrossWarmBoots(setup, verify);
}

// host [overlay vrf] - local-vtep - tunnel [default vrf] - remote-vtep - host
TEST_F(AgentVxlanEncapTest, encapUnderlayReresolution) {
  auto setup = [this]() { setupUnderlayReresolution(); };
  auto verify = [this]() { verifyUnderlayReresolution(); };
  verifyAcrossWarmBoots(setup, verify);
}

class AgentVxlanDecapTest : public AgentVxlanTest {
 protected:
  std::vector<ProductionFeature> getProductionFeaturesVerified()
      const override {
    return {ProductionFeature::VXLAN_DECAP, ProductionFeature::MULTI_VRF};
  }

  cfg::SwitchConfig initialConfig(
      const AgentEnsemble& ensemble) const override {
    return decapConfig(ensemble);
  }

  void setupDecap() {
    bindVrfPorts(kDecapVrfPorts);
    addDecapRoute();
  }

  void verifyDecap() {
    verifyDecapToVrf(kVni, logicalPort(1), stationMac());
    verifyDecapToVrf(kVni2, logicalPort(5), stationMac());
  }

  void verifyDecapRouterMac() {
    verifyDecapToVrf(kVni, logicalPort(1), kTestVxlanRouterMac);
  }

  std::unique_ptr<TxPacket> makeDecapPacket(
      const folly::IPAddressV6& outerDstIp,
      uint32_t vni,
      const folly::MacAddress& innerDstMac,
      const folly::IPAddressV6& innerDstIp = kDecapInnerDstIp) {
    return utility::makeVxlanTxPacket(
        utility::makeAllocator(this->getSw()),
        this->getVlanIDForTx(),
        kRemoteMac,
        intfMac(),
        kDecapRemoteVtep,
        outerDstIp,
        vni,
        kHostMac,
        innerDstMac,
        kDecapInnerSrcIp,
        innerDstIp,
        8000,
        8001);
  }

  void verifyDecapToVrf(
      uint32_t vni,
      PortID egressPort,
      const folly::MacAddress& innerDstMac,
      std::optional<PortID> ingress = std::nullopt) {
    auto txPacket = makeDecapPacket(kDecapLocalVtep, vni, innerDstMac);
    auto outerLen =
        static_cast<int64_t>(txPacket->buf()->computeChainDataLength());
    auto ingressPort = ingress.value_or(logicalPort(0));
    auto ingressBefore = getLatestPortStats(ingressPort);
    auto egressBefore = getLatestPortStats(egressPort);
    this->getAgentEnsemble()->ensureSendPacketOutOfPort(
        std::move(txPacket), ingressPort);
    WITH_RETRIES({
      auto statsNow = getLatestPortStats(egressPort);
      EXPECT_EVENTUALLY_TRUE(*statsNow.outBytes_() > *egressBefore.outBytes_());
    });
    auto egressAfter = getNextUpdatedPortStats(egressPort);
    auto ingressAfter = getLatestPortStats(ingressPort);
    EXPECT_EQ(
        *egressAfter.outUnicastPkts_() - *egressBefore.outUnicastPkts_(), 1);
    EXPECT_EQ(
        *egressAfter.outBytes_() - *egressBefore.outBytes_(),
        outerLen - kVxlanOverhead);
    EXPECT_EQ(*ingressAfter.inBytes_() - *ingressBefore.inBytes_(), outerLen);
  }

  // Route the decapped inner destination over ports 1-4.
  // Port 0 stays the VXLAN ingress, outside the member set.
  void setupDecapEcmp() {
    bindVrfPorts(kDecapVrfPorts);
    applyHashConfig();
    auto nhops = resolvedNhops(5, true /*useLinkLocal*/);
    RouteNextHopSet nextHops;
    for (int idx = 1; idx <= 4; ++idx) {
      auto nhop = nhops.nhop(idx);
      CHECK(nhop.linkLocalNhopIp.has_value());
      nextHops.insert(
          plainNextHop(folly::IPAddress(*nhop.linkLocalNhopIp), nhop.intf));
    }
    addBgpRoute(kOverlayVrf, folly::IPAddress(kDecapInnerDstIp), 128, nextHops);
  }

  void verifyDecapEcmp() {
    auto ports = logicalPorts({1, 2, 3, 4});
    int64_t outerLen = 0;
    auto deltas = sendDecapLoadBalanceFlowsAndCountEgress(
        ports, logicalPort(0), outerLen);
    int64_t innerLen = outerLen - kVxlanOverhead;
    for (auto port : ports) {
      EXPECT_EQ(deltas.bytes[port], deltas.packets[port] * innerLen);
    }
    expectBalancedEgress(ports, {0, 1, 2, 3}, deltas);
  }

  // The decap map holds only kVni and kVni2.
  static constexpr uint32_t kUnmappedVni{10003};
  // Not a local VTEP, outside every interface subnet, and no route.
  static inline const folly::IPAddressV6 kUnknownOuterDstIp{"5000::6"};
  // Outside every interface subnet, and routed only in the default VRF.
  static inline const folly::IPAddressV6 kUnderlayOnlyPrefix{"5001::"};
  static inline const folly::IPAddressV6 kUnderlayOnlyDstIp{"5001::6"};

  void setupNoDecap() {
    setupDecap();
    auto nhops = resolvedNhops(1);
    auto nhop = nhops.nhop(0);
    addBgpRoute(
        RouterID(0),
        folly::IPAddress(kUnderlayOnlyPrefix),
        64,
        {plainNextHop(folly::IPAddress(nhop.ip), nhop.intf)},
        underlayLevel());
  }

  void verifyNoDecap() {
    auto underlayPort = logicalPort(0);
    // Phase 1: the outer dst is the local VTEP, but the VNI is not in the
    // decap map. The ASIC drops the packet and counts an ingress discard.
    verifyIngressDrop(
        makeDecapPacket(kDecapLocalVtep, kUnmappedVni, stationMac()),
        underlayPort,
        [](const HwPortStats& stats) { return *stats.inDiscards_(); });
    // Phase 2: the outer dst is not a local VTEP and has no route. The
    // default route drops the packet and counts a null route discard.
    verifyIngressDrop(
        makeDecapPacket(kUnknownOuterDstIp, kVni, stationMac()),
        underlayPort,
        [](const HwPortStats& stats) { return *stats.inDstNullDiscards_(); });
    // Phases 3 to 6 send on a port in overlay VRF 1001. In combined ALPM mode
    // the BRCM SAI adds a DROP default route to every non-default VRF, so a
    // route miss in VRF 1001 counts a null route discard.
    auto overlayPort = logicalPort(2);
    // Phase 3: the outer dst is not a local VTEP, and only the default VRF
    // has a route for it. The lookup is in VRF 1001, which has no route for
    // it, so the packet is dropped.
    verifyIngressDrop(
        makeDecapPacket(kUnderlayOnlyDstIp, kVni, stationMac()),
        overlayPort,
        [](const HwPortStats& stats) { return *stats.inDstNullDiscards_(); });
    // Phase 4: a valid decap packet with the VNI of VRF 1001. FBOSS programs
    // the tunnel termination in the default VRF, but the termination still
    // matches a packet that enters in VRF 1001 (measured on TH5 with BRCM SAI
    // 16.x). The ASIC decaps the packet and routes the inner packet in
    // VRF 1001 out port 1.
    verifyDecapToVrf(kVni, logicalPort(1), stationMac(), overlayPort);
    // Phase 5: as phase 4, but with the VNI of VRF 1002. The VNI, not the
    // ingress port, selects the inner VRF: the inner packet is routed in
    // VRF 1002 out port 5.
    verifyDecapToVrf(kVni2, logicalPort(5), stationMac(), overlayPort);
    // Phase 6: as phase 4, but only the default VRF has a route for the inner
    // dst. The VNI selects VRF 1001 for the inner lookup, which misses, so the
    // packet is dropped: there is no fallback to the default VRF.
    verifyIngressDrop(
        makeDecapPacket(
            kDecapLocalVtep, kVni, stationMac(), kUnderlayOnlyDstIp),
        overlayPort,
        [](const HwPortStats& stats) { return *stats.inDstNullDiscards_(); });
  }

  template <typename DropCounterFn>
  void verifyIngressDrop(
      std::unique_ptr<TxPacket> txPacket,
      PortID ingressPort,
      DropCounterFn dropCounter) {
    auto before = dropCounter(getLatestPortStats(ingressPort));
    this->getAgentEnsemble()->ensureSendPacketOutOfPort(
        std::move(txPacket), ingressPort);
    WITH_RETRIES({
      EXPECT_EVENTUALLY_GT(
          dropCounter(getLatestPortStats(ingressPort)), before);
    });
  }
};

// remote-vtep - tunnel [default vrf] - local-vtep - host [overlay vrf 1]
// (port1)
//                                                  \- host [overlay vrf 2]
//                                                  (port5)
TEST_F(AgentVxlanDecapTest, receivePacketOnVxlanDecapTunnel) {
  auto setup = [this]() { setupDecap(); };
  auto verify = [this]() { verifyDecap(); };
  verifyAcrossWarmBoots(setup, verify);
}

// remote-vtep - tunnel [default vrf] - local-vtep - hosts [overlay vrf] (ports
// 1-4)
TEST_F(AgentVxlanDecapTest, decapEgressEcmp) {
  auto setup = [this]() { setupDecapEcmp(); };
  auto verify = [this]() { verifyDecapEcmp(); };
  verifyAcrossWarmBoots(setup, verify);
}

// remote-vtep - tunnel [default vrf] - local-vtep - host [overlay vrf] (port1)
// Inner destination MAC is the VXLAN router MAC from config: the packet
// must still terminate (decap) and forward out.
TEST_F(AgentVxlanDecapTest, decapWithVxlanRouterMac) {
  auto setup = [this]() { setupDecap(); };
  auto verify = [this]() { verifyDecapRouterMac(); };
  verifyAcrossWarmBoots(setup, verify);
}

// remote-vtep - tunnel [default vrf] - local-vtep - hosts [overlay vrfs]
// Phases 1 and 2 send VXLAN packets on the underlay port, and phases 3 to 6
// on a port in an overlay VRF. Phases 4 and 5 show that a VXLAN packet to
// the local VTEP that enters on an overlay port is decapped and routed in
// the VRF of its VNI. The other phases drop the packet at ingress.
// verifyNoDecap explains each phase.
TEST_F(AgentVxlanDecapTest, decapUnknownVniAndOuterDstIp) {
  auto setup = [this]() { setupNoDecap(); };
  auto verify = [this]() { verifyNoDecap(); };
  verifyAcrossWarmBoots(setup, verify);
}

class AgentVxlanSnoopTest : public AgentVxlanTest {
 protected:
  // Inner traffic ingresses on ports 4 and 5, one per overlay
  // VRF.
  static inline const VrfPorts kSnoopVrfPorts{
      {kOverlayVrf, {4}},
      {kOverlayVrf2, {5}}};

  // The snooper count is the check here, so these tests skip the
  // egress stats wait of ensureSendPacketOutOfPort, which costs
  // 2 s per packet.
  void sendPacketOutOfPortAsync(std::unique_ptr<TxPacket> pkt, PortID port) {
    this->getAgentEnsemble()->sendPacketAsync(
        std::move(pkt), PortDescriptor(port), std::nullopt);
  }

  std::vector<ProductionFeature> getProductionFeaturesVerified()
      const override {
    return {
        ProductionFeature::VXLAN_ENCAP,
        ProductionFeature::VXLAN_DECAP,
        ProductionFeature::MULTI_VRF,
        ProductionFeature::EGRESS_MIRRORING};
  }

  // Second remote VTEP, for the second overlay VRF. Each VRF
  // gets its own tunnel next hop by IP, so the two next hops
  // are distinct objects even though they share the tunnel.
  static inline const folly::IPAddressV6 kRemoteVtep2{"10::3"};

  void setCmdLineFlagOverrides() const override {
    AgentVxlanTest::setCmdLineFlagOverrides();
    // Managed VXLAN next hops resolve through next hop IDs.
    FLAGS_enable_nexthop_id_manager = true;
    FLAGS_resolve_nexthops_from_id = true;
  }

  cfg::SwitchConfig initialConfig(
      const AgentEnsemble& ensemble) const override {
    return vxlanConfig(ensemble, kLocalVtep, kRemoteVtep);
  }

  void setupEncapSnoop() {
    bindVrfPorts(kSnoopVrfPorts);
    auto cfg = this->initialConfig(*this->getAgentEnsemble());
    programQueuePairHashObject(cfg);
    applyEgressMirror(cfg, {logicalPort(0)});
    addVxlanRoute(0, kRemoteVtep, kOverlayPrefix, stationMac(), kVni);
  }

  void setupEncapSnoopNoOverlayDstMac() {
    bindVrfPorts(kSnoopVrfPorts);
    auto cfg = this->initialConfig(*this->getAgentEnsemble());
    programHashObject(cfg);
    applyEgressMirror(cfg, {logicalPort(0)});
    addVxlanRoute(0, kRemoteVtep, kOverlayPrefix, std::nullopt, kVni);
  }

  void setupTwoOverlayVrfs() {
    bindVrfPorts(kSnoopVrfPorts);
    auto cfg = this->initialConfig(*this->getAgentEnsemble());
    programHashObject(cfg);
    applyEgressMirror(cfg, {logicalPort(0)});
    addVxlanRoute(0, kRemoteVtep, kOverlayPrefix, stationMac(), kVni);
    // The second overlay VRF uses its own remote VTEP, so its
    // tunnel next hop is a distinct object from the first VRF's
    // (same tunnel, different IP) carrying its own VNI. The
    // underlay route for the second VTEP resolves through the
    // same first underlay neighbor, so both VRFs' encapped
    // packets egress port 0 and reach the mirror.
    auto nhops = resolvedNhops(1);
    addBgpRoute(
        RouterID(0),
        folly::IPAddress(kRemoteVtep2),
        128,
        {plainNextHop(folly::IPAddress(nhops.nhop(0).ip), nhops.nhop(0).intf)},
        underlayLevel());
    addBgpRoute(
        kOverlayVrf2,
        folly::IPAddress(kOverlayPrefix),
        64,
        {vxlanNextHop(kRemoteVtep2, nhops.nhop(0).intf, stationMac(), kVni2)},
        1);
  }

  void verifyTwoOverlayVrfsTwoVnis() {
    utility::SwSwitchPacketSnooper snooper(this->getSw(), "vxlanTwoVrfSnooper");
    snooper.ignoreUnclaimedRxPkts();
    constexpr int kNumFlows = 16;
    // Inner sports 8000+ ingress on port 4 (first overlay VRF),
    // 9000+ on port 5 (second overlay VRF).
    for (int i = 0; i < kNumFlows; ++i) {
      auto packet = makeInnerPacket(
          folly::IPAddressV6("100::10"),
          kOverlayDst,
          static_cast<uint16_t>(8000 + i),
          8001);
      sendPacketOutOfPortAsync(std::move(packet), logicalPort(4));
    }
    for (int i = 0; i < kNumFlows; ++i) {
      auto packet = makeInnerPacket(
          folly::IPAddressV6("100::10"),
          kOverlayDst,
          static_cast<uint16_t>(9000 + i),
          8001);
      sendPacketOutOfPortAsync(std::move(packet), logicalPort(5));
    }
    int fromFirstVrf = 0;
    int fromSecondVrf = 0;
    auto accepted = utility::verifySnoopedVxlanPackets(
        snooper,
        2 * kNumFlows,
        [&](const utility::EthFrame&, const utility::VxlanPacket& vxlan) {
          const auto& innerV6 = vxlan.innerFrame.v6PayLoad();
          if (!innerV6.has_value() || !innerV6->udpPayload().has_value()) {
            return false;
          }
          auto sport = innerV6->udpPayload()->header().srcPort;
          if (sport >= 8000 && sport < 8000 + kNumFlows) {
            // Ingressed in the first overlay VRF: its VNI.
            EXPECT_EQ(vxlan.vni, kVni);
            ++fromFirstVrf;
            return true;
          }
          if (sport >= 9000 && sport < 9000 + kNumFlows) {
            // Ingressed in the second overlay VRF: the other VNI.
            EXPECT_EQ(vxlan.vni, kVni2);
            ++fromSecondVrf;
            return true;
          }
          return false;
        });
    EXPECT_EQ(accepted, 2 * kNumFlows);
    EXPECT_EQ(fromFirstVrf, kNumFlows);
    EXPECT_EQ(fromSecondVrf, kNumFlows);
  }

  void verifyUdpSportVaries() {
    utility::SwSwitchPacketSnooper snooper(this->getSw(), "vxlanSportSnooper");
    snooper.ignoreUnclaimedRxPkts();
    constexpr int kNumFlows = 64;
    for (int i = 0; i < kNumFlows; ++i) {
      auto packet = makeInnerPacket(
          folly::IPAddressV6("100::" + std::to_string(10 + i)),
          kOverlayDst,
          static_cast<uint16_t>(8000 + i),
          8001);
      sendPacketOutOfPortAsync(std::move(packet), logicalPort(4));
    }
    std::set<uint16_t> sports;
    int captured = utility::verifySnoopedVxlanPackets(
        snooper,
        kNumFlows,
        [&](const utility::EthFrame&, const utility::VxlanPacket& vxlan) {
          sports.insert(vxlan.udp.header().srcPort);
          return true;
        });
    XLOG(INFO) << "UDP sport capture: " << captured << " VXLAN packets, "
               << sports.size() << " distinct source ports";
    EXPECT_GT(captured, 0);
    // The outer UDP source port is the only per-flow entropy
    // the underlay ECMP can hash on; a fixed port fails here.
    EXPECT_GE(sports.size(), 2);

    // Second phase: repeat one identical packet. The sport is
    // a deterministic hash of the inner flow, so repeating the
    // same packet must not change it. Snooped packets arrive
    // asynchronously, so resend and re-collect until all repeats
    // are captured; leftovers are identical packets and cannot
    // add a distinct sport.
    constexpr int kNumRepeatPackets = 10;
    std::set<uint16_t> repeatSports;
    int repeatCaptured = 0;
    WITH_RETRIES({
      repeatSports.clear();
      repeatCaptured = 0;
      for (int i = 0; i < kNumRepeatPackets; ++i) {
        auto packet = makeInnerPacket(
            folly::IPAddressV6("100::10"), kOverlayDst, 8000, 8001);
        sendPacketOutOfPortAsync(std::move(packet), logicalPort(4));
      }
      repeatCaptured = utility::verifySnoopedVxlanPackets(
          snooper,
          kNumRepeatPackets,
          [&](const utility::EthFrame&, const utility::VxlanPacket& vxlan) {
            repeatSports.insert(vxlan.udp.header().srcPort);
            return true;
          });
      XLOG(INFO) << "UDP sport repeat capture: " << repeatCaptured
                 << " VXLAN packets, " << repeatSports.size()
                 << " distinct source ports";
      EXPECT_EVENTUALLY_EQ(repeatCaptured, kNumRepeatPackets);
      EXPECT_EVENTUALLY_EQ(repeatSports.size(), 1);
    });

    // Third phase: RoCE packets identical except for the BTH
    // destination queue pair, which sits in the UDP payload outside
    // the inner 5-tuple. The sport varies only because the hash
    // object carries the queue pair UDF group. Filtering on the
    // RoCE port skips leftovers from the earlier phases.
    constexpr int kNumQueuePairs = 64;
    for (int queuePair = 0; queuePair < kNumQueuePairs; ++queuePair) {
      auto packet = makeInnerPacket(
          folly::IPAddressV6("100::10"),
          kOverlayDst,
          8000,
          utility::kUdfL4DstPort,
          0,
          64,
          utility::makeRocePayload(
              utility::kUdfRoceOpcodeAck,
              utility::kRoceReserved,
              std::nullopt,
              queuePair));
      sendPacketOutOfPortAsync(std::move(packet), logicalPort(4));
    }
    std::set<uint16_t> queuePairSports;
    int queuePairCaptured = utility::verifySnoopedVxlanPackets(
        snooper,
        kNumQueuePairs,
        [&](const utility::EthFrame&, const utility::VxlanPacket& vxlan) {
          const auto& innerV6 = vxlan.innerFrame.v6PayLoad();
          if (!innerV6.has_value() || !innerV6->udpPayload().has_value() ||
              innerV6->udpPayload()->header().dstPort !=
                  utility::kUdfL4DstPort) {
            return false;
          }
          queuePairSports.insert(vxlan.udp.header().srcPort);
          return true;
        });
    XLOG(INFO) << "UDP sport queue pair capture: " << queuePairCaptured
               << " VXLAN packets, " << queuePairSports.size()
               << " distinct source ports";
    EXPECT_GT(queuePairCaptured, 0);
    EXPECT_GE(queuePairSports.size(), 2);
  }

  void verifyUniformHeaderCopy(const folly::MacAddress& innerDstMac) {
    // The traffic class byte is (DSCP << 2) | ECN. Vary one
    // inner field at a time so a wrong copy has a unique
    // signature.
    struct Probe {
      uint16_t dstPort;
      uint8_t trafficClass;
      uint8_t hopLimit;
    };
    const std::vector<Probe> probes{
        {9001, static_cast<uint8_t>((46 << 2) | 0x2), 37},
        {9002, static_cast<uint8_t>((46 << 2) | 0x2), 99},
        {9003, static_cast<uint8_t>((10 << 2) | 0x2), 99},
        {9004, static_cast<uint8_t>((10 << 2) | 0x1), 99},
    };
    utility::SwSwitchPacketSnooper snooper(this->getSw(), "vxlanHdrSnooper");
    snooper.ignoreUnclaimedRxPkts();
    for (const auto& probe : probes) {
      auto packet = makeInnerPacket(
          folly::IPAddressV6("100::10"),
          kOverlayDst,
          8000,
          probe.dstPort,
          probe.trafficClass,
          probe.hopLimit);
      sendPacketOutOfPortAsync(std::move(packet), logicalPort(4));
    }
    int verified = utility::verifySnoopedVxlanPackets(
        snooper,
        static_cast<int>(probes.size()),
        [&](const utility::EthFrame& frame, const utility::VxlanPacket& vxlan) {
          const auto& innerV6 = vxlan.innerFrame.v6PayLoad();
          if (!innerV6.has_value() || !innerV6->udpPayload().has_value()) {
            return false;
          }
          auto dstPort = innerV6->udpPayload()->header().dstPort;
          const Probe* probe = nullptr;
          for (const auto& candidate : probes) {
            if (candidate.dstPort == dstPort) {
              probe = &candidate;
              break;
            }
          }
          if (!probe) {
            return false;
          }
          utility::VxlanEncapExpected expected;
          expected.outerSrcIp = folly::IPAddress(kLocalVtep);
          expected.outerDstIp = folly::IPAddress(kRemoteVtep);
          expected.outerTrafficClass = probe->trafficClass;
          // The inner packet is routed before it is encapsulated,
          // so the copied hop limit is already decremented.
          expected.outerHopLimit = static_cast<uint8_t>(probe->hopLimit - 1);
          expected.vni = kVni;
          expected.innerDstMac = innerDstMac;
          expected.innerDstIp = folly::IPAddress(kOverlayDst);
          expected.innerDstPort = probe->dstPort;
          utility::verifyVxlanEncap(frame, expected);
          return true;
        });
    EXPECT_EQ(verified, static_cast<int>(probes.size()));
  }

  void setupDecapSnoop() {
    bindVrfPorts(kDecapVrfPorts);
    applyEgressMirror(decapConfig(*this->getAgentEnsemble()), {logicalPort(1)});
    addDecapRoute();
  }

  void verifyDecapUniformHeaderCopy() {
    // Inner traffic class is DSCP 10, ECN ECT for every
    // probe. Vary the outer header so DSCP copy, ECN
    // merge, and TTL copy are checked on separate
    // packets, then DSCP and ECN together.
    struct Probe {
      uint16_t dstPort;
      uint8_t outerTrafficClass;
      uint8_t outerHopLimit;
      uint8_t expectedTrafficClass;
    };
    const std::vector<Probe> probes{
        // DSCP only: outer ECN matches the inner ECT.
        {9101,
         static_cast<uint8_t>((46 << 2) | 0x2),
         99,
         static_cast<uint8_t>((46 << 2) | 0x2)},
        // ECN only: outer DSCP matches the inner DSCP.
        {9102,
         static_cast<uint8_t>((10 << 2) | 0x3),
         99,
         static_cast<uint8_t>((10 << 2) | 0x3)},
        // Both: outer DSCP is copied and outer CE merges.
        {9103,
         static_cast<uint8_t>((46 << 2) | 0x3),
         99,
         static_cast<uint8_t>((46 << 2) | 0x3)},
        // TTL only: outer traffic class matches the inner.
        {9104,
         static_cast<uint8_t>((10 << 2) | 0x2),
         42,
         static_cast<uint8_t>((10 << 2) | 0x2)},
    };
    utility::SwSwitchPacketSnooper snooper(
        this->getSw(), "vxlanDecapHdrSnooper");
    snooper.ignoreUnclaimedRxPkts();
    for (const auto& probe : probes) {
      auto txPacket = utility::makeVxlanTxPacket(
          utility::makeAllocator(this->getSw()),
          this->getVlanIDForTx(),
          kRemoteMac,
          intfMac(),
          kDecapRemoteVtep,
          kDecapLocalVtep,
          kVni,
          kHostMac,
          stationMac(),
          kDecapInnerSrcIp,
          kDecapInnerDstIp,
          8000,
          probe.dstPort,
          probe.outerTrafficClass,
          static_cast<uint8_t>((10 << 2) | 0x2),
          probe.outerHopLimit);
      sendPacketOutOfPortAsync(std::move(txPacket), logicalPort(0));
    }
    int verified = utility::verifySnoopedDecapPackets(
        snooper,
        static_cast<int>(probes.size()),
        [&](const utility::EthFrame& frame) {
          const auto& v6 = frame.v6PayLoad();
          if (!v6.has_value() || !v6->udpPayload().has_value()) {
            return false;
          }
          auto dstPort = v6->udpPayload()->header().dstPort;
          const Probe* probe = nullptr;
          for (const auto& candidate : probes) {
            if (candidate.dstPort == dstPort) {
              probe = &candidate;
              break;
            }
          }
          if (!probe) {
            return false;
          }
          utility::VxlanDecapExpected expected;
          // UNIFORM decap copies the outer DSCP to the inner
          // header; STANDARD ECN turns an inner ECT into CE when
          // the outer header carries CE.
          expected.innerTrafficClass = probe->expectedTrafficClass;
          // The decapped packet is routed before it egresses, so
          // the copied hop limit is already decremented.
          expected.innerHopLimit =
              static_cast<uint8_t>(probe->outerHopLimit - 1);
          expected.innerSrcIp = folly::IPAddress(kDecapInnerSrcIp);
          expected.innerDstIp = folly::IPAddress(kDecapInnerDstIp);
          expected.innerDstPort = probe->dstPort;
          utility::verifyVxlanDecap(frame, expected);
          return true;
        });
    EXPECT_EQ(verified, static_cast<int>(probes.size()));
  }
};

// hosts [overlay vrf 1 + 2] - local-vtep - tunnel [default vrf] - remote-vteps
// (10::2 for vrf 1, 10::3 for vrf 2) - hosts
TEST_F(AgentVxlanSnoopTest, encapTwoOverlayVrfsTwoVnis) {
  auto setup = [this]() { setupTwoOverlayVrfs(); };
  auto verify = [this]() { verifyTwoOverlayVrfsTwoVnis(); };
  verifyAcrossWarmBoots(setup, verify);
}

// host [overlay vrf] - local-vtep - tunnel [default vrf] - remote-vtep - host
TEST_F(AgentVxlanSnoopTest, encapUdpSportVariesAcrossFlows) {
  auto setup = [this]() { setupEncapSnoop(); };
  auto verify = [this]() { verifyUdpSportVaries(); };
  verifyAcrossWarmBoots(setup, verify);
}

// host [overlay vrf] - local-vtep - tunnel [default vrf] - remote-vtep - host
TEST_F(AgentVxlanSnoopTest, encapUniformCopiesToOuterHeader) {
  auto setup = [this]() { setupEncapSnoop(); };
  auto verify = [this]() { verifyUniformHeaderCopy(stationMac()); };
  verifyAcrossWarmBoots(setup, verify);
}

// host [overlay vrf] - local-vtep - tunnel [default vrf] - remote-vtep - host
// No overlay destination MAC in the route: the tunnel next hop
// must fall back to the switch VXLAN router MAC from config,
// which differs from the station MAC used explicitly elsewhere.
TEST_F(AgentVxlanSnoopTest, encapNoOverlayDstMacUsesRouterMac) {
  auto setup = [this]() { setupEncapSnoopNoOverlayDstMac(); };
  auto verify = [this]() { verifyUniformHeaderCopy(kTestVxlanRouterMac); };
  verifyAcrossWarmBoots(setup, verify);
}

// remote-vtep - tunnel [default vrf] - local-vtep - host [overlay vrf] (port1)
TEST_F(AgentVxlanSnoopTest, decapUniformCopiesToInnerHeader) {
  auto setup = [this]() { setupDecapSnoop(); };
  auto verify = [this]() { verifyDecapUniformHeaderCopy(); };
  verifyAcrossWarmBoots(setup, verify);
}

} // namespace facebook::fboss
