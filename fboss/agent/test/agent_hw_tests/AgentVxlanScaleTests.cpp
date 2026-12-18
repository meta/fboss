// Copyright (c) Meta Platforms, Inc. and affiliates.

// VXLAN scale tests (IPv6 only). Programming-only: each test programs
// overlay routes at scale and verifies the route counts, per-route next
// hop counts, and that every route has a distinct member combination in
// switch state. No traffic is injected and no counters are checked.
// A test that cannot program its target fails with the count of routes
// programmed before the failure, logged per batch.

#include "fboss/agent/AgentFeatures.h"
#include "fboss/agent/FibHelpers.h"
#include "fboss/agent/gen-cpp2/switch_config_types.h"
#include "fboss/agent/hw/test/ConfigFactory.h"
#include "fboss/agent/state/RouteNextHop.h"
#include "fboss/agent/test/AgentHwTest.h"
#include "fboss/agent/test/EcmpSetupHelper.h"
#include "fboss/agent/test/TestUtils.h"
#include "fboss/agent/test/utils/ConfigUtils.h"
#include "fboss/agent/test/utils/OlympicTestUtils.h"
#include "fboss/agent/test/utils/ScaleTestUtils.h"
#include "fboss/agent/test/utils/VxlanTestUtils.h"

#include <folly/Conv.h>
#include <folly/logging/xlog.h>

#include <algorithm>
#include <cstdint>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace facebook::fboss {

class AgentVxlanScaleTest : public AgentHwTest {
 protected:
  // One overlay VRF mapped 1:1 to one VNI on the tunnel. The
  // underlay stays in the default VRF.
  static inline const RouterID kOverlayVrf{1001};
  static constexpr uint32_t kVni{10001};
  static inline const std::string kTunnelId{"vxlantunnel0"};
  static inline const folly::IPAddressV6 kLocalVtep{"10::1"};
  static inline const folly::IPAddressV6 kRemoteVtep{"10::2"};

  static constexpr size_t kNumRoutes{4000};
  static constexpr size_t kNumTunnelNextHops{100};
  static constexpr size_t kBatchSize{250};

  // Overlay VRFs and the indexes of the logical ports in them
  using VrfPorts = std::map<RouterID, std::vector<size_t>>;

  // Inner traffic would ingress on port 4, outside the underlay
  // egress set, so its interface is in the overlay VRF.
  static inline const VrfPorts kEncapVrfPorts{{kOverlayVrf, {4}}};

  std::vector<ProductionFeature> getProductionFeaturesVerified()
      const override {
    return {ProductionFeature::VXLAN_ENCAP, ProductionFeature::MULTI_VRF};
  }

  void setCmdLineFlagOverrides() const override {
    AgentHwTest::setCmdLineFlagOverrides();
    // Managed VXLAN next hops resolve through next hop IDs.
    FLAGS_enable_nexthop_id_manager = true;
    FLAGS_resolve_nexthops_from_id = true;
    FLAGS_enable_hierarchical_ecmp = true;
    // Allow 100% ECMP resource usage, as other scale tests do: the
    // default 75% cap (3072 of 4096 groups) rejects the 3072nd group.
    FLAGS_ecmp_resource_percentage = 100;
  }

  cfg::SwitchConfig initialConfig(
      const AgentEnsemble& ensemble) const override {
    return vxlanConfig(ensemble, kLocalVtep, kRemoteVtep);
  }

  cfg::SwitchConfig interfaceConfig(const AgentEnsemble& ensemble) const {
    return utility::onePortPerInterfaceConfig(
        ensemble.getSw(), ensemble.masterLogicalPortIds(), true);
  }

  cfg::VxLanTunnel tunnelConfig(
      const cfg::SwitchConfig& cfg,
      const folly::IPAddressV6& localVtep,
      const folly::IPAddressV6& remoteVtep) const {
    auto tunnel = utility::makeVxlanTunnelConfig(
        kTunnelId,
        InterfaceID(cfg.interfaces()[0].intfID().value()),
        localVtep,
        remoteVtep,
        cfg::TunnelMode::UNIFORM,
        cfg::TunnelMode::UNIFORM,
        cfg::TunnelMode::UNIFORM,
        utility::VxlanTunnelDirection::EncapOnly);
    return tunnel;
  }

