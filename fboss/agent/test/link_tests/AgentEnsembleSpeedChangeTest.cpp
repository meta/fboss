// (c) Meta Platforms, Inc. and affiliates. Confidential and proprietary.

#include <fmt/format.h>
#include <folly/String.h>
#include <gtest/gtest.h>
#include <algorithm>
#include "fboss/agent/AgentConfig.h"
#include "fboss/agent/hw/test/ConfigFactory.h"
#include "fboss/agent/test/link_tests/AgentEnsembleLinkTest.h"
#include "fboss/agent/test/link_tests/LinkTestUtils.h"
#include "fboss/agent/test/utils/PortTestUtils.h"
#include "fboss/lib/CommonFileUtils.h"
#include "fboss/lib/CommonUtils.h"
#include "fboss/lib/config/PlatformConfigUtils.h"
#include "fboss/lib/thrift_service_client/ThriftServiceClient.h"

using namespace ::testing;
using namespace facebook::fboss;

namespace {
std::string profileNames(const std::vector<cfg::PortProfileID>& profiles) {
  std::vector<std::string> names;
  names.reserve(profiles.size());
  for (auto profile : profiles) {
    names.push_back(apache::thrift::util::enumNameSafe(profile));
  }
  return folly::join(",", names);
}
} // namespace

struct SpeedAndProfile {
  cfg::PortSpeed speed;
  cfg::PortProfileID profileID;
  SpeedAndProfile(cfg::PortSpeed _speed, cfg::PortProfileID _profileID)
      : speed(_speed), profileID(_profileID) {}
};

class AgentEnsembleSpeedChangeTest : public AgentEnsembleLinkTest {
 private:
  std::vector<link_test_production_features::LinkTestProductionFeature>
  getProductionFeatures() const override {
    return {
        link_test_production_features::LinkTestProductionFeature::L2_LINK_TEST};
  }

 public:
  void TearDown() override;
  void preInitSetup() override;
  cfg::SwitchConfig initialConfig(const AgentEnsemble& ensemble) override;

 protected:
  // Query Qsfp service for the to_speed profiles that the optics of each port
  // currently at from_speed support.
  std::map<PortID, std::vector<cfg::PortProfileID>> getSupportedOpticalProfiles(
      const cfg::SwitchConfig& cfg,
      cfg::PortSpeed fromSpeed,
      cfg::PortSpeed toSpeed) {
    std::map<std::string, std::vector<cfg::PortProfileID>> supportedProfiles;
    auto qsfpServiceClient = utils::createQsfpServiceClient();
    qsfpServiceClient->sync_getAllPortSupportedProfiles(
        supportedProfiles, true /* checkOptics */);

    std::vector<cfg::Port> ports;
    std::unordered_map<PortID, TransceiverID> portToTcvrMap;
    std::vector<int32_t> transceiverIds;
    // Get all transceiverIDs for the ports
    for (const auto& port : *cfg.ports()) {
      if (*port.state() == cfg::PortState::DISABLED) {
        continue;
      }
      PortID portID = PortID(*port.logicalID());
      if (!utility::hasTransceiver(
              getSw()->getPlatformMapping()->getPlatformPort(portID),
              getSw()->getPlatformMapping()->getChips())) {
        continue;
      }
      ports.push_back(port);
      auto tcvrId =
          getSw()->getPlatformMapping()->getTransceiverIdFromSwPort(portID);
      portToTcvrMap.emplace(portID, tcvrId);
      transceiverIds.push_back(tcvrId);
    }

    auto transceiverInfos = utility::waitForTransceiverInfo(transceiverIds);
    std::map<PortID, std::vector<cfg::PortProfileID>> supportedToSpeedProfiles;
    for (const auto& port : ports) {
      CHECK(port.name().has_value());
      PortID portID = PortID(*port.logicalID());
      auto tcvrId = portToTcvrMap.at(portID);
      auto tcvrInfo = transceiverInfos.find(tcvrId);
      if (tcvrInfo != transceiverInfos.end()) {
        auto tcvrState = *tcvrInfo->second.tcvrState();
        if (TransmitterTechnology::OPTICAL ==
            tcvrState.cable().value_or({}).transmitterTech()) {
          // We only have a prod use case for changing speed on optical ports.
          if (*port.speed() == fromSpeed &&
              supportedProfiles.find(*port.name()) != supportedProfiles.end()) {
            for (const auto& profile : supportedProfiles.at(*port.name())) {
              if (utility::getSpeed(profile) == toSpeed) {
                supportedToSpeedProfiles[portID].push_back(profile);
              }
            }
          }
        }
      }
    }
    return supportedToSpeedProfiles;
  }

