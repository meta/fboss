// Copyright (c) Meta Platforms, Inc. and affiliates.

#include <algorithm>
#include <chrono>
#include <future>
#include <map>
#include <stop_token>
#include <thread>

#include "fboss/agent/FbossError.h"
#include "fboss/agent/packet/PktFactory.h"
#include "fboss/agent/test/AgentHwTest.h"
#include "fboss/agent/test/EcmpSetupHelper.h"
#include "fboss/agent/test/TestUtils.h"
#include "fboss/agent/test/utils/AclTestUtils.h"
#include "fboss/agent/test/utils/ConfigUtils.h"
#include "fboss/agent/test/utils/MirrorTestUtils.h"

namespace facebook::fboss {

class AgentHwAclMirrorPolicerTest : public AgentHwTest {
 protected:
  inline static const std::string kErspanMirrorName{"ingress_erspan_policer"};
  inline static const std::string kPolicerLabel{"acl_export_budget"};

  explicit AgentHwAclMirrorPolicerTest(
      const std::string& mirrorName = kErspanMirrorName)
      : mirrorName_(mirrorName) {}

  static constexpr auto kRate = 256;
  static constexpr auto kBurst = 1024;
  static constexpr auto kChangedRate = 512;
  static constexpr auto kPermitUdpPort = 9001;
  static constexpr auto kDenyUdpPort = 9002;
  static constexpr auto kMeasurementSeconds = 6;
  const std::string mirrorName_;
  const std::string permitAcl_{"policer_permit"};
  const std::string denyAcl_{"policer_deny"};
  const folly::IPAddressV6 sourceIp_{"1001::10"};
  const folly::IPAddressV6 destinationIp_{"2001::10"};

  PortID port(const AgentEnsemble& ensemble, size_t index) const {
    return ensemble.masterLogicalInterfacePortIds().at(index);
  }

  std::vector<ProductionFeature> getProductionFeaturesVerified()
      const override {
    return {
        ProductionFeature::L3_FORWARDING,
        ProductionFeature::INGRESS_MIRRORING,
        ProductionFeature::MIRROR_SESSION_POLICER};
  }

  static void addPolicer(
      cfg::SwitchConfig& config,
      const std::string& label,
      int64_t rate) {
    cfg::Policer policer;
    policer.label() = label;
    policer.committedInformationRate() = rate;
    policer.committedBurstSize() = kBurst;
    config.policers()->push_back(policer);
  }

  static auto findMirror(auto& config, const std::string& name) {
    return std::ranges::find_if(*config.mirrors(), [&](const auto& mirror) {
      return *mirror.name() == name;
    });
  }

  cfg::SwitchConfig initialConfig(
      const AgentEnsemble& ensemble) const override {
    if (!ensemble.getSw()->getHwAsicTable()->isFeatureSupportedOnAllAsic(
            HwAsic::Feature::MIRROR_SESSION_POLICER)) {
      return AgentHwTest::initialConfig(ensemble);
    }
    auto config = utility::onePortPerInterfaceConfig(
        ensemble.getSw(), ensemble.masterLogicalPortIds(), true);
    addPolicer(config, kPolicerLabel, kRate);
    utility::addMirrorConfig<folly::IPAddressV4>(
        &config, ensemble, mirrorName_, false, utility::kDscpDefault, 2);
    auto& mirror = config.mirrors()->back();
    mirror.samplingRate() = 1;
    mirror.policerLabel() = kPolicerLabel;
    auto routerMac = *config.interfaces()->front().mac();
    for (auto permit : {true, false}) {
      cfg::AclEntry acl;
      acl.name() = permit ? permitAcl_ : denyAcl_;
      acl.actionType() =
          permit ? cfg::AclActionType::PERMIT : cfg::AclActionType::DENY;
      acl.dstMac() = routerMac;
      acl.dstIp() = destinationIp_.str() + "/128";
      acl.proto() = 17;
      acl.l4DstPort() = permit ? kPermitUdpPort : kDenyUdpPort;
      utility::addAclEntry(&config, acl, utility::kDefaultAclTable());
      utility::addAclMirrorAction(
          &config, *acl.name(), *acl.name() + "_counter", mirrorName_);
    }
    return config;
  }

  void resolveRoutes() {
    auto ensemble = getAgentEnsemble();
    utility::EcmpSetupTargetedPorts6 trafficHelper(getProgrammedState());
    boost::container::flat_set<PortDescriptor> trafficPort{
        PortDescriptor(port(*ensemble, 1))};
    applyNewState([&](const auto& state) {
      return trafficHelper.resolveNextHops(state, trafficPort);
    });
    auto updater = getSw()->getRouteUpdater();
    trafficHelper.programRoutes(&updater, trafficPort, {{destinationIp_, 128}});
    utility::EcmpSetupTargetedPorts4 mirrorHelper(getProgrammedState());
    boost::container::flat_set<PortDescriptor> collectorPort{
        PortDescriptor(port(*ensemble, 2))};
    applyNewState([&](const auto& state) {
      return mirrorHelper.resolveNextHops(state, collectorPort);
    });
    auto mirrorIp =
        utility::getMirrorTestParams<folly::IPAddressV4>().mirrorDestinationIp;
    mirrorHelper.programRoutes(&updater, collectorPort, {{mirrorIp, 32}});
  }