  cfg::SwitchConfig vxlanConfig(
      const AgentEnsemble& ensemble,
      const folly::IPAddressV6& localVtep,
      const folly::IPAddressV6& remoteVtep) const {
    auto cfg = interfaceConfig(ensemble);
    auto tunnel = tunnelConfig(cfg, localVtep, remoteVtep);
    cfg.vxlanTunnels() = {tunnel};
    // Decap DSCP UNIFORM copies through the PHB DSCP->TC map;
    // without a QoS map in config the SDK leaves the inner DSCP
    // unchanged.
    utility::addOlympicQosMaps(cfg, ensemble.getL3Asics());
    return cfg;
  }

  PortID logicalPort(size_t idx) const {
    return PortID(this->masterLogicalPortIds()[idx]);
  }

  // Add the VRFs with their VNIs and move the interfaces of the
  // ports into them. Done in cold boot setup only: the VRFs, VNIs
  // and bindings persist across warm boot. The default VRF to VNI
  // mapper is provided by the config model; only the overlay VRFs
  // used by the tests are added here.
  void bindVrfPorts(const VrfPorts& vrfPorts) {
    std::vector<VrfEntry> vrfs;
    for (const auto& [vrf, portIdxs] : vrfPorts) {
      if (!getProgrammedState()->getVrfs()->getNodeIf(vrf)) {
        auto& entry = vrfs.emplace_back();
        entry.vrfId() = vrf;
        entry.vni() = kVni;
      }
    }
    getSw()->addVrfs(vrfs);
    std::map<InterfaceID, RouterID> interfaceVrfs;
    for (const auto& [vrf, portIdxs] : vrfPorts) {
      for (auto idx : portIdxs) {
        auto port = logicalPort(idx);
        interfaceVrfs.emplace(
            getProgrammedState()->getInterfaceIDForPort(PortDescriptor(port)),
            vrf);
      }
    }
    getSw()->updateInterfaceVrfs(interfaceVrfs);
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

  // Explicit level 0 for underlay routes when hierarchical ECMP is
  // enabled, mirroring the explicit level 1 on overlay routes. The
  // explicit-0/unset distinction reaches the SAI layer, where an
  // unset level leaves the group on the SDK default.
  std::optional<int32_t> underlayLevel() const {
    return FLAGS_enable_hierarchical_ecmp ? std::optional<int32_t>(0)
                                          : std::nullopt;
  }

  // Overlay routes pass level 1 against the level 0 underlay, so
  // the VXLAN next hop resolves in the next level and keeps its
  // VTEP address and tunnel fields instead of flattening onto
  // the underlay. The level is passed through as given, so an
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

  // Remote VTEP addresses live under one covering underlay
  // prefix, so every tunnel next hop resolves through the same
  // underlay ECMP group. The underlay route comes first: the
  // SDK resolves the remote VTEP through it at next hop creation.
  folly::IPAddressV6 vtepAddress(size_t i) const {
    return folly::IPAddressV6(folly::to<std::string>("10::", 2 + i));
  }

  folly::IPAddressV6 overlayPrefix(size_t i) const {
    return folly::IPAddressV6(folly::to<std::string>("100::", 1 + i));
  }

  void programUnderlayCoveringRoute() {
    auto nhops = resolvedNhops(4);
    RouteNextHopSet nextHops;
    for (int idx : {0, 1}) {
      auto nhop = nhops.nhop(idx);
      nextHops.insert(plainNextHop(folly::IPAddress(nhop.ip), nhop.intf));
    }
    addBgpRoute(
        RouterID(0),
        folly::IPAddress(kUnderlayPrefix),
        64,
        nextHops,
        underlayLevel());
  }

  // Program overlay routes in batches of kBatchSize, one
  // program() per batch. On failure, log and record the count
  // programmed so far instead of programming further batches.
  size_t programOverlayRoutes(
      const std::vector<std::pair<folly::IPAddressV6, RouteNextHopSet>>& plans,
      const std::string& testName) {
    size_t programmed = 0;
    auto routeUpdater = getSw()->getRouteUpdater();
    for (size_t begin = 0; begin < plans.size(); begin += kBatchSize) {
      size_t end = std::min(plans.size(), begin + kBatchSize);
      for (size_t i = begin; i < end; ++i) {
        routeUpdater.addRoute(
            kOverlayVrf,
            folly::IPAddress(plans[i].first),
            128,
            ClientID::BGPD,
            RouteNextHopEntry(plans[i].second, AdminDistance::EBGP),
            std::nullopt,
            std::optional<int32_t>(1));
      }
      try {
        routeUpdater.program();
      } catch (const std::exception& e) {
        XLOG(ERR) << testName << " failed programming overlay routes after "
                  << programmed << " of " << plans.size()
                  << " routes: " << e.what();
        ADD_FAILURE() << testName << " programmed " << programmed << " of "
                      << plans.size()
                      << " overlay routes before failure: " << e.what();
        return programmed;
      }
      programmed = end;
      XLOG(INFO) << testName << ": programmed " << programmed << " of "
                 << plans.size() << " overlay routes";
    }
    return programmed;
  }

  void setupScaleTest(
      size_t membersPerGroup,
      size_t numNexthops,
      const std::string& testName) {
    bindVrfPorts(kEncapVrfPorts);
    programUnderlayCoveringRoute();
    // Every tunnel next hop uses the first underlay neighbor's
    // interface, as in the underlay re-resolution setup: the
    // VTEP resolves through the covering underlay route.
    auto nhops = resolvedNhops(1);
    InterfaceID underlayIntf = nhops.nhop(0).intf;
    auto mac = stationMac();
    std::vector<ResolvedNextHop> pool;
    pool.reserve(numNexthops);
    for (size_t i = 0; i < numNexthops; ++i) {
      pool.push_back(vxlanNextHop(vtepAddress(i), underlayIntf, mac, kVni));
    }
    std::vector<std::pair<folly::IPAddressV6, RouteNextHopSet>> plans;
    plans.reserve(kNumRoutes);
    for (size_t i = 0; i < kNumRoutes; ++i) {
      const auto indexes =
          utility::combinationAtRank(i, membersPerGroup, numNexthops);
      std::vector<ResolvedNextHop> members;
      members.reserve(membersPerGroup);
      for (size_t idx : indexes) {
        members.push_back(pool[idx]);
      }
      RouteNextHopSet nextHops(members.begin(), members.end());
      plans.emplace_back(overlayPrefix(i), std::move(nextHops));
    }
    size_t programmed = programOverlayRoutes(plans, testName);
    XLOG(INFO) << testName << ": setup programmed " << programmed << " of "
               << plans.size() << " overlay routes";
  }

  void verifyScaleTest(
      size_t numRoutes,
      size_t membersPerGroup,
      size_t numNexthops,
      const std::string& testName) {
    auto state = getProgrammedState();
    size_t present = 0;
    size_t wrongSize = 0;
    for (size_t i = 0; i < numRoutes; ++i) {
      auto prefix = overlayPrefix(i);
      auto route = findRoute<folly::IPAddressV6>(
          kOverlayVrf,
          folly::CIDRNetwork{folly::IPAddress(prefix), 128},
          state);
      if (!route) {
        continue;
      }
      ++present;
      if (getNextHops(state, route->getForwardInfo()).size() !=
          membersPerGroup) {
        ++wrongSize;
      }
    }
    std::set<std::vector<size_t>> memberSets;
    for (size_t i = 0; i < numRoutes; ++i) {
      memberSets.insert(
          utility::combinationAtRank(i, membersPerGroup, numNexthops));
    }
    XLOG(INFO) << testName << ": " << present << " of " << numRoutes
               << " overlay routes present, " << wrongSize
               << " with an unexpected next hop count, expected "
               << numRoutes * membersPerGroup
               << " distinct group/member pairs in " << memberSets.size()
               << " distinct member sets";
    EXPECT_EQ(present, numRoutes) << testName << " overlay routes present";
    EXPECT_EQ(wrongSize, 0)
        << testName << " routes with an unexpected next hop count";
    EXPECT_EQ(memberSets.size(), numRoutes)
        << testName << " distinct member sets";
  }

 private:
  static inline const folly::IPAddressV6 kUnderlayPrefix{"10::"};
};

// One overlay route per tunnel next hop: 4000 routes, each with
// a single tunnel next hop to a distinct remote VTEP.
TEST_F(AgentVxlanScaleTest, tunnelNextHopScaleTest) {
  auto setup = [this]() {
    setupScaleTest(1, kNumRoutes, "tunnelNextHopScaleTest");
  };
  auto verify = [this]() {
    verifyScaleTest(kNumRoutes, 1, kNumRoutes, "tunnelNextHopScaleTest");
  };
  verifyAcrossWarmBoots(setup, verify);
}

// 4000 overlay ECMP groups, each with a distinct 2-member
// combination drawn from a pool of 100 tunnel next hops.
TEST_F(AgentVxlanScaleTest, overlayEcmpGroupsScaleTest) {
  auto setup = [this]() {
    setupScaleTest(2, kNumTunnelNextHops, "overlayEcmpGroupsScaleTest");
  };
  auto verify = [this]() {
    verifyScaleTest(
        kNumRoutes, 2, kNumTunnelNextHops, "overlayEcmpGroupsScaleTest");
  };
  verifyAcrossWarmBoots(setup, verify);
}

// 4000 overlay ECMP groups with 6 members each, 24,000 distinct
// group/member pairs from distinct 6-member combinations drawn
// from a pool of 100 tunnel next hops.
TEST_F(AgentVxlanScaleTest, overlayEcmpMembersScaleTest) {
  auto setup = [this]() {
    setupScaleTest(6, kNumTunnelNextHops, "overlayEcmpMembersScaleTest");
  };
  auto verify = [this]() {
    verifyScaleTest(
        kNumRoutes, 6, kNumTunnelNextHops, "overlayEcmpMembersScaleTest");
  };
  verifyAcrossWarmBoots(setup, verify);
}

// VRF-to-VNI scale: 1000 overlay VRFs share the one tunnel, one
// VNI each. Every VRF-to-VNI mapping programs an encap and a
// decap tunnel mapper, so the SAI replayer log should show 1000
// new create_tunnel_map calls per direction on top of the
// config-model default mapping.
TEST_F(AgentVxlanScaleTest, vrfToVniScaleTest) {
  static constexpr size_t kNumScaleVrfs{1000};
  auto setup = [this]() {
    std::vector<VrfEntry> vrfs;
    for (size_t i = 0; i < kNumScaleVrfs; ++i) {
      auto vrf = RouterID(2000 + i);
      if (!getProgrammedState()->getVrfs()->getNodeIf(vrf)) {
        auto& entry = vrfs.emplace_back();
        entry.vrfId() = vrf;
        entry.vni() = static_cast<int32_t>(20001 + i);
      }
    }
    getSw()->addVrfs(vrfs);
    XLOG(INFO) << "vrfToVniScaleTest: added " << vrfs.size() << " VRFs";
  };
  auto verify = [this]() {
    auto tunnel = getProgrammedState()->getVxlanTunnels()->getNodeIf(kTunnelId);
    ASSERT_NE(tunnel, nullptr);
    auto vrf2Vni = tunnel->getVrf2Vni();
    ASSERT_TRUE(vrf2Vni.has_value());
    XLOG(INFO) << "vrfToVniScaleTest: " << vrf2Vni->size()
               << " VRF-to-VNI mappings on the tunnel";
    // The config model already maps the default VRF.
    EXPECT_EQ(vrf2Vni->size(), 1 + kNumScaleVrfs);
  };
  verifyAcrossWarmBoots(setup, verify);
}

} // namespace facebook::fboss
