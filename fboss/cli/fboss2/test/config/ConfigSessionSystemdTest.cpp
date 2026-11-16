/*
 *  Copyright (c) 2004-present, Facebook, Inc.
 *  All rights reserved.
 *
 *  This source code is licensed under the BSD-style license found in the
 *  LICENSE file in the root directory of this source tree. An additional grant
 *  of patent rights can be found in the PATENTS file in the same directory.
 *
 */

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <folly/FileUtil.h>
#include <thrift/lib/cpp2/protocol/Serializer.h>
#include <unistd.h>
#include <filesystem>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>
#include "fboss/agent/AgentDirectoryUtil.h"
#include "fboss/agent/gen-cpp2/agent_config_types.h"
#include "fboss/cli/fboss2/gen-cpp2/cli_metadata_types.h"
#include "fboss/cli/fboss2/session/FbossServiceUtil.h"
#include "fboss/cli/fboss2/test/TestableConfigSession.h"
#include "fboss/cli/fboss2/test/config/MockFbossServiceUtil.h"
#include "fboss/cli/fboss2/test/config/MockSystemdInterface.h"
#include "fboss/cli/fboss2/utils/HostInfo.h"
#include "folly/IPAddress.h"

using ::testing::_; // NOLINT(bugprone-reserved-identifier)
using ::testing::InSequence;
using ::testing::NiceMock;
using ::testing::Return;
using ::testing::StrictMock;
using ::testing::Throw;