  // A cabled pair is eligible only if both ends support a common to_speed
  // profile
  std::map<int, cfg::PortProfileID> getEligibleOpticalPortsAndProfile(
      const cfg::SwitchConfig& cfg,
      cfg::PortSpeed fromSpeed,
      cfg::PortSpeed toSpeed,
      const std::set<std::pair<PortID, PortID>>& connectedPairs) {
    const auto supportedProfiles =
        getSupportedOpticalProfiles(cfg, fromSpeed, toSpeed);
    auto profilesFor = [&](PortID port) {
      auto it = supportedProfiles.find(port);
      return it == supportedProfiles.end() ? std::vector<cfg::PortProfileID>{}
                                           : it->second;
    };

    std::map<int, cfg::PortProfileID> eligiblePortsAndProfile;
    for (const auto& [portA, portB] : connectedPairs) {
      const auto profilesA = profilesFor(portA);
      const auto profilesB = profilesFor(portB);
      if (profilesA.empty() && profilesB.empty()) {
        continue;
      }
      auto common = std::find_first_of(
          profilesA.begin(),
          profilesA.end(),
          profilesB.begin(),
          profilesB.end());
      if (common == profilesA.end()) {
        XLOG(WARN) << fmt::format(
            "Not changing speed on {} <-> {}: no common {} profile ({} supports [{}], {} supports [{}])",
            getPortName(portA),
            getPortName(portB),
            apache::thrift::util::enumName(toSpeed),
            getPortName(portA),
            profileNames(profilesA),
            getPortName(portB),
            profileNames(profilesB));
        continue;
      }
      eligiblePortsAndProfile.emplace(static_cast<int>(portA), *common);
      eligiblePortsAndProfile.emplace(static_cast<int>(portB), *common);
    }
    return eligiblePortsAndProfile;
  }

  cfg::SwitchConfig createSpeedChangeConfig(
      cfg::PortSpeed fromSpeed,
      cfg::PortSpeed toSpeed) {
    cfg::AgentConfig testConfig = getSw()->getAgentConfig();
    auto swConfig = *testConfig.sw();
    const auto connectedPairs = getConnectedPairs();

    auto eligilePortsAndProfile = getEligibleOpticalPortsAndProfile(
        swConfig, fromSpeed, toSpeed, connectedPairs);
    CHECK(!eligilePortsAndProfile.empty())
        << "No cabled optical port pairs support a speed change from "
        << apache::thrift::util::enumName(fromSpeed) << " to "
        << apache::thrift::util::enumName(toSpeed) << " on both ends";

    for (const auto& [portId, _] : eligilePortsAndProfile) {
      addTestedPort(PortID(portId));
    }

    for (auto& port : *swConfig.ports()) {
      auto iter = eligilePortsAndProfile.find(*port.logicalID());
      if (iter != eligilePortsAndProfile.end()) {
        auto desiredProfileId = iter->second;
        XLOG(INFO) << fmt::format(
            "Changing speed and profile on port {:s} from speed={:s},profile={:s} to speed={:s},profile={:s}",
            port.name().ensure(),
            apache::thrift::util::enumName(*port.speed()),
            apache::thrift::util::enumName(*port.profileID()),
            apache::thrift::util::enumName(utility::getSpeed(desiredProfileId)),
            apache::thrift::util::enumName(desiredProfileId));
        PortID portID = PortID(*port.logicalID());
        utility::configurePortProfile(
            getAgentEnsemble()->getPlatformMapping(),
            getAgentEnsemble()->getSw()->getPlatformSupportsAddRemovePort(),
            swConfig,
            desiredProfileId,
            utility::getAllPortsInGroup(getSw()->getPlatformMapping(), portID),
            portID);
      }
    }

    return swConfig;
  }