  void verifyProgramming() {
    WITH_RETRIES({
      const auto state = getProgrammedState();
      const auto config = getAgentEnsemble()->getCurrentConfig();
      ASSERT_EVENTUALLY_EQ(config.mirrors()->size(), 1);
      const auto configMirror = findMirror(config, mirrorName_);
      ASSERT_EVENTUALLY_TRUE(configMirror != config.mirrors()->end());
      const auto mirror = state->getMirrors()->getNodeIf(mirrorName_);
      ASSERT_EVENTUALLY_NE(mirror, nullptr);
      ASSERT_EVENTUALLY_TRUE(mirror->isResolved());
      const auto label = configMirror->policerLabel().to_optional();
      ASSERT_EVENTUALLY_EQ(mirror->getPolicerLabel(), label);
      if (label) {
        ASSERT_EVENTUALLY_NE(*label, mirrorName_);
        const auto definition = std::ranges::find_if(
            *config.policers(),
            [&](const auto& policer) { return *policer.label() == *label; });
        ASSERT_EVENTUALLY_TRUE(definition != config.policers()->end());
        const auto policer = state->getPolicers()->getNodeIf(*label);
        ASSERT_EVENTUALLY_NE(policer, nullptr);
        EXPECT_EVENTUALLY_EQ(policer->toThrift(), *definition);
      } else {
        EXPECT_EVENTUALLY_EQ(
            state->getPolicers()->getNodeIf(kPolicerLabel), nullptr);
      }
      auto scope = scopeResolver().scope(mirror);
      ASSERT_EVENTUALLY_FALSE(scope.switchIds().empty());
      for (auto switchId : scope.switchIds()) {
        auto client = getAgentEnsemble()->getHwAgentTestClient(switchId);
        EXPECT_EVENTUALLY_TRUE(
            client->sync_isMirrorProgrammed(mirror->toThrift()));
        for (const auto& acl : {permitAcl_, denyAcl_}) {
          EXPECT_EVENTUALLY_TRUE(
              client->sync_isAclEntryMirrored(acl, mirrorName_, true));
        }
      }
    });
  }

  void setRate(std::optional<int64_t> rate) {
    auto config = getAgentEnsemble()->getCurrentConfig();
    auto mirror = findMirror(config, mirrorName_);
    ASSERT_TRUE(mirror != config.mirrors()->end());
    config.policers()->clear();
    if (rate) {
      addPolicer(config, kPolicerLabel, *rate);
      mirror->policerLabel() = kPolicerLabel;
    } else {
      mirror->policerLabel().reset();
    }
    applyNewConfig(config);
    verifyProgramming();
  }

  void sendBatch(bool denyOnly) {
    auto routerMac =
        getMacForFirstInterfaceWithPortsForTesting(getProgrammedState());
    auto srcMac = utility::MacAddressGenerator().get(routerMac.u64HBO() + 1);
    for (auto udpPort : {kPermitUdpPort, kDenyUdpPort}) {
      if (denyOnly && udpPort == kPermitUdpPort) {
        continue;
      }
      auto packet = utility::makeUDPTxPacket(
          getSw(),
          getVlanIDForTx(),
          srcMac,
          routerMac,
          sourceIp_,
          destinationIp_,
          8000,
          udpPort,
          0,
          64,
          std::vector<uint8_t>(64, 0xff));
      if (!getSw()->sendPacketOutOfPortAsync(
              std::move(packet), port(*getAgentEnsemble(), 0))) {
        throw FbossError("Failed to send mirror policer traffic");
      }
    }
  }

  struct Counts {
    uint64_t exports;
    uint64_t forwarded;
    uint64_t permit;
    uint64_t deny;
  };

  Counts readCounts() {
    auto stats = getNextUpdatedPortStats(
        {port(*getAgentEnsemble(), 1), port(*getAgentEnsemble(), 2)});
    auto counters = utility::getAclInOutPacketsMap(
        getSw(), {permitAcl_ + "_counter", denyAcl_ + "_counter"});
    return {
        static_cast<uint64_t>(
            *stats.at(port(*getAgentEnsemble(), 2)).outUnicastPkts_()),
        static_cast<uint64_t>(
            *stats.at(port(*getAgentEnsemble(), 1)).outUnicastPkts_()),
        counters.at(permitAcl_ + "_counter"),
        counters.at(denyAcl_ + "_counter")};
  }

