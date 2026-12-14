// Copyright (c) Meta Platforms, Inc. and affiliates.

#include "fboss/agent/hw/gen-cpp2/hardware_stats_types.h"
#include "fboss/agent/hw/switch_asics/HwAsic.h"
#include "fboss/agent/test/link_tests/AgentEnsembleLinkTest.h"

#include <thrift/lib/cpp/util/EnumUtils.h>

#include <algorithm>
#include <chrono>
#include <set>
#include <thread>

using namespace facebook::fboss;

namespace {
constexpr auto kLlrConfigName = "llr";
// How long the first end of each link is enabled before its partner is.
constexpr auto kSecondEndDelay = std::chrono::seconds(30);

template <typename OptionalStat>
int64_t delta(OptionalStat before, OptionalStat after) {
  return after.value_or(0) - before.value_or(0);
}
} // namespace

// UEC Link Layer Retry (UE Spec 1.0.2 section 5.1) between cabled ports.
class AgentEnsembleLlrLinkTest : public AgentEnsembleLinkTest {
 private:
  std::vector<link_test_production_features::LinkTestProductionFeature>
  getProductionFeatures() const override {
    return {
        link_test_production_features::LinkTestProductionFeature::L2_LINK_TEST,
        link_test_production_features::LinkTestProductionFeature::
            LINK_LAYER_RETRANSMISSION};
  }

  // The production COOP profile for TU1 400G.
  static cfg::LlrConfig llrProfile() {
    cfg::LlrConfig llr;
    llr.outstandingFramesMax() = 1654;
    llr.outstandingBytesMax() = 105800;
    llr.replayTimerMax() = 5000;
    llr.dataAgeTimeout() = 524288;
    llr.reInitOnFlush() = true;
    return llr;
  }

  static std::vector<PortID> getLlrPorts(const cfg::SwitchConfig& config) {
    std::vector<PortID> ports;
    for (const auto& port : *config.ports()) {
      if (*port.portType() == cfg::PortType::INTERFACE_PORT &&
          !port.expectedLLDPValues()->empty()) {
        ports.emplace_back(*port.logicalID());
      }
    }
    return ports;
  }

  std::set<PortID> getSecondEnds() const {
    std::set<PortID> secondEnds;
    for (const auto& [firstEnd, secondEnd] : getConnectedPairs()) {
      secondEnds.insert(secondEnd);
    }
    return secondEnds;
  }

  void applyLlrPortConfig(
      cfg::SwitchConfig& config,
      const std::vector<PortID>& llrPorts,
      const std::set<PortID>& disabledPorts) {
    for (auto& port : *config.ports()) {
      const PortID portId(*port.logicalID());
      if (std::find(llrPorts.begin(), llrPorts.end(), portId) ==
          llrPorts.end()) {
        continue;
      }
      port.llrConfigName() = kLlrConfigName;
      port.state() = disabledPorts.contains(portId) ? cfg::PortState::DISABLED
                                                    : cfg::PortState::ENABLED;
    }
    applyNewConfig(config);
  }

 protected:
  void SetUp() override {
    AgentEnsembleLinkTest::SetUp();
    if (!IsSkipped() &&
        !getSw()->getHwAsicTable()->isFeatureSupportedOnAllAsic(
            HwAsic::Feature::LINK_LAYER_RETRANSMISSION)) {
      GTEST_SKIP() << "LINK_LAYER_RETRANSMISSION is not supported on this ASIC";
    }
  }

  // LLR can only be bound to a port that is admin disabled, so the ports are
  // disabled first. The two ends of each link are then enabled one after the
  // other rather than together.
  void bindLlrOnCabledPorts() {
    const auto secondEnds = getSecondEnds();
    auto config = getSw()->getConfig();
    const auto llrPorts = getLlrPorts(config);
    for (const auto& port : llrPorts) {
      setPortStatus(port, false);
    }
    ASSERT_NO_THROW(waitForLinkStatus(llrPorts, false));

    config.llrConfigs() = {{kLlrConfigName, llrProfile()}};
    applyLlrPortConfig(config, llrPorts, secondEnds);
    std::this_thread::sleep_for(kSecondEndDelay);
    applyLlrPortConfig(config, llrPorts, {});
    ASSERT_NO_THROW(waitForAllCabledPorts(true));
  }