namespace facebook::fboss {

namespace {
// An AgentDirectoryUtil rooted under a unique scratch directory, so tests
// never read or write the real /dev/shm coldboot markers and warm boot flags.
// Callers keep the returned path if they need to seed files under it.
// The pid keeps concurrent runs of this binary (CI shards, a shared build
// host) from wiping each other's seeded flag files mid-test.
std::string makeScratchStateDir(const std::string& name) {
  auto dir = std::filesystem::temp_directory_path() /
      ("fboss_service_util_" + name + "_" + std::to_string(::getpid()));
  std::filesystem::remove_all(dir);
  std::filesystem::create_directories(dir / "warm_boot");
  return dir.string();
}

AgentDirectoryUtil scratchDirUtil(const std::string& stateDir) {
  return AgentDirectoryUtil(stateDir, stateDir);
}
} // namespace

// Test: isSplitMode() returns true when multi_switch flag is set
TEST(FbossServiceUtilTest, IsSplitMode_ReturnsTrueWhenMultiSwitchSet) {
  auto mockSystemd = std::make_unique<MockSystemdInterface>();

  FbossServiceUtil util(
      std::vector<int>{0}, /*multiSwitch=*/true, std::move(mockSystemd));
  EXPECT_TRUE(util.isSplitMode());
}

// Test: isSplitMode() returns false when multi_switch flag is not set
TEST(FbossServiceUtilTest, IsSplitMode_ReturnsFalseWhenMultiSwitchNotSet) {
  auto mockSystemd = std::make_unique<MockSystemdInterface>();

  FbossServiceUtil util(
      std::vector<int>{}, /*multiSwitch=*/false, std::move(mockSystemd));
  EXPECT_FALSE(util.isSplitMode());
}

// Test: Monolithic mode warmboot restart
TEST(FbossServiceUtilTest, RestartService_MonolithicMode_Warmboot) {
  auto mockSystemd = std::make_unique<MockSystemdInterface>();

  EXPECT_CALL(*mockSystemd, restartService("wedge_agent")).Times(1);
  EXPECT_CALL(*mockSystemd, waitForServiceActive("wedge_agent", _, _)).Times(1);

  FbossServiceUtil util(
      std::vector<int>{}, /*multiSwitch=*/false, std::move(mockSystemd));

  auto services = util.restartService(
      cli::ServiceType::AGENT, cli::ConfigActionLevel::SERVICE_RESTART);

  EXPECT_EQ(services.size(), 1);
  EXPECT_EQ(services[0], "wedge_agent");
}

// Test: Monolithic mode coldboot restart
TEST(FbossServiceUtilTest, RestartService_MonolithicMode_Coldboot) {
  auto mockSystemd = std::make_unique<MockSystemdInterface>();

  // Expect marker creation, then restart -> wait for coldboot
  InSequence seq;
  EXPECT_CALL(*mockSystemd, restartService("wedge_agent")).Times(1);
  EXPECT_CALL(*mockSystemd, waitForServiceActive("wedge_agent", _, _)).Times(1);

  FbossServiceUtil util(
      std::vector<int>{}, /*multiSwitch=*/false, std::move(mockSystemd));

  auto services = util.restartService(
      cli::ServiceType::AGENT,
      cli::ConfigActionLevel::DISRUPTIVE_SERVICE_RESTART);

  EXPECT_EQ(services.size(), 1);
  EXPECT_EQ(services[0], "wedge_agent");
}

// Test: Split mode warmboot restart (single hw_agent)
// Everything stops (sw_agent first) before anything starts (hw_agent first).
TEST(FbossServiceUtilTest, RestartService_SplitMode_Warmboot_SingleHwAgent) {
  auto mockSystemd = std::make_unique<StrictMock<MockSystemdInterface>>();

  EXPECT_CALL(*mockSystemd, isServiceActive(_)).WillRepeatedly(Return(false));

  // Stop phase in reverse order, then start phase in forward order
  InSequence seq;
  EXPECT_CALL(*mockSystemd, getMatchingServices("fboss_hw_agent@0.service"))
      .WillOnce(Return(std::vector<std::string>{"fboss_hw_agent@0.service"}));
  EXPECT_CALL(*mockSystemd, getMatchingServices("fboss_sw_agent.service"))
      .WillOnce(Return(std::vector<std::string>{"fboss_sw_agent.service"}));
  EXPECT_CALL(*mockSystemd, stopService("fboss_sw_agent")).Times(1);
  EXPECT_CALL(*mockSystemd, waitForServiceInactive("fboss_sw_agent", _, _))
      .Times(1);
  EXPECT_CALL(*mockSystemd, stopService("fboss_hw_agent@0")).Times(1);
  EXPECT_CALL(*mockSystemd, waitForServiceInactive("fboss_hw_agent@0", _, _))
      .Times(1);
  EXPECT_CALL(*mockSystemd, startService("fboss_hw_agent@0")).Times(1);
  EXPECT_CALL(*mockSystemd, waitForServiceActive("fboss_hw_agent@0", _, _))
      .Times(1);
  EXPECT_CALL(*mockSystemd, startService("fboss_sw_agent")).Times(1);
  EXPECT_CALL(*mockSystemd, waitForServiceActive("fboss_sw_agent", _, _))
      .Times(1);

  FbossServiceUtil util(
      std::vector<int>{0},
      /*multiSwitch=*/true,
      std::move(mockSystemd),
      scratchDirUtil(makeScratchStateDir("wb_single")));

  auto services = util.restartService(
      cli::ServiceType::AGENT, cli::ConfigActionLevel::SERVICE_RESTART);

  EXPECT_EQ(services.size(), 2);
  EXPECT_EQ(services[0], "fboss_hw_agent@0");
  EXPECT_EQ(services[1], "fboss_sw_agent");
}

// Test: Split mode coldboot restart (single hw_agent)
// Coldboot uses the same stop-all-then-start-all sequence as warmboot; the
// marker files are written in between.
TEST(FbossServiceUtilTest, RestartService_SplitMode_Coldboot_SingleHwAgent) {
  auto mockSystemd = std::make_unique<MockSystemdInterface>();

  EXPECT_CALL(*mockSystemd, getMatchingServices("fboss_hw_agent@0.service"))
      .WillOnce(Return(std::vector<std::string>{"fboss_hw_agent@0.service"}));
  EXPECT_CALL(*mockSystemd, getMatchingServices("fboss_sw_agent.service"))
      .WillOnce(Return(std::vector<std::string>{"fboss_sw_agent.service"}));

  InSequence seq;
  EXPECT_CALL(*mockSystemd, stopService("fboss_sw_agent")).Times(1);
  EXPECT_CALL(*mockSystemd, waitForServiceInactive("fboss_sw_agent", _, _))
      .Times(1);
  EXPECT_CALL(*mockSystemd, stopService("fboss_hw_agent@0")).Times(1);
  EXPECT_CALL(*mockSystemd, waitForServiceInactive("fboss_hw_agent@0", _, _))
      .Times(1);
  EXPECT_CALL(*mockSystemd, startService("fboss_hw_agent@0")).Times(1);
  EXPECT_CALL(*mockSystemd, waitForServiceActive("fboss_hw_agent@0", _, _))
      .Times(1);
  EXPECT_CALL(*mockSystemd, startService("fboss_sw_agent")).Times(1);
  EXPECT_CALL(*mockSystemd, waitForServiceActive("fboss_sw_agent", _, _))
      .Times(1);

  FbossServiceUtil util(
      std::vector<int>{0},
      /*multiSwitch=*/true,
      std::move(mockSystemd),
      scratchDirUtil(makeScratchStateDir("cb_single")));

  auto services = util.restartService(
      cli::ServiceType::AGENT,
      cli::ConfigActionLevel::DISRUPTIVE_SERVICE_RESTART);

  EXPECT_EQ(services.size(), 2);
  EXPECT_EQ(services[0], "fboss_hw_agent@0");
  EXPECT_EQ(services[1], "fboss_sw_agent");
}

// Test: Split mode warmboot restart (multiple hw_agents)
// All hw_agents stop after the sw_agent, and all start before it.
TEST(FbossServiceUtilTest, RestartService_SplitMode_Warmboot_MultipleHwAgents) {
  auto mockSystemd = std::make_unique<MockSystemdInterface>();

  EXPECT_CALL(*mockSystemd, getMatchingServices("fboss_hw_agent@0.service"))
      .WillOnce(Return(std::vector<std::string>{"fboss_hw_agent@0.service"}));
  EXPECT_CALL(*mockSystemd, getMatchingServices("fboss_hw_agent@1.service"))
      .WillOnce(Return(std::vector<std::string>{"fboss_hw_agent@1.service"}));
  EXPECT_CALL(*mockSystemd, getMatchingServices("fboss_sw_agent.service"))
      .WillOnce(Return(std::vector<std::string>{"fboss_sw_agent.service"}));

  InSequence seq;
  EXPECT_CALL(*mockSystemd, stopService("fboss_sw_agent")).Times(1);
  EXPECT_CALL(*mockSystemd, waitForServiceInactive("fboss_sw_agent", _, _))
      .Times(1);
  EXPECT_CALL(*mockSystemd, stopService("fboss_hw_agent@1")).Times(1);
  EXPECT_CALL(*mockSystemd, waitForServiceInactive("fboss_hw_agent@1", _, _))
      .Times(1);
  EXPECT_CALL(*mockSystemd, stopService("fboss_hw_agent@0")).Times(1);
  EXPECT_CALL(*mockSystemd, waitForServiceInactive("fboss_hw_agent@0", _, _))
      .Times(1);
  EXPECT_CALL(*mockSystemd, startService("fboss_hw_agent@0")).Times(1);
  EXPECT_CALL(*mockSystemd, waitForServiceActive("fboss_hw_agent@0", _, _))
      .Times(1);
  EXPECT_CALL(*mockSystemd, startService("fboss_hw_agent@1")).Times(1);
  EXPECT_CALL(*mockSystemd, waitForServiceActive("fboss_hw_agent@1", _, _))
      .Times(1);
  EXPECT_CALL(*mockSystemd, startService("fboss_sw_agent")).Times(1);
  EXPECT_CALL(*mockSystemd, waitForServiceActive("fboss_sw_agent", _, _))
      .Times(1);

  FbossServiceUtil util(
      std::vector<int>{0, 1},
      /*multiSwitch=*/true,
      std::move(mockSystemd),
      scratchDirUtil(makeScratchStateDir("wb_multi")));

  auto services = util.restartService(
      cli::ServiceType::AGENT, cli::ConfigActionLevel::SERVICE_RESTART);

  EXPECT_EQ(services.size(), 3);
  EXPECT_EQ(services[0], "fboss_hw_agent@0");
  EXPECT_EQ(services[1], "fboss_hw_agent@1");
  EXPECT_EQ(services[2], "fboss_sw_agent");
}

TEST(FbossServiceUtilTest, RestartService_SplitMode_UsesNetosServices) {
  auto mockSystemd = std::make_unique<MockSystemdInterface>();

  EXPECT_CALL(*mockSystemd, getMatchingServices(_))
      .WillRepeatedly(Return(std::vector<std::string>{}));
  EXPECT_CALL(
      *mockSystemd,
      getMatchingServices("netos.service.fboss_wedge_agent_*_0.service"))
      .WillOnce(Return(
          std::vector<std::string>{
              "netos.service.fboss_wedge_agent_brcm_0.service"}));
  EXPECT_CALL(
      *mockSystemd, getMatchingServices("netos.service.fboss_sw_agent.service"))
      .WillOnce(Return(
          std::vector<std::string>{"netos.service.fboss_sw_agent.service"}));

  InSequence seq;
  EXPECT_CALL(*mockSystemd, stopService("netos.service.fboss_sw_agent"));
  EXPECT_CALL(
      *mockSystemd,
      waitForServiceInactive("netos.service.fboss_sw_agent", _, _));
  EXPECT_CALL(
      *mockSystemd, stopService("netos.service.fboss_wedge_agent_brcm_0"));
  EXPECT_CALL(
      *mockSystemd,
      waitForServiceInactive("netos.service.fboss_wedge_agent_brcm_0", _, _));
  EXPECT_CALL(
      *mockSystemd, startService("netos.service.fboss_wedge_agent_brcm_0"));
  EXPECT_CALL(
      *mockSystemd,
      waitForServiceActive("netos.service.fboss_wedge_agent_brcm_0", _, _));
  EXPECT_CALL(*mockSystemd, startService("netos.service.fboss_sw_agent"));
  EXPECT_CALL(
      *mockSystemd, waitForServiceActive("netos.service.fboss_sw_agent", _, _));

  FbossServiceUtil util(
      std::vector<int>{0},
      /*multiSwitch=*/true,
      std::move(mockSystemd),
      scratchDirUtil(makeScratchStateDir("netos")));

  const std::vector<std::string> expectedServices = {
      "netos.service.fboss_wedge_agent_brcm_0", "netos.service.fboss_sw_agent"};
  EXPECT_EQ(
      util.restartService(
          cli::ServiceType::AGENT,
          cli::ConfigActionLevel::DISRUPTIVE_SERVICE_RESTART),
      expectedServices);
}

TEST(FbossServiceUtilTest, RestartService_BgpUsesNetosService) {
  auto mockSystemd = std::make_unique<MockSystemdInterface>();

  EXPECT_CALL(*mockSystemd, getMatchingServices("bgpd.service"))
      .WillOnce(Return(std::vector<std::string>{}));
  EXPECT_CALL(
      *mockSystemd, getMatchingServices("netos.service.fboss_bgp.service"))
      .WillOnce(
          Return(std::vector<std::string>{"netos.service.fboss_bgp.service"}));
  EXPECT_CALL(*mockSystemd, restartService("netos.service.fboss_bgp"));
  EXPECT_CALL(
      *mockSystemd, waitForServiceActive("netos.service.fboss_bgp", _, _));

  FbossServiceUtil util(
      std::vector<int>{}, /*multiSwitch=*/false, std::move(mockSystemd));

  EXPECT_EQ(
      util.restartService(
          cli::ServiceType::BGP, cli::ConfigActionLevel::SERVICE_RESTART),
      std::vector<std::string>{"netos.service.fboss_bgp"});
}

TEST(FbossServiceUtilTest, RestartService_ThrowsWhenServiceIsMissing) {
  auto mockSystemd = std::make_unique<StrictMock<MockSystemdInterface>>();

  InSequence seq;
  EXPECT_CALL(*mockSystemd, getMatchingServices("bgpd.service"))
      .WillOnce(Return(std::vector<std::string>{}));
  EXPECT_CALL(
      *mockSystemd, getMatchingServices("netos.service.fboss_bgp.service"))
      .WillOnce(Return(std::vector<std::string>{}));

  FbossServiceUtil util(
      std::vector<int>{}, /*multiSwitch=*/false, std::move(mockSystemd));

  try {
    util.restartService(
        cli::ServiceType::BGP, cli::ConfigActionLevel::SERVICE_RESTART);
    FAIL() << "Expected restartService() to reject missing systemd services";
  } catch (const std::runtime_error& ex) {
    EXPECT_EQ(
        std::string(ex.what()),
        "No systemd service found for bgpd and netos.service.fboss_bgp");
  }
}

// Test: the sw_agent is stopped before any hw_agent.
// This single ordering constraint is the whole bug: taking a hw_agent down
// while the sw_agent is still up makes HwSwitchConnectionStatusTable treat it
// as a crash and force both sides to cold boot.
TEST(
    FbossServiceUtilTest,
    RestartService_SplitMode_Warmboot_StopsSwAgentBeforeHwAgent) {
  // NiceMock: this test asserts one invariant, so the start calls it does not
  // name are expected to go unmatched rather than warned about.
  auto mockSystemd = std::make_unique<NiceMock<MockSystemdInterface>>();
  ON_CALL(*mockSystemd, getMatchingServices(_))
      .WillByDefault([](const std::string& pattern) {
        return std::vector<std::string>{pattern};
      });

  InSequence seq;
  EXPECT_CALL(*mockSystemd, stopService("fboss_sw_agent")).Times(1);
  EXPECT_CALL(*mockSystemd, stopService("fboss_hw_agent@1")).Times(1);
  EXPECT_CALL(*mockSystemd, stopService("fboss_hw_agent@0")).Times(1);

  FbossServiceUtil util(
      std::vector<int>{0, 1},
      /*multiSwitch=*/true,
      std::move(mockSystemd),
      scratchDirUtil(makeScratchStateDir("stop_order")));

  util.restartService(
      cli::ServiceType::AGENT, cli::ConfigActionLevel::SERVICE_RESTART);
}

// Test: a failure mid-sequence still brings the agents back up.
// systemd will not restart units we stopped explicitly, so bailing out
// without this would leave the box with no agents at all.
TEST(FbossServiceUtilTest, RestartService_SplitMode_FailureStartsServicesBack) {
  auto mockSystemd = std::make_unique<MockSystemdInterface>();

  EXPECT_CALL(*mockSystemd, getMatchingServices(_))
      .WillRepeatedly([](const std::string& pattern) {
        return std::vector<std::string>{pattern};
      });
  EXPECT_CALL(*mockSystemd, stopService(_)).Times(2);
  EXPECT_CALL(*mockSystemd, waitForServiceInactive(_, _, _)).Times(2);
  // The hw_agent start fails; recovery then retries every service.
  EXPECT_CALL(*mockSystemd, startService("fboss_hw_agent@0"))
      .Times(2)
      .WillOnce(Throw(std::runtime_error("Failed to start fboss_hw_agent@0")))
      .WillOnce(Return());
  EXPECT_CALL(*mockSystemd, startService("fboss_sw_agent")).Times(1);
  // Recovery waits for each service it restarts, so the operator learns
  // whether the box actually came back.
  EXPECT_CALL(*mockSystemd, waitForServiceActive("fboss_hw_agent@0", _, _))
      .Times(1);
  EXPECT_CALL(*mockSystemd, waitForServiceActive("fboss_sw_agent", _, _))
      .Times(1);

  FbossServiceUtil util(
      std::vector<int>{0},
      /*multiSwitch=*/true,
      std::move(mockSystemd),
      scratchDirUtil(makeScratchStateDir("recovery")));

  EXPECT_THROW(
      util.restartService(
          cli::ServiceType::AGENT, cli::ConfigActionLevel::SERVICE_RESTART),
      std::runtime_error);
}

// Test: findServicesMissingWarmBootState() names exactly the services that
// stopped without leaving warm boot state behind.
TEST(FbossServiceUtilTest, FindServicesMissingWarmBootState) {
  auto stateDir = makeScratchStateDir("missing_flags");
  auto dirUtil = scratchDirUtil(stateDir);

  // sw_agent and hw_agent@0 saved state; hw_agent@1 did not.
  folly::writeFile(
      std::string("1"), dirUtil.getSwSwitchCanWarmBootFile().c_str());
  folly::writeFile(
      std::string("1"), dirUtil.getHwSwitchCanWarmBootFile(0).c_str());

  FbossServiceUtil util(
      std::vector<int>{0, 1},
      /*multiSwitch=*/true,
      std::make_unique<NiceMock<MockSystemdInterface>>(),
      dirUtil);

  // bgpd does not warm boot and must never be reported.
  auto missing = util.findServicesMissingWarmBootState(
      {"fboss_hw_agent@0", "fboss_hw_agent@1", "fboss_sw_agent", "bgpd"});

  ASSERT_EQ(missing.size(), 1);
  EXPECT_EQ(missing[0], "fboss_hw_agent@1");
}

// Test: with every flag present, nothing is reported.
TEST(FbossServiceUtilTest, FindServicesMissingWarmBootState_AllPresent) {
  auto stateDir = makeScratchStateDir("all_flags");
  auto dirUtil = scratchDirUtil(stateDir);

  folly::writeFile(
      std::string("1"), dirUtil.getSwSwitchCanWarmBootFile().c_str());
  folly::writeFile(
      std::string("1"), dirUtil.getHwSwitchCanWarmBootFile(0).c_str());

  FbossServiceUtil util(
      std::vector<int>{0},
      /*multiSwitch=*/true,
      std::make_unique<NiceMock<MockSystemdInterface>>(),
      dirUtil);

  EXPECT_TRUE(util.findServicesMissingWarmBootState(
                      {"fboss_hw_agent@0", "fboss_sw_agent"})
                  .empty());
}

// Test: NetOS unit names map onto the same warm boot flag files.
TEST(FbossServiceUtilTest, FindServicesMissingWarmBootState_NetosServices) {
  auto stateDir = makeScratchStateDir("netos_flags");
  auto dirUtil = scratchDirUtil(stateDir);

  folly::writeFile(
      std::string("1"), dirUtil.getSwSwitchCanWarmBootFile().c_str());

  FbossServiceUtil util(
      std::vector<int>{0},
      /*multiSwitch=*/true,
      std::make_unique<NiceMock<MockSystemdInterface>>(),
      dirUtil);

  auto missing = util.findServicesMissingWarmBootState(
      {"netos.service.fboss_wedge_agent_brcm_0",
       "netos.service.fboss_sw_agent",
       "netos.service.fboss_bgp"});

  ASSERT_EQ(missing.size(), 1);
  EXPECT_EQ(missing[0], "netos.service.fboss_wedge_agent_brcm_0");
}

// Test: Service restart failure is propagated
TEST(FbossServiceUtilTest, RestartService_PropagatesFailure) {
  auto mockSystemd = std::make_unique<MockSystemdInterface>();

  EXPECT_CALL(*mockSystemd, restartService("wedge_agent"))
      .WillOnce(Throw(std::runtime_error("Failed to restart wedge_agent")));

  FbossServiceUtil util(
      std::vector<int>{}, /*multiSwitch=*/false, std::move(mockSystemd));

  EXPECT_THROW(
      util.restartService(
          cli::ServiceType::AGENT, cli::ConfigActionLevel::SERVICE_RESTART),
      std::runtime_error);
}

// Test: Service fails to become active within timeout
TEST(FbossServiceUtilTest, RestartService_ServiceFailsToStart) {
  auto mockSystemd = std::make_unique<MockSystemdInterface>();

  EXPECT_CALL(*mockSystemd, restartService("wedge_agent")).Times(1);
  EXPECT_CALL(*mockSystemd, waitForServiceActive("wedge_agent", _, _))
      .WillOnce(Throw(
          std::runtime_error(
              "wedge_agent did not become active within 60 seconds")));

  FbossServiceUtil util(
      std::vector<int>{}, /*multiSwitch=*/false, std::move(mockSystemd));

  EXPECT_THROW(
      util.restartService(
          cli::ServiceType::AGENT, cli::ConfigActionLevel::SERVICE_RESTART),
      std::runtime_error);
}

// ============================================================
// Warmboot with active BGP units
// ============================================================
namespace {
std::unique_ptr<NiceMock<MockSystemdInterface>> makeMockWithActiveUnits(
    const std::vector<std::string>& activeUnits) {
  auto mock = std::make_unique<NiceMock<MockSystemdInterface>>();
  ON_CALL(*mock, isServiceActive(_)).WillByDefault(Return(false));
  for (const auto& unit : activeUnits) {
    ON_CALL(*mock, isServiceActive(unit)).WillByDefault(Return(true));
  }
  ON_CALL(*mock, getMatchingServices(_))
      .WillByDefault([](const std::string& pattern) {
        return std::vector<std::string>{pattern};
      });
  // Expectations that a test sets later take precedence over these.
  EXPECT_CALL(*mock, stopService(_)).Times(::testing::AnyNumber());
  EXPECT_CALL(*mock, startService(_)).Times(::testing::AnyNumber());
  EXPECT_CALL(*mock, waitForServiceInactive(_, _, _))
      .Times(::testing::AnyNumber());
  EXPECT_CALL(*mock, waitForServiceActive(_, _, _))
      .Times(::testing::AnyNumber());
  return mock;
}

void expectNoCalls(MockSystemdInterface& mock, const std::string& unit) {
  EXPECT_CALL(mock, stopService(unit)).Times(0);
  EXPECT_CALL(mock, startService(unit)).Times(0);
}
} // namespace

TEST(FbossServiceUtilTest, RestartService_Warmboot_BgpdStopsFirstStartsLast) {
  auto mockSystemd = std::make_unique<StrictMock<MockSystemdInterface>>();

  InSequence seq;
  EXPECT_CALL(*mockSystemd, getMatchingServices("fboss_hw_agent@0.service"))
      .WillOnce(Return(std::vector<std::string>{"fboss_hw_agent@0.service"}));
  EXPECT_CALL(*mockSystemd, getMatchingServices("fboss_sw_agent.service"))
      .WillOnce(Return(std::vector<std::string>{"fboss_sw_agent.service"}));
  EXPECT_CALL(*mockSystemd, isServiceActive("bgpd")).WillOnce(Return(true));
  EXPECT_CALL(*mockSystemd, isServiceActive("netos.service.fboss_bgp"))
      .WillOnce(Return(false));
  EXPECT_CALL(*mockSystemd, stopService("bgpd"));
  EXPECT_CALL(*mockSystemd, waitForServiceInactive("bgpd", _, _));
  EXPECT_CALL(*mockSystemd, stopService("fboss_sw_agent"));
  EXPECT_CALL(*mockSystemd, waitForServiceInactive("fboss_sw_agent", _, _));
  EXPECT_CALL(*mockSystemd, stopService("fboss_hw_agent@0"));
  EXPECT_CALL(*mockSystemd, waitForServiceInactive("fboss_hw_agent@0", _, _));
  EXPECT_CALL(*mockSystemd, startService("fboss_hw_agent@0"));
  EXPECT_CALL(*mockSystemd, waitForServiceActive("fboss_hw_agent@0", _, _));
  EXPECT_CALL(*mockSystemd, startService("fboss_sw_agent"));
  EXPECT_CALL(*mockSystemd, waitForServiceActive("fboss_sw_agent", _, _));
  EXPECT_CALL(*mockSystemd, startService("bgpd"));
  EXPECT_CALL(*mockSystemd, waitForServiceActive("bgpd", _, _));

  FbossServiceUtil util(
      std::vector<int>{0},
      /*multiSwitch=*/true,
      std::move(mockSystemd),
      scratchDirUtil(makeScratchStateDir("bgpd_active")));

  EXPECT_EQ(
      util.restartService(
          cli::ServiceType::AGENT, cli::ConfigActionLevel::SERVICE_RESTART),
      (std::vector<std::string>{"fboss_hw_agent@0", "fboss_sw_agent"}));
}

TEST(FbossServiceUtilTest, RestartService_Warmboot_NetosBgpStopsAndStarts) {
  auto mockSystemd = makeMockWithActiveUnits({"netos.service.fboss_bgp"});

  expectNoCalls(*mockSystemd, "bgpd");
  {
    InSequence seq;
    EXPECT_CALL(*mockSystemd, stopService("netos.service.fboss_bgp"));
    EXPECT_CALL(*mockSystemd, stopService("fboss_sw_agent"));
    EXPECT_CALL(*mockSystemd, stopService("fboss_hw_agent@0"));
    EXPECT_CALL(*mockSystemd, startService("fboss_hw_agent@0"));
    EXPECT_CALL(*mockSystemd, startService("fboss_sw_agent"));
    EXPECT_CALL(*mockSystemd, startService("netos.service.fboss_bgp"));
  }

  FbossServiceUtil util(
      std::vector<int>{0},
      /*multiSwitch=*/true,
      std::move(mockSystemd),
      scratchDirUtil(makeScratchStateDir("bgp_netos")));

  util.restartService(
      cli::ServiceType::AGENT, cli::ConfigActionLevel::SERVICE_RESTART);
}

TEST(FbossServiceUtilTest, RestartService_Warmboot_BgpdStopFailsBgpdStarts) {
  auto mockSystemd = makeMockWithActiveUnits({"bgpd"});

  EXPECT_CALL(*mockSystemd, stopService("bgpd"))
      .WillOnce(Throw(std::runtime_error("Failed to stop bgpd")));
  EXPECT_CALL(*mockSystemd, startService("bgpd")).Times(1);

  FbossServiceUtil util(
      std::vector<int>{0},
      /*multiSwitch=*/true,
      std::move(mockSystemd),
      scratchDirUtil(makeScratchStateDir("bgpd_stop_fail")));

  EXPECT_THROW(
      util.restartService(
          cli::ServiceType::AGENT, cli::ConfigActionLevel::SERVICE_RESTART),
      std::runtime_error);
}

TEST(FbossServiceUtilTest, RestartService_Warmboot_AgentFailsBgpdStarts) {
  auto mockSystemd = makeMockWithActiveUnits({"bgpd"});

  EXPECT_CALL(*mockSystemd, stopService("bgpd")).Times(1);
  EXPECT_CALL(*mockSystemd, startService("fboss_hw_agent@0"))
      .WillOnce(Throw(std::runtime_error("Failed to start fboss_hw_agent@0")))
      .WillOnce(Return());
  EXPECT_CALL(*mockSystemd, startService("bgpd")).Times(1);

  FbossServiceUtil util(
      std::vector<int>{0},
      /*multiSwitch=*/true,
      std::move(mockSystemd),
      scratchDirUtil(makeScratchStateDir("bgpd_agent_fail")));

  try {
    util.restartService(
        cli::ServiceType::AGENT, cli::ConfigActionLevel::SERVICE_RESTART);
    FAIL() << "Expected the agent start failure to propagate";
  } catch (const std::runtime_error& ex) {
    EXPECT_THAT(ex.what(), ::testing::HasSubstr("fboss_hw_agent@0"));
  }
}

// Known effect: restartService throws although both agents are active again.
TEST(FbossServiceUtilTest, RestartService_Warmboot_BgpdNeverActiveThrows) {
  auto mockSystemd = makeMockWithActiveUnits({"bgpd"});

  EXPECT_CALL(*mockSystemd, waitForServiceActive("bgpd", _, _))
      .WillRepeatedly(Throw(
          std::runtime_error("bgpd did not become active within 60 seconds")));

  FbossServiceUtil util(
      std::vector<int>{0},
      /*multiSwitch=*/true,
      std::move(mockSystemd),
      scratchDirUtil(makeScratchStateDir("bgpd_never_active")));

  EXPECT_THROW(
      util.restartService(
          cli::ServiceType::AGENT, cli::ConfigActionLevel::SERVICE_RESTART),
      std::runtime_error);
}

TEST(
    FbossServiceUtilTest,
    RestartService_Warmboot_MonolithicStopsAndStartsBgpd) {
  auto mockSystemd = makeMockWithActiveUnits({"bgpd"});

  EXPECT_CALL(*mockSystemd, restartService(_)).Times(0);
  {
    InSequence seq;
    EXPECT_CALL(*mockSystemd, stopService("bgpd"));
    EXPECT_CALL(*mockSystemd, stopService("wedge_agent"));
    EXPECT_CALL(*mockSystemd, startService("wedge_agent"));
    EXPECT_CALL(*mockSystemd, waitForServiceActive("wedge_agent", _, _));
    EXPECT_CALL(*mockSystemd, startService("bgpd"));
    EXPECT_CALL(*mockSystemd, waitForServiceActive("bgpd", _, _));
  }

  FbossServiceUtil util(
      std::vector<int>{},
      /*multiSwitch=*/false,
      std::move(mockSystemd),
      scratchDirUtil(makeScratchStateDir("bgpd_monolithic")));

  EXPECT_EQ(
      util.restartService(
          cli::ServiceType::AGENT, cli::ConfigActionLevel::SERVICE_RESTART),
      (std::vector<std::string>{"wedge_agent"}));
}

TEST(FbossServiceUtilTest, RestartService_Coldboot_NoBgpCall) {
  auto mockSystemd = makeMockWithActiveUnits({"bgpd"});

  EXPECT_CALL(*mockSystemd, isServiceActive(_)).Times(0);
  expectNoCalls(*mockSystemd, "bgpd");
  expectNoCalls(*mockSystemd, "netos.service.fboss_bgp");

  FbossServiceUtil util(
      std::vector<int>{0},
      /*multiSwitch=*/true,
      std::move(mockSystemd),
      scratchDirUtil(makeScratchStateDir("bgp_coldboot")));

  util.restartService(
      cli::ServiceType::AGENT,
      cli::ConfigActionLevel::DISRUPTIVE_SERVICE_RESTART);
}

// ============================================================
// Test: waitForAgentConfigured() polls the given host until the agent is
// configured.
TEST(FbossServiceUtilTest, WaitForAgentConfigured_PollsUntilConfigured) {
  MockFbossServiceUtil util;
  HostInfo hostInfo("dut1", "dut1-oob", folly::IPAddress("10.0.0.1"));

  EXPECT_CALL(
      util, isAgentConfigured(::testing::Property(&HostInfo::getName, "dut1")))
      .WillOnce(Return(false))
      .WillOnce(Return(false))
      .WillOnce(Return(true));

  util.waitForAgentConfigured(
      hostInfo, /*maxWaitSeconds=*/5, /*pollIntervalMs=*/10);
}

// Test: waitForAgentConfigured() throws if the agent never becomes configured.
TEST(FbossServiceUtilTest, WaitForAgentConfigured_ThrowsOnTimeout) {
  MockFbossServiceUtil util;
  HostInfo hostInfo(
      "localhost", "localhost-oob", folly::IPAddress("127.0.0.1"));

  EXPECT_CALL(util, isAgentConfigured(_)).WillRepeatedly(Return(false));

  EXPECT_THROW(
      util.waitForAgentConfigured(
          hostInfo, /*maxWaitSeconds=*/1, /*pollIntervalMs=*/10),
      std::runtime_error);
}

// ConfigSession integration tests using MockFbossServiceUtil
// These verify that ConfigSession::applyServiceActions() correctly
// delegates to fbossServiceUtil_ without touching real systemd or thrift.
// ============================================================

// Test: applyServiceActions() delegates SERVICE_RESTART to
// FbossServiceUtil::restartService()
TEST(
    ConfigSessionServiceTest,
    ApplyServiceActions_Warmboot_DelegatesToRestartService) {
  auto mock = std::make_unique<MockFbossServiceUtil>();
  auto* mockPtr = mock.get();

  HostInfo hostInfo(
      "localhost", "localhost-oob", folly::IPAddress("127.0.0.1"));

  EXPECT_CALL(
      *mockPtr,
      restartService(
          cli::ServiceType::AGENT, cli::ConfigActionLevel::SERVICE_RESTART))
      .WillOnce(::testing::Return(std::vector<std::string>{"wedge_agent"}));
  EXPECT_CALL(*mockPtr, isAgentConfigured(_)).WillOnce(Return(true));

  TestableConfigSession session(
      "/tmp/test_session", "/tmp/test_system", std::move(mock));

  std::map<cli::ServiceType, cli::ConfigActionLevel> actions = {
      {cli::ServiceType::AGENT, cli::ConfigActionLevel::SERVICE_RESTART}};
  auto serviceNames = session.applyServiceActions(actions, hostInfo);

  ASSERT_EQ(serviceNames[cli::ServiceType::AGENT].size(), 1);
  EXPECT_EQ(serviceNames[cli::ServiceType::AGENT][0], "wedge_agent");
}

// Test: applyServiceActions() delegates DISRUPTIVE_SERVICE_RESTART to
// FbossServiceUtil::restartService()
TEST(
    ConfigSessionServiceTest,
    ApplyServiceActions_Coldboot_DelegatesToRestartService) {
  auto mock = std::make_unique<MockFbossServiceUtil>();
  auto* mockPtr = mock.get();

  HostInfo hostInfo(
      "localhost", "localhost-oob", folly::IPAddress("127.0.0.1"));

  EXPECT_CALL(
      *mockPtr,
      restartService(
          cli::ServiceType::AGENT,
          cli::ConfigActionLevel::DISRUPTIVE_SERVICE_RESTART))
      .WillOnce(
          ::testing::Return(
              std::vector<std::string>{"fboss_hw_agent@0", "fboss_sw_agent"}));
  EXPECT_CALL(*mockPtr, isAgentConfigured(_)).WillOnce(Return(true));

  TestableConfigSession session(
      "/tmp/test_session", "/tmp/test_system", std::move(mock));

  std::map<cli::ServiceType, cli::ConfigActionLevel> actions = {
      {cli::ServiceType::AGENT,
       cli::ConfigActionLevel::DISRUPTIVE_SERVICE_RESTART}};
  auto serviceNames = session.applyServiceActions(actions, hostInfo);

  ASSERT_EQ(serviceNames[cli::ServiceType::AGENT].size(), 2);
  EXPECT_EQ(serviceNames[cli::ServiceType::AGENT][0], "fboss_hw_agent@0");
  EXPECT_EQ(serviceNames[cli::ServiceType::AGENT][1], "fboss_sw_agent");
}

// Test: ConfigSession::applyServiceActions() delegates HITLESS to
// FbossServiceUtil::reloadConfig() (monolithic mode)
TEST(
    ConfigSessionServiceTest,
    ApplyServiceActions_Hitless_DelegatesToReloadConfig_Monolithic) {
  auto mock = std::make_unique<MockFbossServiceUtil>();
  auto* mockPtr = mock.get();

  HostInfo hostInfo(
      "localhost", "localhost-oob", folly::IPAddress("127.0.0.1"));

  EXPECT_CALL(*mockPtr, reloadConfig(cli::ServiceType::AGENT, ::testing::_))
      .WillOnce(::testing::Return(std::vector<std::string>{"wedge_agent"}));
  EXPECT_CALL(*mockPtr, isAgentConfigured(_)).Times(0);

  TestableConfigSession session(
      "/tmp/test_session", "/tmp/test_system", std::move(mock));

  std::map<cli::ServiceType, cli::ConfigActionLevel> actions = {
      {cli::ServiceType::AGENT, cli::ConfigActionLevel::HITLESS}};

  auto serviceNames = session.applyServiceActions(actions, hostInfo);

  ASSERT_EQ(serviceNames.size(), 1);
  ASSERT_EQ(serviceNames[cli::ServiceType::AGENT].size(), 1);
  EXPECT_EQ(serviceNames[cli::ServiceType::AGENT][0], "wedge_agent");
}

// Test: ConfigSession::applyServiceActions() delegates HITLESS to
// FbossServiceUtil::reloadConfig() (split mode)
TEST(
    ConfigSessionServiceTest,
    ApplyServiceActions_Hitless_DelegatesToReloadConfig_SplitMode) {
  auto mock = std::make_unique<MockFbossServiceUtil>();
  auto* mockPtr = mock.get();

  HostInfo hostInfo(
      "localhost", "localhost-oob", folly::IPAddress("127.0.0.1"));

  EXPECT_CALL(*mockPtr, reloadConfig(cli::ServiceType::AGENT, ::testing::_))
      .WillOnce(::testing::Return(std::vector<std::string>{"fboss_sw_agent"}));

  TestableConfigSession session(
      "/tmp/test_session", "/tmp/test_system", std::move(mock));

  std::map<cli::ServiceType, cli::ConfigActionLevel> actions = {
      {cli::ServiceType::AGENT, cli::ConfigActionLevel::HITLESS}};

  auto serviceNames = session.applyServiceActions(actions, hostInfo);

  ASSERT_EQ(serviceNames.size(), 1);
  ASSERT_EQ(serviceNames[cli::ServiceType::AGENT].size(), 1);
  EXPECT_EQ(serviceNames[cli::ServiceType::AGENT][0], "fboss_sw_agent");
}

// ============================================================
// Tests for ensureFbossServiceUtil Thrift-based detection
// Verify that multi-switch mode is detected via Thrift RPC (runtime state),
// not from the config file's defaultCommandLineArgs.
// ============================================================

// Test: Config file has no multi_switch flag, but agent is running in
// multi-switch mode. ensureFbossServiceUtil should detect multi-switch
// via Thrift and restart fboss_sw_agent + fboss_hw_agent@N.
TEST(
    ConfigSessionServiceTest,
    EnsureFbossServiceUtil_DetectsMultiSwitchViaThrift) {
  // Write a minimal config so initializeSession() succeeds.
  // ensureFbossServiceUtil no longer reads the config — it gets everything
  // from the Thrift RPC (simulated via overrides here).
  cfg::AgentConfig agentConfig;
  auto configJson =
      apache::thrift::SimpleJSONSerializer::serialize<std::string>(agentConfig);

  std::filesystem::create_directories("/tmp/test_system_thrift");
  std::filesystem::create_directories("/tmp/test_session_thrift");
  folly::writeFile(configJson, "/tmp/test_system_thrift/agent.conf");

  TestableConfigSession session(
      "/tmp/test_session_thrift", "/tmp/test_system_thrift");

  // Simulate Thrift RPC reporting multi-switch with 1 hw_agent at index 0
  session.setMultiSwitchOverride(true, {0});
  session.setMockSystemdFactory([] {
    auto mock = std::make_unique<NiceMock<MockSystemdInterface>>();
    ON_CALL(*mock, getMatchingServices(_))
        .WillByDefault([](const std::string& pattern) {
          return std::vector<std::string>{pattern};
        });
    return mock;
  });

  HostInfo hostInfo(
      "localhost", "localhost-oob", folly::IPAddress("127.0.0.1"));

  std::map<cli::ServiceType, cli::ConfigActionLevel> actions = {
      {cli::ServiceType::AGENT,
       cli::ConfigActionLevel::DISRUPTIVE_SERVICE_RESTART}};

  auto serviceNames = session.applyServiceActions(actions, hostInfo);

  // Should restart multi-switch services, not wedge_agent
  ASSERT_EQ(serviceNames[cli::ServiceType::AGENT].size(), 2);
  EXPECT_EQ(serviceNames[cli::ServiceType::AGENT][0], "fboss_hw_agent@0");
  EXPECT_EQ(serviceNames[cli::ServiceType::AGENT][1], "fboss_sw_agent");

  std::filesystem::remove_all("/tmp/test_session_thrift");
  std::filesystem::remove_all("/tmp/test_system_thrift");
}

} // namespace facebook::fboss
