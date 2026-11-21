// Copyright (c) Meta Platforms, Inc. and affiliates.

/**
 * End-to-end tests for `config json-patch agent <file> [<level>]`.
 *
 * The command merges a JSON merge patch (RFC 7396) into the agent config of
 * the current config session. These tests check that a staged patch is
 * applied by `config session commit` at the requested level, that a patch
 * naming an unknown field is refused before anything is staged, and that a
 * patch shares a session and a commit with ordinary config commands.
 *
 * Every test restores the values it changed. If a test fails part way, the
 * TearDown puts back the config snapshotted in SetUp.
 */

#include <fmt/format.h>
#include <folly/FileUtil.h>
#include <folly/json/dynamic.h>
#include <folly/json/json.h>
#include <folly/logging/xlog.h>
#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <unistd.h>
#include <cstdint>
#include <filesystem>
#include <string>
#include "fboss/cli/fboss2/gen-cpp2/cli_metadata_types.h"
#include "fboss/cli/fboss2/session/Git.h"
#include "fboss/cli/fboss2/test/integration_test/Fboss2IntegrationTest.h"

using namespace facebook::fboss;
using ::testing::HasSubstr;

namespace {
constexpr auto kArpTimeout = "arpTimeoutSeconds";
constexpr auto kMaxProbes = "maxNeighborProbes";
constexpr auto kMaxFrameSize = "maxFrameSize";
} // namespace

class ConfigJsonPatchTest : public Fboss2IntegrationTest {
 protected:
  void SetUp() override {
    Fboss2IntegrationTest::SetUp();
    discardSession();
    snapshot_ = snapshotConfig();
    patchPath_ = (std::filesystem::temp_directory_path() /
                  fmt::format("json_patch_{}.json", ::getpid()))
                     .string();
  }

  void TearDown() override {
    std::error_code ec;
    std::filesystem::remove(patchPath_, ec);
    if (HasFailure()) {
      XLOG(WARNING) << "Test failed: restoring the config from before it";
      discardSession();
      // Coldboot: a failed test may have left a change that only a coldboot
      // applies.
      restoreConfig(
          snapshot_, cli::ConfigActionLevel::DISRUPTIVE_SERVICE_RESTART);
    }
    Fboss2IntegrationTest::TearDown();
  }

  // Writes `patch` to the patch file and runs the command on it.
  Result stagePatch(const folly::dynamic& patch, const std::string& level = "")
      const {
    EXPECT_TRUE(folly::writeFile(folly::toJson(patch), patchPath_.c_str()));
    std::vector<std::string> args = {
        "config", "json-patch", "agent", patchPath_};
    if (!level.empty()) {
      args.push_back(level);
    }
    return runCli(args);
  }

  static folly::dynamic swPatch(const std::string& field, int64_t value) {
    return folly::dynamic::object("sw", folly::dynamic::object(field, value));
  }

  // The port list of the config a fresh session starts from.
  folly::dynamic sessionPorts() const {
    return folly::parseJson(snapshotConfig())["sw"]["ports"];
  }

  int64_t runningMaxFrameSize(const std::string& portName) const {
    // Keep the config alive: the loop iterates a reference into it.
    const auto config = getRunningConfig();
    for (const auto& port : config["sw"]["ports"]) {
      if (port.getDefault("name", "").asString() == portName) {
        return port[kMaxFrameSize].asInt();
      }
    }
    ADD_FAILURE() << "port " << portName << " not in the running config";
    return -1;
  }

  std::string snapshot_;
  std::string patchPath_;
};

// A hitless field, staged with level "hitless", is applied by the commit
// without restarting the agent.
TEST_F(ConfigJsonPatchTest, HitlessScalar) {
  const auto original = getSwConfigField<int64_t>(kArpTimeout);
  const int64_t newValue = (original == 75) ? 80 : 75;
  XLOG(INFO) << "[Step 1] " << kArpTimeout << ": " << original << " -> "
             << newValue;

  auto result = stagePatch(swPatch(kArpTimeout, newValue), "hitless");
  ASSERT_EQ(result.exitCode, 0)
      << "stdout=" << result.stdout << " stderr=" << result.stderr;
  EXPECT_THAT(result.stdout, HasSubstr("hitless"));

  XLOG(INFO) << "[Step 2] Committing (expect no restart)...";
  commitConfig();
  EXPECT_EQ(getSwConfigField<int64_t>(kArpTimeout), newValue);
  verifySwitchSettingsField<int64_t>("arpTimeout", newValue);

  XLOG(INFO) << "[Step 3] Restoring " << original;
  result = stagePatch(swPatch(kArpTimeout, original), "hitless");
  ASSERT_EQ(result.exitCode, 0) << result.stderr;
  commitConfig();
  EXPECT_EQ(getSwConfigField<int64_t>(kArpTimeout), original);
}