  void runSpeedChangeTest(cfg::PortSpeed fromSpeed, cfg::PortSpeed toSpeed) {
    addVerifiedProductionFeatures(
        {link_test_production_features::LinkTestProductionFeature::
             SPEED_CHANGE});
    auto setup = [this, fromSpeed, toSpeed]() {
      auto newConfig = createSpeedChangeConfig(fromSpeed, toSpeed);

      // Apply the new config. Call ApplyNewConfig so warmboot file is also
      // updated
      applyNewConfig(newConfig);

      // The speed change can subsume (disable) or add ports, so the cabled port
      // set captured during SetUp() from the original config is now stale.
      // Recompute it from the applied config before we wait on links or program
      // traffic, otherwise downstream helpers look up ports that no longer
      // exist in the SwitchState.
      reinitializeCabledPorts();

      EXPECT_NO_THROW(waitForAllCabledPorts(true, 60, 5s););
      createL3DataplaneFlood();
    };
    auto verify = [this]() {
      /*
       * Verify the following on all cabled ports
       * 1. Link comes up at secondary speeds
       * 2. LLDP neighbor is discovered
       * 3. Assert no in discards
       */
      EXPECT_NO_THROW(waitForAllCabledPorts(true));
      checkWithRetry(
          [this]() { return sendAndCheckReachabilityOnAllCabledPorts(); });
      // Assert no traffic loss and no ecmp shrink. If ports flap
      // these conditions will not be true
      assertNoInDiscards();

      if (getSw()->getBootType() == BootType::COLD_BOOT) {
        auto ecmpSizeInSw = getSingleVlanOrRoutedCabledPorts().size();
        XLOG(INFO) << "[DBG] ECMP size in sw: " << ecmpSizeInSw;
        auto client = getAgentEnsemble()->getHwAgentTestClient(SwitchID(0));
        facebook::fboss::utility::CIDRNetwork cidr;
        cidr.IPAddress() = "::";
        cidr.mask() = 0;

        WITH_RETRIES({
          EXPECT_EVENTUALLY_EQ(
              client->sync_getHwEcmpSize(cidr, 0, ecmpSizeInSw), ecmpSizeInSw);
        });
      }
    };
    verifyAcrossWarmBoots(setup, verify);
  }

  std::string originalConfigCopy;
};

void AgentEnsembleSpeedChangeTest::preInitSetup() {
  auto linkTestDir = FLAGS_volatile_state_dir + "/link_test";
  originalConfigCopy =
      linkTestDir + "/agent_speed_change_test_original_config.conf";
  utilCreateDir(linkTestDir);
  AgentEnsembleLinkTest::preInitSetup();
}

cfg::SwitchConfig AgentEnsembleSpeedChangeTest::initialConfig(
    const AgentEnsemble& ensemble) {
  // Coldboot iteration -
  //    SetUp -
  //      1. Make a copy of the original config. Existing copy is overridden
  //      2. The speeds and profiles are modified by this test in the original
  //      config.
  //    TearDown - Do nothing. Keep the modified config in the
  //    FLAGS_config path.
  // Warmboot iteration -
  //    SetUp - Do nothing. Agent loads up with the modified config (setup by
  //      coldboot iteration)
  //    TearDown - Copy is deleted if we are not asked to setup_for_warmboot
  //    again

  // TODO config is modified and stored in /agent_ensemble/agent.conf with the
  // new framework check if we need to do this moving forward
  if (ensemble.getBootType() == BootType::COLD_BOOT) {
    // Likely a coldboot iteration
    boost::filesystem::copy_file(
        FLAGS_config,
        originalConfigCopy,
        boost::filesystem::copy_option::overwrite_if_exists);
  }
  // Make sure the copy exists
  CHECK(boost::filesystem::exists(originalConfigCopy));
  return AgentEnsembleLinkTest::initialConfig(ensemble);
}

void AgentEnsembleSpeedChangeTest::TearDown() {
  if (!FLAGS_list_production_feature) {
    if (!FLAGS_setup_for_warmboot) {
      // If this test wasn't setup for warmboot, revert back the original config
      // in FLAGS_config path. Also clean up the copy
      boost::filesystem::copy_file(
          originalConfigCopy,
          FLAGS_config,
          boost::filesystem::copy_option::overwrite_if_exists);
      CHECK(removeFile(originalConfigCopy));
    }
  }
  AgentEnsembleLinkTest::TearDown();
}

#define TEST_SPEED_CHANGE(from_speed, to_speed)                               \
  TEST_F(AgentEnsembleSpeedChangeTest, from_speed##To##to_speed) {            \
    runSpeedChangeTest(cfg::PortSpeed::from_speed, cfg::PortSpeed::to_speed); \
  }

TEST_SPEED_CHANGE(TWOHUNDREDG, HUNDREDG);

TEST_SPEED_CHANGE(HUNDREDG, TWOHUNDREDG);

TEST_SPEED_CHANGE(TWOHUNDREDG, FOURHUNDREDG);

TEST_SPEED_CHANGE(FOURHUNDREDG, TWOHUNDREDG);
