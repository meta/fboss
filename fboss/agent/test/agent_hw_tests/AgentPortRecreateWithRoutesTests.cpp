// Copyright (c) Meta Platforms, Inc. and affiliates.

#include <gflags/gflags.h>
#include <gtest/gtest.h>
#include <thrift/lib/cpp/util/EnumUtils.h>
#include <map>

#include "fboss/agent/hw/test/HwTestPortUtils.h"
#include "fboss/agent/test/AgentHwTest.h"
#include "fboss/agent/test/EcmpSetupHelper.h"
#include "fboss/agent/test/utils/ConfigUtils.h"
#include "fboss/agent/test/utils/RouteTestUtils.h"
#include "fboss/lib/CommonUtils.h"

DECLARE_bool(disable_link_toggler);

namespace facebook::fboss {

// Changes the speed of a port that has a resolved neighbor and a route through
// its interface. The new profile changes create-only port attributes, so the
// agent re-creates the port while the neighbor and route still use its RIF;
// the route and the neighbor must still be programmed afterwards.
class AgentPortRecreateWithRoutesTest : public AgentHwTest {
 protected:
  static constexpr auto kTargetProfile =
      cfg::PortProfileID::PROFILE_400G_4_PAM4_RS544X2N_OPTICAL;

  std::vector<ProductionFeature> getProductionFeaturesVerified()
      const override {
    return {ProductionFeature::L3_FORWARDING};
  }

  // LinkStateToggler sets zeroPreemphasis on every port, so a re-created port
  // gets a serdes with all TX taps at 0, which Qumran4D's SDK rejects
  // (INVALID PARAMETER). AgentPortProfileTest disables it for the same reason.
  void setCmdLineFlagOverrides() const override {
    AgentHwTest::setCmdLineFlagOverrides();
    FLAGS_disable_link_toggler = true;
  }

  void overrideTestEnsembleInitInfo(
      TestEnsembleInitInfo& initInfo) const override {
    initInfo.overrideTransceiverInfo =
        utility::getTransceiverInfo(kTargetProfile);
  }

  // First interface port that supports kTargetProfile and is not on it in the
  // initial config. Uses the initial config rather than the programmed state
  // so that warm boot picks the same port that cold boot moved.
  std::optional<PortID> findTestPort() const {
    const auto* platformMapping = getAgentEnsemble()->getPlatformMapping();
    const auto& platformPorts = platformMapping->getPlatformPorts();
    auto config = initialConfig(*getAgentEnsemble());
    std::map<PortID, cfg::PortProfileID> initialProfiles;
    for (const auto& portCfg : *config.ports()) {
      initialProfiles[PortID(*portCfg.logicalID())] = *portCfg.profileID();
    }
    for (auto portId : masterLogicalInterfacePortIds()) {
      auto iter = platformPorts.find(portId);
      if (iter == platformPorts.end() ||
          !iter->second.supportedProfiles()->contains(kTargetProfile) ||
          !platformMapping->getPortProfileConfig(
              PlatformPortProfileConfigMatcher(kTargetProfile, portId))) {
        continue;
      }
      auto profile = initialProfiles.find(portId);
      if (profile != initialProfiles.end() &&
          profile->second != kTargetProfile) {
        return portId;
      }
    }
    return std::nullopt;
  }

  RoutePrefixV6 testPrefix() const {
    return RoutePrefixV6{folly::IPAddressV6("2401:db00:e112::"), 64};
  }
};

TEST_F(AgentPortRecreateWithRoutesTest, speedChangeKeepsRouteAndNeighbor) {
  auto testPort = findTestPort();
  if (!testPort) {
    GTEST_SKIP() << "No interface port can move to "
                 << apache::thrift::util::enumNameSafe(kTargetProfile);
  }
  auto portDesc = PortDescriptor(*testPort);

  auto setup = [&]() {
    utility::EcmpSetupTargetedPorts6 ecmpHelper(getProgrammedState());
    applyNewState([&](const std::shared_ptr<SwitchState>& in) {
      return ecmpHelper.resolveNextHops(in, {portDesc});
    });
    auto wrapper = getSw()->getRouteUpdater();
    ecmpHelper.programRoutes(&wrapper, {portDesc}, {testPrefix()});

    auto config = initialConfig(*getAgentEnsemble());
    utility::configurePortProfile(
        getAgentEnsemble()->getPlatformMapping(),
        getAgentEnsemble()->supportsAddRemovePort(),
        config,
        kTargetProfile,
        utility::getAllPortsInGroup(
            getAgentEnsemble()->getPlatformMapping(), *testPort),
        *testPort);
    applyNewConfig(config);

    // Where the port re-create also removes its RIF (Qumran4D), the link
    // bounces asynchronously after applyNewConfig returns, and the down drops
    // the neighbor's next hop. Wait for that DOWN there, so the pre-bounce UP
    // is not mistaken for recovery. Other ASICs, XGS included, need not expose
    // a DOWN to the sw agent at all, so only the final state is checked there.
    const auto switchId =
        getAgentEnsemble()->scopeResolver().scope(*testPort).switchId();
    const auto* asic = getSw()->getHwAsicTable()->getHwAsic(switchId);
    if (asic->isSupported(
            HwAsic::Feature::PORT_RECREATE_REQUIRES_RIF_REMOVAL)) {
      WITH_RETRIES_N_TIMED(1000, std::chrono::milliseconds(10), {
        auto port = getProgrammedState()->getPorts()->getNodeIf(*testPort);
        EXPECT_EVENTUALLY_TRUE(port && !port->isUp());
      });
    }
    WITH_RETRIES({
      auto port = getProgrammedState()->getPorts()->getNodeIf(*testPort);
      EXPECT_EVENTUALLY_TRUE(port && port->isUp());
    });
    // Agent HW tests disable the neighbor updater. Re-resolve the next hop
    // as production would after link recovery, before saving warm boot state.
    applyNewState([&](const std::shared_ptr<SwitchState>& in) {
      return ecmpHelper.unresolveNextHops(in, {portDesc});
    });
    applyNewState([&](const std::shared_ptr<SwitchState>& in) {
      return ecmpHelper.resolveNextHops(in, {portDesc});
    });
  };

  auto verify = [&]() {
    auto port = getProgrammedState()->getPorts()->getNodeIf(*testPort);
    ASSERT_NE(port, nullptr);
    EXPECT_EQ(port->getProfileID(), kTargetProfile);

    utility::EcmpSetupTargetedPorts6 ecmpHelper(getProgrammedState());
    auto nhop = ecmpHelper.nhop(portDesc);
    auto intf = getProgrammedState()->getInterfaces()->getNodeIf(nhop.intf);
    ASSERT_NE(intf, nullptr);
    auto entry = intf->getNdpTable()->getNodeIf(nhop.ip.str());
    ASSERT_NE(entry, nullptr);
    EXPECT_FALSE(entry->isPending());

    EXPECT_TRUE(
        utility::isRouteToNexthop(
            testPrefix().network(),
            testPrefix().mask(),
            nhop.ip,
            *getAgentEnsemble()));
  };

  verifyAcrossWarmBoots(setup, verify);
}

} // namespace facebook::fboss
