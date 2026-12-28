// Copyright (c) Meta Platforms, Inc. and affiliates.
// All rights reserved.
//
// This source code is licensed under the BSD-style license found in the
// LICENSE file in the root directory of this source tree. An additional grant
// of patent rights can be found in the PATENTS file in the same directory.

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <folly/String.h>
#include <algorithm>
#include <cctype>
#include <iterator>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "fboss/agent/if/gen-cpp2/fboss_types.h"
#include "fboss/cli/fboss2/CmdGlobalOptions.h"
#include "fboss/cli/fboss2/CmdList.h"
#include "fboss/cli/fboss2/CmdSubcommands.h"
#include "fboss/cli/fboss2/test/CliTestDriver.h"
#include "fboss/cli/fboss2/test/CmdHandlerTestBase.h"
#include "fboss/cli/fboss2/test/RefusingPort.h"
#include "fboss/cli/fboss2/utils/CmdInitUtils.h"
#include "fboss/fsdb/if/gen-cpp2/fsdb_common_types.h"

using namespace ::testing;

namespace facebook::fboss {

namespace {

using CommandPath = std::vector<std::string>;

constexpr std::string_view kNeedsArgument =
    "needs a positional argument or a subcommand before it queries a backend";
constexpr std::string_view kLocalOnly = "reads local state only";
constexpr std::string_view kShellsOut =
    "runs shell commands, over sush2 for any host but \"localhost\"";
constexpr std::string_view kServiceRouterOnly =
    "VIP client always goes through ServiceRouter and ignores --ssl-policy; "
    "hangs when no ServiceRouter proxy is reachable";

// Read commands the sweep does not run, and why.
const std::map<CommandPath, std::string_view>& sweepExclusions() {
  static const std::map<CommandPath, std::string_view> exclusions{
      {{"show", "bgp", "neighbors", "advertised", "post-policy"},
       kNeedsArgument},
      {{"show", "bgp", "neighbors", "advertised", "pre-policy"},
       kNeedsArgument},
      {{"show", "bgp", "neighbors", "advertised", "rejected"}, kNeedsArgument},
      {{"show", "bgp", "neighbors", "received", "post-policy"}, kNeedsArgument},
      {{"show", "bgp", "neighbors", "received", "pre-policy"}, kNeedsArgument},
      {{"show", "bgp", "neighbors", "received", "rejected"}, kNeedsArgument},
      {{"show", "bgp", "neighbors", "session-id"}, kNeedsArgument},
      {{"show", "bgp", "neighbors-by-name"}, kNeedsArgument},
      {{"show", "bgp", "neighbors-by-name", "advertised", "rejected"},
       kNeedsArgument},
      {{"show", "bgp", "neighbors-by-name", "advertised", "rejected", "crf"},
       kNeedsArgument},
      {{"show", "bgp", "neighbors-by-name", "received", "rejected"},
       kNeedsArgument},
      {{"show", "bgp", "neighbors-by-name", "received", "rejected", "crf"},
       kNeedsArgument},
      {{"show", "bgp", "rib-policy", "criteria"}, kNeedsArgument},
      {{"show", "bgp", "stream", "subscriber"}, kNeedsArgument},
      {{"show", "bgp", "stream", "subscriber", "post-policy"}, kNeedsArgument},
      {{"show", "bgp", "stream", "subscriber", "pre-policy"}, kNeedsArgument},
      {{"show", "bgp", "table", "community"}, kNeedsArgument},
      {{"show", "bgp", "table", "more-specifics"}, kNeedsArgument},
      {{"show", "bgp", "table", "prefix"}, kNeedsArgument},
      {{"show", "dsf"}, kNeedsArgument},
      {{"show", "fabric", "inputBalance"}, kNeedsArgument},
      {{"show", "fabric", "reachability", "uncached"}, kNeedsArgument},
      {{"show", "fsdb", "state"}, kNeedsArgument},
      {{"show", "fsdb", "stats"}, kNeedsArgument},
      {{"show", "interface", "counters", "fec"}, kNeedsArgument},
      {{"show", "interface", "counters", "fec", "ber"}, kNeedsArgument},
      {{"show", "interface", "counters", "fec", "histogram"}, kNeedsArgument},
      {{"show", "interface", "counters", "fec", "tail"}, kNeedsArgument},
      {{"show", "interface", "counters", "fec", "uncorrectable"},
       kNeedsArgument},
      {{"show", "interface", "phy", "rx-status"}, kNeedsArgument},
      {{"show", "interface", "prbs"}, kNeedsArgument},
      {{"show", "interface", "transceiver", "eeprom"}, kNeedsArgument},
      {{"show", "interface", "transceiver", "eeprom", "dump"}, kNeedsArgument},
      {{"show", "openr", "advertised-routes", "post-area-policy"},
       kNeedsArgument},
      {{"show", "openr", "advertised-routes", "post-area-policy", "prefix"},
       kNeedsArgument},
      {{"show", "openr", "received-routes", "area"}, kNeedsArgument},
      {{"show", "openr", "received-routes", "node"}, kNeedsArgument},
      {{"show", "transceiver", "loopback"}, kNeedsArgument},

      {{"show", "bgp", "rib-policy", "change-history"}, kLocalOnly},
      {{"show", "bgp", "rib-policy", "change-history", "cps"}, kLocalOnly},
      {{"show", "bgp", "rib-policy", "change-history", "crf"}, kLocalOnly},
      {{"show", "l2"}, kLocalOnly},
      {{"show", "reboot-history"}, kLocalOnly},

      {{"show", "config", "history", "agent"}, kShellsOut},
      {{"show", "config", "history", "bgp"}, kShellsOut},
      {{"show", "debugdump", "vendor"}, kShellsOut},
      {{"show", "techsupport"}, kShellsOut},

      {{"show", "vip", "fib"}, kServiceRouterOnly},
      {{"show", "vip", "injectors"}, kServiceRouterOnly},
      {{"show", "vip", "prefixes"}, kServiceRouterOnly},
      {{"show", "vip", "summary"}, kServiceRouterOnly},

      // TODO: `help` with no topic calls exit(EINVAL) instead of
      // utils::commandExit(), which ends any process that runs it in-process.
      {{"help"}, "calls exit() directly"},
      // TODO: exits 0 and prints an empty table when the agent is down; the
      // errors go only to the log.
      {{"show", "fb303-counters"}, "exits 0 when the agent is down"},
      // TODO: exits 0 and reports an empty table when every FSDB and BMC query
      // fails. The BMC fallback also resolves "<host>-oob" through DNS.
      {{"show", "environment", "sensor"}, "exits 0 when FSDB and BMC are down"},
      // TODO: exits 0 with an empty output when the agent and qsfp_service
      // are down.
      {{"show", "interface", "phy"}, "exits 0 when the agent is down"},
      // TODO: exits 0 and prints an empty table when the agent is down.
      {{"show", "port", "cable-length"}, "exits 0 when the agent is down"},
      // TODO: exits 0 and prints "Drained Ports: None" when the agent and the
      // local drainer are down.
      {{"show", "state", "drain"}, "exits 0 when its backends are down"},
  };
  return exclusions;
}

void collectReadCommands(
    const Command& cmd,
    CommandPath path,
    std::set<CommandPath>& out) {
  path.push_back(cmd.name);
  if (cmd.commandHandler &&
      cmd.commandHandler->mode() == CliReadWriteMode::CLI_MODE_READ) {
    out.insert(path);
  }
  for (const auto& child : cmd.subcommands) {
    collectReadCommands(child, path, out);
  }
}

std::set<CommandPath> registeredReadCommands() {
  const auto cmds = utils::registeredCommands(/* readOnly = */ true);
  std::set<CommandPath> paths;
  for (const auto& root :
       mergeCommandTrees({cmds.cmdTree, cmds.additionalCmdTree})) {
    collectReadCommands(root, {root.verb}, paths);
  }
  for (const auto& special : cmds.specialCmds) {
    collectReadCommands(special, {}, paths);
  }
  return paths;
}

std::vector<CommandPath> sweptReadCommands() {
  std::vector<CommandPath> swept;
  std::ranges::copy_if(
      registeredReadCommands(),
      std::back_inserter(swept),
      [](const CommandPath& path) {
        return !sweepExclusions().contains(path);
      });
  return swept;
}

std::string testName(const TestParamInfo<CommandPath>& info) {
  auto name = folly::join("_", info.param);
  std::ranges::replace_if(
      name, [](unsigned char c) { return !std::isalnum(c); }, '_');
  return name;
}

void pointEveryServiceAt(int port) {
  auto options = CmdGlobalOptions::getInstance();
  options->setAgentThriftPort(port);
  options->setHwAgentThriftPort(0, port);
  options->setHwAgentThriftPort(1, port);
  options->setQsfpThriftPort(port);
  options->setFsdbThriftPort(port);
  options->setBgpThriftPort(port);
  options->setBgpStreamThriftPort(port);
  options->setSmcThriftPort(port);
  options->setOpenrThriftPort(port);
  options->setCoopThriftPort(port);
  options->setVipThriftPort(port);
  options->setTeAgentThriftPort(port);
  options->setTeSrv6AgentThriftPort(port);
  options->setLedThriftPort(port);
  options->setMkaThriftPort(port);
  options->setRackmonThriftPort(port);
  options->setSensorServiceThriftPort(port);
  options->setFanServiceThriftPort(port);
  options->setDataCorralServiceThriftPort(port);
  options->setLocalDrainerThriftPort(port);
  options->setBmcHttpPort(port);
}

void expectFailsWith(const CliResult& result, std::string_view error) {
  EXPECT_EQ(result.exitCode, 1);
  EXPECT_THAT(result.stderr, HasSubstr(error));
  EXPECT_EQ(result.stdout, "");
}

constexpr std::string_view kInjectedError = "injected backend error";

thrift::FbossBaseError fbossError() {
  return thrift::FbossBaseError(std::string(kInjectedError));
}

} // namespace

class ReadCommandErrorPathTest : public TestWithParam<CommandPath> {
 public:
  void SetUp() override {
    pointEveryServiceAt(refusingPort_.port());
  }

