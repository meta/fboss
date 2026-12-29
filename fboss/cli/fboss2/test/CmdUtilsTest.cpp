// Copyright (c) Meta Platforms, Inc. and affiliates.
// All rights reserved.
//
// This source code is licensed under the BSD-style license found in the
// LICENSE file in the root directory of this source tree. An additional grant
// of patent rights can be found in the PATENTS file in the same directory.

#include <fboss/cli/fboss2/utils/CmdUtils.h>
#include <fboss/cli/fboss2/utils/CmdUtilsCommon.h>
#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <cstdlib>

using namespace ::testing;

namespace facebook::fboss {
namespace {

TEST(CmdUtilsTest, FormatUsageLine) {
  utils::CmdLogInfo info;
  info.CmdName = "show port";
  info.Duration = "1s";
  info.Arguments = "eth1/1/1";
  info.UserInfo = "alice";
  info.ExitStatus = "SUCCESS";
  const std::string expected =
      "user=\"alice\" cmd=\"show port\" args=\"eth1/1/1\" status=\"SUCCESS\" duration=\"1s\"";
  EXPECT_EQ(utils::formatUsageLine(info), expected);
}

TEST(CmdUtilsTest, FormatUsageLineEmpty) {
  utils::CmdLogInfo info;
  const std::string expected =
      "user=\"\" cmd=\"\" args=\"\" status=\"\" duration=\"\"";
  EXPECT_EQ(utils::formatUsageLine(info), expected);
}

TEST(CmdUtilsTest, FormatUsageLineEscapesHostileArgs) {
  utils::CmdLogInfo info;
  info.CmdName = "show port";
  info.Duration = "1s";
  info.Arguments = "x\"\nstatus=FORGED a\\b";
  info.UserInfo = "alice";
  info.ExitStatus = "SUCCESS";
  const std::string expected =
      "user=\"alice\" cmd=\"show port\" args=\"x\\\"\\nstatus=FORGED a\\\\b\" "
      "status=\"SUCCESS\" duration=\"1s\"";
  const std::string line = utils::formatUsageLine(info);
  EXPECT_EQ(line, expected);
  // The record must stay a single syslog line no matter the input.
  EXPECT_EQ(line.find('\n'), std::string::npos);
  EXPECT_EQ(line.find('\r'), std::string::npos);
}

#ifndef IS_OSS
TEST(CmdUtilsTest, InternalUserInfoKeepsEnvBehavior) {
  // The internal build still attests FB_UID + USER from the environment.
  // OSS builds map the effective uid through passwd instead, so this
  // runs internal-only.
  setenv("FB_UID", "424242", 1);
  setenv("USER", "bob", 1);
  EXPECT_EQ(utils::getUserInfo(), "424242 | bob");
  setenv("USER", "", 1);
  EXPECT_EQ(utils::getUserInfo(), "424242");
  unsetenv("USER");
  EXPECT_EQ(utils::getUserInfo(), "424242");
  unsetenv("FB_UID");
  setenv("USER", "bob", 1);
  EXPECT_EQ(utils::getUserInfo(), "bob");
  setenv("FB_UID", "", 1);
  EXPECT_EQ(utils::getUserInfo(), "bob");
  unsetenv("FB_UID");
  unsetenv("USER");
  EXPECT_EQ(utils::getUserInfo(), "");
}
#endif

} // namespace
} // namespace facebook::fboss

TEST(CmdUtilsTest, PrettyElapsedTimeUsesPinnedClock) {
  using namespace std::chrono;
  const system_clock::time_point pinned{seconds(1'000'000)};
  facebook::fboss::utils::setCliNowOverride(pinned);
  EXPECT_EQ(facebook::fboss::utils::cliNow(), pinned);
  EXPECT_EQ(
      facebook::fboss::utils::getPrettyElapsedTime(1'000'000 - 90061),
      "1d 1h 1m 1s");
  facebook::fboss::utils::setCliNowOverride(std::nullopt);
  EXPECT_NE(facebook::fboss::utils::cliNow(), pinned);
}

TEST(CmdUtilsTest, EpochFromDurationUsesPinnedClock) {
  using namespace std::chrono;
  facebook::fboss::utils::setCliNowOverride(
      system_clock::time_point{seconds(1'000'000)});
  EXPECT_EQ(facebook::fboss::utils::getEpochFromDuration(90'061'000), 909'939);
  facebook::fboss::utils::setCliNowOverride(std::nullopt);
}

TEST(CmdUtilsTest, ValidatePortNamesAcceptsKnownPorts) {
  const std::unordered_set<std::string> knownPorts{
      "eth1/1/1", "fab1/1/1", "Port-Channel1"};
  EXPECT_NO_THROW(facebook::fboss::utils::validatePortNames({}, knownPorts));
  EXPECT_NO_THROW(
      facebook::fboss::utils::validatePortNames(
          {"eth1/1/1", "fab1/1/1", "Port-Channel1"}, knownPorts));
}

TEST(CmdUtilsTest, ValidatePortNamesNamesEveryUnknownPort) {
  EXPECT_THAT(
      [] {
        facebook::fboss::utils::validatePortNames(
            {"discards", "eth1/1/1", "eth9/9/9", "discards"}, {"eth1/1/1"});
      },
      ThrowsMessage<std::invalid_argument>(
          StrEq("Unknown port(s): discards, eth9/9/9")));
}

TEST(CmdUtilsTest, ValidatePortNamesUsesKind) {
  EXPECT_THAT(
      [] {
        facebook::fboss::utils::validatePortNames(
            {"eth1/1/1"}, {"Port-Channel1"}, "aggregate port");
      },
      ThrowsMessage<std::invalid_argument>(
          StrEq("Unknown aggregate port(s): eth1/1/1")));
}

TEST(CmdUtilsTest, GetPortNames) {
  std::map<int32_t, facebook::fboss::PortInfoThrift> portEntries;
  portEntries[1].name() = "eth1/1/1";
  portEntries[2].name() = "fab1/1/1";
  const std::unordered_set<std::string> expected{"eth1/1/1", "fab1/1/1"};
  EXPECT_EQ(facebook::fboss::utils::getPortNames(portEntries), expected);
}