  void waitForLlrAdvance(const std::vector<PortID>& ports) {
    WITH_RETRIES({
      auto portStats = getPortStats(ports);
      for (const auto& port : ports) {
        const auto& stats = portStats.at(port);
        auto txStatus = stats.llrTxStatus_().value_or(LlrTxStatus::OFF);
        auto rxStatus = stats.llrRxStatus_().value_or(LlrRxStatus::OFF);
        EXPECT_EVENTUALLY_EQ(txStatus, LlrTxStatus::ADVANCE)
            << "port " << port
            << " tx=" << apache::thrift::util::enumNameSafe(txStatus);
        EXPECT_EVENTUALLY_EQ(rxStatus, LlrRxStatus::SEND_ACKS)
            << "port " << port
            << " rx=" << apache::thrift::util::enumNameSafe(rxStatus);
      }
    });
  }
};

TEST_F(AgentEnsembleLlrLinkTest, llrUpOnCabledPorts) {
  addVerifiedProductionFeatures(
      {link_test_production_features::LinkTestProductionFeature::
           LINK_LAYER_RETRANSMISSION});
  addTestedPorts(getCabledPorts());
  verifyAcrossWarmBoots(
      [this]() { bindLlrOnCabledPorts(); },
      [this]() { waitForLlrAdvance(getCabledPorts()); });
}

class AgentEnsembleLlrTrafficTest : public AgentEnsembleLlrLinkTest {
 protected:
  cfg::SwitchConfig initialConfig(const AgentEnsemble& ensemble) override {
    setupTtl0ForwardingEnable();
    return AgentEnsembleLinkTest::initialConfig(ensemble);
  }
};

// Data traffic over LLR ports is sent LLR-eligible, and a clean link carries it
// without replays or sequence gaps.
TEST_F(AgentEnsembleLlrTrafficTest, llrTraffic) {
  addVerifiedProductionFeatures(
      {link_test_production_features::LinkTestProductionFeature::
           LINK_LAYER_RETRANSMISSION,
       link_test_production_features::LinkTestProductionFeature::
           TRAFFIC_FORWARDING});
  const auto ports = getCabledPorts();
  addTestedPorts(ports);
  auto setup = [this]() {
    bindLlrOnCabledPorts();
    createL3DataplaneFlood();
  };
  auto verify = [this, &ports]() {
    waitForLlrAdvance(ports);
    const auto before = getPortStats(ports);
    WITH_RETRIES({
      auto after = getPortStats(ports);
      int64_t totalTx = 0;
      for (const auto& port : ports) {
        const auto& b = before.at(port);
        const auto& a = after.at(port);
        const auto tx = *a.outUnicastPkts_() - *b.outUnicastPkts_();
        totalTx += tx;
        if (tx == 0) {
          continue;
        }
        EXPECT_EVENTUALLY_GT(
            delta(b.llrTxEligiblePkts_(), a.llrTxEligiblePkts_()), 0)
            << "port " << port;
      }
      EXPECT_EVENTUALLY_GT(totalTx, 0);
    });
    const auto after = getPortStats(ports);
    for (const auto& port : ports) {
      const auto& b = before.at(port);
      const auto& a = after.at(port);
      EXPECT_EQ(delta(b.llrTxNackReplayEvent_(), a.llrTxNackReplayEvent_()), 0)
          << "port " << port;
      EXPECT_EQ(
          delta(b.llrTxTimerReplayEvent_(), a.llrTxTimerReplayEvent_()), 0)
          << "port " << port;
      EXPECT_EQ(delta(b.llrRxMissingSeq_(), a.llrRxMissingSeq_()), 0)
          << "port " << port;
    }
  };
  verifyAcrossWarmBoots(setup, verify);
}

// LLR re-arms when a link comes back up, so both ends return to ADVANCE after
// one end of each link is admin flapped (CS00012475411).
TEST_F(AgentEnsembleLlrLinkTest, llrRearmAfterLinkFlap) {
  addVerifiedProductionFeatures(
      {link_test_production_features::LinkTestProductionFeature::
           LINK_LAYER_RETRANSMISSION});
  const auto ports = getCabledPorts();
  addTestedPorts(ports);
  auto verify = [this, &ports]() {
    waitForLlrAdvance(ports);
    std::vector<PortID> flappedPorts;
    for (const auto& [firstEnd, secondEnd] : getConnectedPairs()) {
      flappedPorts.push_back(firstEnd);
    }
    for (const auto& port : flappedPorts) {
      setPortStatus(port, false);
    }
    ASSERT_NO_THROW(waitForAllCabledPorts(false));
    for (const auto& port : flappedPorts) {
      setPortStatus(port, true);
    }
    ASSERT_NO_THROW(waitForAllCabledPorts(true));
    waitForLlrAdvance(ports);
  };
  verifyAcrossWarmBoots([this]() { bindLlrOnCabledPorts(); }, verify);
}