  void verifyTraffic(std::optional<int64_t> rate, bool denyOnly = false) {
    ASSERT_NO_FATAL_FAILURE(verifyProgramming());
    const auto config = getAgentEnsemble()->getCurrentConfig();
    const auto mirror = findMirror(config, mirrorName_);
    ASSERT_TRUE(mirror != config.mirrors()->end());
    const auto sampleRate = *mirror->samplingRate();
    ASSERT_GT(sampleRate, 0);

    const auto ingressPort = port(*getAgentEnsemble(), 0);
    const auto collectorPort = port(*getAgentEnsemble(), 2);
    const auto before = readCounts();
    const auto ingressBefore =
        *getLatestPortStats(ingressPort).inUnicastPkts_();
    ASSERT_GE(ingressBefore, 0);

    std::packaged_task<uint64_t(std::stop_token)> sendTraffic(
        [this, denyOnly](const std::stop_token& stop) {
          uint64_t batches = 0;
          while (!stop.stop_requested()) {
            sendBatch(denyOnly);
            ++batches;
          }
          return batches;
        });
    auto completedBatches = sendTraffic.get_future();
    const auto start = std::chrono::duration_cast<std::chrono::seconds>(
                           std::chrono::system_clock::now().time_since_epoch())
                           .count();
    std::jthread sender(std::move(sendTraffic));
    auto readSample = [&]() {
      if (completedBatches.wait_for(std::chrono::seconds(0)) ==
          std::future_status::ready) {
        completedBatches.get(); // Rethrow a producer failure before retrying.
      }
      return getLatestPortStats({ingressPort, collectorPort});
    };

    // Wait for enough offered traffic to consume the initial burst before
    // starting the steady-rate measurement.
    const auto activationPackets = rate ? 2 * kBurst * sampleRate : 0;
    std::map<PortID, HwPortStats> first;
    WITH_RETRIES_N(60, {
      first = readSample();
      ASSERT_EVENTUALLY_GT(*first.at(ingressPort).timestamp_(), start);
      ASSERT_EVENTUALLY_GT(*first.at(collectorPort).timestamp_(), start);
      ASSERT_EVENTUALLY_GT(
          *first.at(ingressPort).inUnicastPkts_() - ingressBefore,
          activationPackets);
      ASSERT_EVENTUALLY_GE(*first.at(collectorPort).outUnicastPkts_(), 0);
    });
    std::map<PortID, HwPortStats> last;
    WITH_RETRIES_N(60, {
      last = readSample();
      ASSERT_EVENTUALLY_GE(
          *last.at(ingressPort).timestamp_() -
              *first.at(ingressPort).timestamp_(),
          kMeasurementSeconds);
      ASSERT_EVENTUALLY_GE(
          *last.at(collectorPort).timestamp_() -
              *first.at(collectorPort).timestamp_(),
          kMeasurementSeconds);
    });
    sender.request_stop();
    sender.join();
    const auto batches = completedBatches.get();
    const auto permitCount = denyOnly ? 0 : batches;
    const auto sent = permitCount + batches;
    Counts after{};
    WITH_RETRIES({
      after = readCounts();
      ASSERT_EVENTUALLY_EQ(after.permit - before.permit, permitCount);
      ASSERT_EVENTUALLY_EQ(after.deny - before.deny, batches);
      ASSERT_EVENTUALLY_EQ(after.forwarded - before.forwarded, permitCount);
      if (!rate) {
        ASSERT_EVENTUALLY_EQ(after.exports - before.exports, sent);
      }
    });
    after = readCounts();
    ASSERT_EQ(after.permit - before.permit, permitCount);
    ASSERT_EQ(after.deny - before.deny, batches);
    ASSERT_EQ(after.forwarded - before.forwarded, permitCount);
    if (!rate) {
      const auto exports = after.exports - before.exports;
      XLOG(INFO) << "mirror policer removed: sent=" << sent
                 << " exports=" << exports;
      ASSERT_EQ(exports, sent);
      return;
    }

    const auto elapsedSeconds = *last.at(collectorPort).timestamp_() -
        *first.at(collectorPort).timestamp_();
    const auto exports = *last.at(collectorPort).outUnicastPkts_() -
        *first.at(collectorPort).outUnicastPkts_();
    const auto offered = *last.at(ingressPort).inUnicastPkts_() -
        *first.at(ingressPort).inUnicastPkts_();
    const auto sampledOffered = offered / sampleRate;
    // Hardware timestamps are truncated to seconds, so their difference
    // may overstate or understate the productive window by one second.
    const auto upper = kBurst + *rate * (elapsedSeconds + 1);
    const auto lower = *rate * (elapsedSeconds - 1) / 2;
    XLOG(INFO) << "mirror policer traffic: CIR=" << *rate << " CBS=" << kBurst
               << " sent=" << sent << " permit=" << after.permit - before.permit
               << " deny=" << after.deny - before.deny
               << " forwarded=" << after.forwarded - before.forwarded
               << " exports=" << exports << " offered=" << offered
               << " sampleRate=" << sampleRate
               << " sampledOffered=" << sampledOffered
               << " elapsedSeconds=" << elapsedSeconds << " lower=" << lower
               << " upper=" << upper;
    ASSERT_GT(sampledOffered, 2 * upper)
        << "Sampled ingress traffic did not overload the meter";
    EXPECT_GE(exports, lower) << "Sustained refill must export";
    EXPECT_LE(exports, upper) << "Exports exceeded the configured budgets";
  }