// The first SwitchAPI use: a port's maxFrameSize, which has no config
// command. The patch carries the whole port list, and is staged at the
// default level (coldboot).
TEST_F(ConfigJsonPatchTest, PortMaxFrameSizeDefaultLevel) {
  auto ports = sessionPorts();
  ASSERT_TRUE(ports.isArray() && !ports.empty()) << "no ports in the config";
  const std::string portName = ports[0]["name"].asString();
  const int64_t original = runningMaxFrameSize(portName);
  const int64_t newValue = (original == 9000) ? 9100 : 9000;
  XLOG(INFO) << "[Step 1] " << portName << " " << kMaxFrameSize << ": "
             << original << " -> " << newValue;

  auto patchPorts = [&](int64_t value) {
    auto patched = ports;
    patched[0][kMaxFrameSize] = value;
    return folly::dynamic::object(
        "sw", folly::dynamic::object("ports", std::move(patched)));
  };

  auto result = stagePatch(patchPorts(newValue));
  ASSERT_EQ(result.exitCode, 0)
      << "stdout=" << result.stdout << " stderr=" << result.stderr;
  EXPECT_THAT(result.stdout, HasSubstr("coldboot"));

  XLOG(INFO) << "[Step 2] Committing (expect a coldboot)...";
  commitConfig();
  waitForAgentReady();
  EXPECT_EQ(runningMaxFrameSize(portName), newValue);

  XLOG(INFO) << "[Step 3] Restoring " << original;
  result = stagePatch(patchPorts(original));
  ASSERT_EQ(result.exitCode, 0) << result.stderr;
  commitConfig();
  waitForAgentReady();
  EXPECT_EQ(runningMaxFrameSize(portName), original);
}

// A field the agent config does not have is refused when the patch is
// staged: nothing reaches the session or the agent.
TEST_F(ConfigJsonPatchTest, UnknownFieldIsRefused) {
  const auto original = getSwConfigField<int64_t>(kArpTimeout);
  const auto headBefore = getGit().getHead();

  folly::dynamic patch = swPatch(kArpTimeout, original + 5);
  patch["sw"]["notARealField"] = 1;
  const auto result = stagePatch(patch, "hitless");
  EXPECT_NE(result.exitCode, 0);
  EXPECT_THAT(result.stdout + result.stderr, HasSubstr("sw.notARealField"));

  // The refused patch must not be in the session's staged config.
  const auto diff = runCli({"config", "session", "diff"});
  EXPECT_THAT(
      diff.stdout + diff.stderr, ::testing::Not(HasSubstr("notARealField")));
  EXPECT_THAT(
      diff.stdout + diff.stderr,
      ::testing::Not(HasSubstr(std::to_string(original + 5))));
  discardSession();
  EXPECT_EQ(getGit().getHead(), headBefore);
  EXPECT_EQ(getSwConfigField<int64_t>(kArpTimeout), original);
}

// A patch and an ordinary config command share one session: a single commit
// applies both.
TEST_F(ConfigJsonPatchTest, SharesSessionWithConfigCommand) {
  const auto originalTimeout = getSwConfigField<int64_t>(kArpTimeout);
  const auto originalProbes = getSwConfigField<int64_t>(kMaxProbes);
  const int64_t newTimeout = (originalTimeout == 75) ? 80 : 75;
  const int64_t newProbes = (originalProbes == 250) ? 260 : 250;
  const auto shaBefore = getGit().getHead();
  ASSERT_FALSE(shaBefore.empty());

  XLOG(INFO) << "[Step 1] Staging a patch and a config command...";
  auto result = stagePatch(swPatch(kArpTimeout, newTimeout), "hitless");
  ASSERT_EQ(result.exitCode, 0) << result.stderr;
  result = runCli({"config", "arp", "max-probes", std::to_string(newProbes)});
  ASSERT_EQ(result.exitCode, 0) << result.stderr;

  XLOG(INFO) << "[Step 2] One commit applies both...";
  commitConfig();
  EXPECT_EQ(getSwConfigField<int64_t>(kArpTimeout), newTimeout);
  EXPECT_EQ(getSwConfigField<int64_t>(kMaxProbes), newProbes);
  EXPECT_NE(getGit().getHead(), shaBefore);

  // Exactly one commit was made for the two staged changes.
  EXPECT_EQ(getGit().resolveRef("HEAD~1"), shaBefore);

  XLOG(INFO) << "[Step 3] Restoring both, again in one session...";
  result = stagePatch(swPatch(kArpTimeout, originalTimeout), "hitless");
  ASSERT_EQ(result.exitCode, 0) << result.stderr;
  result =
      runCli({"config", "arp", "max-probes", std::to_string(originalProbes)});
  ASSERT_EQ(result.exitCode, 0) << result.stderr;
  commitConfig();
  EXPECT_EQ(getSwConfigField<int64_t>(kArpTimeout), originalTimeout);
  EXPECT_EQ(getSwConfigField<int64_t>(kMaxProbes), originalProbes);
}