 private:
  RefusingPort refusingPort_;
};

TEST_P(ReadCommandErrorPathTest, failsWhenBackendIsDown) {
  expectFailsWith(runCli(GetParam()), "Connection refused");
}

INSTANTIATE_TEST_SUITE_P(
    AllReadCommands,
    ReadCommandErrorPathTest,
    ValuesIn(sweptReadCommands()),
    testName);

TEST(ReadCommandErrorPathSweepTest, exclusionsAreRegisteredReadCommands) {
  const auto registered = registeredReadCommands();
  for (const auto& [path, reason] : sweepExclusions()) {
    EXPECT_TRUE(registered.contains(path)) << folly::join(" ", path);
  }
}

class ReadCommandThriftErrorTest : public CmdHandlerTestBase {
 public:
  void SetUp() override {
    CmdHandlerTestBase::SetUp();
    setupMockedAgentServer();
  }
};

TEST_F(ReadCommandThriftErrorTest, showTransceiver) {
  EXPECT_CALL(getMockAgent(), getAllPortInfo(_))
      .WillRepeatedly(Throw(fbossError()));

  expectFailsWith(runCli({"show", "transceiver"}), kInjectedError);
}

TEST_F(ReadCommandThriftErrorTest, showInterface) {
  EXPECT_CALL(getMockAgent(), getAllPortInfo(_))
      .WillRepeatedly(Throw(fbossError()));

  expectFailsWith(runCli({"show", "interface"}), kInjectedError);
}

TEST_F(ReadCommandThriftErrorTest, showBgpSummary) {
  setupMockedBgpServer();
  EXPECT_CALL(getMockBgp(), getBgpSessions(_))
      .WillRepeatedly(Throw(fbossError()));

  expectFailsWith(runCli({"show", "bgp", "summary"}), kInjectedError);
}

TEST_F(ReadCommandThriftErrorTest, showLldp) {
  EXPECT_CALL(getMockAgent(), getLldpNeighbors(_))
      .WillRepeatedly(Throw(fbossError()));

  expectFailsWith(runCli({"show", "lldp"}), kInjectedError);
}

TEST_F(ReadCommandThriftErrorTest, showPort) {
  EXPECT_CALL(getMockAgent(), getAllPortInfo(_))
      .WillRepeatedly(Throw(fbossError()));

  expectFailsWith(runCli({"show", "port"}), kInjectedError);
}

TEST_F(ReadCommandThriftErrorTest, showInterfaceFlaps) {
  EXPECT_CALL(getMockAgent(), async_eb_getRegexCounters(_, _))
      .WillRepeatedly(
          [](auto callback, Unused) { callback->exception(fbossError()); });

  expectFailsWith(runCli({"show", "interface", "flaps"}), kInjectedError);
}

TEST_F(ReadCommandThriftErrorTest, showInterfaceErrors) {
  EXPECT_CALL(getMockAgent(), getAllPortInfo(_))
      .WillRepeatedly(Throw(fbossError()));

  expectFailsWith(runCli({"show", "interface", "errors"}), kInjectedError);
}

TEST_F(ReadCommandThriftErrorTest, showInterfaceStatus) {
  EXPECT_CALL(getMockAgent(), getAllPortInfo(_))
      .WillRepeatedly(Throw(fbossError()));

  expectFailsWith(runCli({"show", "interface", "status"}), kInjectedError);
}

TEST_F(ReadCommandThriftErrorTest, showFsdbSubscribers) {
  setupMockedFsdbServer();
  fsdb::FsdbException error;
  error.message() = kInjectedError;
  EXPECT_CALL(getMockFsdb(), sync_getAllOperSubscriberInfos(_))
      .WillRepeatedly(Throw(error));

  // TODO: FsdbException has no @thrift.ExceptionMessage, so the CLI prints
  // only the exception type and drops the server's message.
  expectFailsWith(runCli({"show", "fsdb", "subscribers"}), "FsdbException");
}

TEST_F(ReadCommandThriftErrorTest, showHardware) {
  EXPECT_CALL(getMockAgent(), getProductInfo(_))
      .WillRepeatedly(Throw(fbossError()));

  expectFailsWith(runCli({"show", "hardware"}), kInjectedError);
}

} // namespace facebook::fboss