  void verifyChangedRateAndRemoval() {
    verifyAcrossWarmBoots(
        [this]() {
          resolveRoutes();
          setRate(kChangedRate);
        },
        [this]() {
          ASSERT_NO_FATAL_FAILURE(verifyTraffic(kChangedRate));
          setRate(kRate / 2);
          ASSERT_NO_FATAL_FAILURE(verifyTraffic(kRate / 2));
          setRate(std::nullopt);
          ASSERT_NO_FATAL_FAILURE(verifyTraffic(std::nullopt));
          setRate(kChangedRate);
          verifyTraffic(kChangedRate);
        });
  }
};

TEST_F(AgentHwAclMirrorPolicerTest, SharedAclRateAndRefill) {
  verifyAcrossWarmBoots(
      [this]() { resolveRoutes(); }, [this]() { verifyTraffic(kRate); });
}

TEST_F(AgentHwAclMirrorPolicerTest, DeniedAclRateAndRefill) {
  verifyAcrossWarmBoots(
      [this]() { resolveRoutes(); }, [this]() { verifyTraffic(kRate, true); });
}

TEST_F(AgentHwAclMirrorPolicerTest, ChangedRateAndRemoval) {
  verifyChangedRateAndRemoval();
}

class AgentHwAclMirrorSampledPolicerTest : public AgentHwAclMirrorPolicerTest {
 protected:
  cfg::SwitchConfig initialConfig(
      const AgentEnsemble& ensemble) const override {
    auto config = AgentHwAclMirrorPolicerTest::initialConfig(ensemble);
    if (config.mirrors()->empty()) {
      return config;
    }
    config.mirrors()->front().samplingRate() = 2;
    return config;
  }
};

TEST_F(AgentHwAclMirrorSampledPolicerTest, SharedSampledAclRateAndRefill) {
  verifyAcrossWarmBoots(
      [this]() { resolveRoutes(); }, [this]() { verifyTraffic(kRate); });
}

class AgentHwAclSflowMirrorPolicerTest : public AgentHwAclMirrorPolicerTest {
 protected:
  AgentHwAclSflowMirrorPolicerTest()
      : AgentHwAclMirrorPolicerTest("ingress_sflow_policer") {}

  std::vector<ProductionFeature> getProductionFeaturesVerified()
      const override {
    auto features =
        AgentHwAclMirrorPolicerTest::getProductionFeaturesVerified();
    features.push_back(ProductionFeature::SFLOWv4_SAMPLING);
    return features;
  }

  cfg::SwitchConfig initialConfig(
      const AgentEnsemble& ensemble) const override {
    auto config = AgentHwAclMirrorPolicerTest::initialConfig(ensemble);
    if (config.mirrors()->empty()) {
      return config;
    }
    cfg::SflowTunnel sflow;
    sflow.ip() = utility::getMirrorTestParams<folly::IPAddressV4>()
                     .mirrorDestinationIp.str();
    sflow.udpSrcPort() = 6545;
    sflow.udpDstPort() = 6343;
    cfg::MirrorTunnel tunnel;
    tunnel.sflowTunnel() = sflow;
    config.mirrors()->front().destination()->tunnel() = tunnel;
    return config;
  }
};

TEST_F(AgentHwAclSflowMirrorPolicerTest, SharedAclRateAndRefill) {
  verifyAcrossWarmBoots(
      [this]() { resolveRoutes(); }, [this]() { verifyTraffic(kRate); });
}

TEST_F(AgentHwAclSflowMirrorPolicerTest, DeniedAclRateAndRefill) {
  verifyAcrossWarmBoots(
      [this]() { resolveRoutes(); }, [this]() { verifyTraffic(kRate, true); });
}

TEST_F(AgentHwAclSflowMirrorPolicerTest, ChangedRateAndRemoval) {
  verifyChangedRateAndRemoval();
}

} // namespace facebook::fboss
