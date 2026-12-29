// Copyright (c) Meta Platforms, Inc. and affiliates.
// All rights reserved.
//
// This source code is licensed under the BSD-style license found in the
// LICENSE file in the root directory of this source tree. An additional grant
// of patent rights can be found in the PATENTS file in the same directory.

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <fmt/format.h>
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
constexpr std::string_view kRejectsMissingArgument =
    "fails as an invalid argument before it queries a backend; "
    "ReadCommandMissingArgumentTest covers it";
constexpr std::string_view kLocalOnly = "reads local state only";
constexpr std::string_view kShellsOut =
    "runs shell commands, over sush2 for any host but \"localhost\"";

// Read commands the sweep does not run, and why.
const std::map<CommandPath, std::string_view>& sweepExclusions() {
  static const std::map<CommandPath, std::string_view> exclusions{
      {{"show", "bgp", "neighbors", "advertised", "post-policy"},
       kRejectsMissingArgument},
      {{"show", "bgp", "neighbors", "advertised", "pre-policy"},
       kRejectsMissingArgument},
      {{"show", "bgp", "neighbors", "advertised", "rejected"},
       kRejectsMissingArgument},
      {{"show", "bgp", "neighbors", "received", "post-policy"},
       kRejectsMissingArgument},
      {{"show", "bgp", "neighbors", "received", "pre-policy"},
       kRejectsMissingArgument},
      {{"show", "bgp", "neighbors", "received", "rejected"},
       kRejectsMissingArgument},
      {{"show", "bgp", "neighbors", "session-id"}, kRejectsMissingArgument},
      {{"show", "bgp", "neighbors-by-name"}, kRejectsMissingArgument},
      {{"show", "bgp", "neighbors-by-name", "advertised", "rejected"},
       kRejectsMissingArgument},
      {{"show", "bgp", "neighbors-by-name", "advertised", "rejected", "crf"},
       kRejectsMissingArgument},
      {{"show", "bgp", "neighbors-by-name", "received", "rejected"},
       kRejectsMissingArgument},
      {{"show", "bgp", "neighbors-by-name", "received", "rejected", "crf"},
       kRejectsMissingArgument},
      {{"show", "bgp", "rib-policy", "criteria"}, kRejectsMissingArgument},
      {{"show", "bgp", "stream", "subscriber"}, kRejectsMissingArgument},
      {{"show", "bgp", "stream", "subscriber", "post-policy"},
       kRejectsMissingArgument},
      {{"show", "bgp", "stream", "subscriber", "pre-policy"},
       kRejectsMissingArgument},
      {{"show", "bgp", "table", "community"}, kRejectsMissingArgument},
      {{"show", "bgp", "table", "more-specifics"}, kRejectsMissingArgument},
      {{"show", "bgp", "table", "prefix"}, kRejectsMissingArgument},
      {{"show", "dsf"}, kRejectsMissingArgument},
      {{"show", "fabric", "inputBalance"}, kRejectsMissingArgument},
      {{"show", "fabric", "reachability", "uncached"}, kRejectsMissingArgument},
      {{"show", "fsdb", "state"}, kNeedsArgument},
      {{"show", "fsdb", "stats"}, kNeedsArgument},
      {{"show", "interface", "counters", "fec"}, kRejectsMissingArgument},
      {{"show", "interface", "counters", "fec", "ber"},
       kRejectsMissingArgument},
      {{"show", "interface", "counters", "fec", "histogram"},
       kRejectsMissingArgument},
      {{"show", "interface", "counters", "fec", "tail"},
       kRejectsMissingArgument},
      {{"show", "interface", "counters", "fec", "uncorrectable"},
       kRejectsMissingArgument},
      {{"show", "interface", "phy", "rx-status"}, kRejectsMissingArgument},
      {{"show", "interface", "prbs"}, kRejectsMissingArgument},
      {{"show", "interface", "transceiver", "eeprom"}, kRejectsMissingArgument},
      {{"show", "interface", "transceiver", "eeprom", "dump"},
       kRejectsMissingArgument},
      {{"show", "openr", "advertised-routes", "post-area-policy"},
       kRejectsMissingArgument},
      {{"show", "openr", "advertised-routes", "post-area-policy", "prefix"},
       kRejectsMissingArgument},
      {{"show", "openr", "received-routes", "area"}, kRejectsMissingArgument},
      {{"show", "openr", "received-routes", "node"}, kRejectsMissingArgument},
      {{"show", "transceiver", "loopback"}, kRejectsMissingArgument},

      {{"show", "bgp", "rib-policy", "change-history"}, kLocalOnly},
      {{"show", "bgp", "rib-policy", "change-history", "cps"}, kLocalOnly},
      {{"show", "bgp", "rib-policy", "change-history", "crf"}, kLocalOnly},
      {{"show", "l2"}, kLocalOnly},
      {{"show", "reboot-history"}, kLocalOnly},
      {{"help"}, kLocalOnly},

      {{"show", "config", "history", "agent"}, kShellsOut},
      {{"show", "config", "history", "bgp"}, kShellsOut},
      {{"show", "debugdump", "vendor"}, kShellsOut},
      {{"show", "techsupport"}, kShellsOut},

      // On the switch itself (a loopback host), it looks up this machine's
      // hostname to find the address to ask SMC about.
      {{"show", "amifboss"}, "resolves the local hostname through DNS"},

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

std::vector<CommandPath> excludedFor(std::string_view reason) {
  std::vector<CommandPath> paths;
  for (const auto& [path, why] : sweepExclusions()) {
    if (why == reason) {
      paths.push_back(path);
    }
  }
  return paths;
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

// Run without their required argument, these commands fail before they
// contact any backend (which would also fail: every port still refuses).
class ReadCommandMissingArgumentTest : public ReadCommandErrorPathTest {};

TEST_P(ReadCommandMissingArgumentTest, failsAsInvalidArgument) {
  expectFailsWith(runCli(GetParam()), "Invalid argument: ");
  expectFailsWith(
      runCli(GetParam(), CliOutputFormat::kJson), "Invalid argument: ");
}

INSTANTIATE_TEST_SUITE_P(
    ReadCommandsNeedingAnArgument,
    ReadCommandMissingArgumentTest,
    ValuesIn(excludedFor(kRejectsMissingArgument)),
    testName);

TEST(ReadCommandErrorPathSweepTest, exclusionsAreRegisteredReadCommands) {
  const auto registered = registeredReadCommands();
  for (const auto& [path, reason] : sweepExclusions()) {
    EXPECT_TRUE(registered.contains(path)) << folly::join(" ", path);
  }
}

class CommandArgumentErrorTest : public Test {
 public:
  void SetUp() override {
    pointEveryServiceAt(refusingPort_.port());
  }

 private:
  RefusingPort refusingPort_;
};

TEST_F(CommandArgumentErrorTest, writeCommandsThatNeedASubcommand) {
  const std::vector<CommandPath> commands{
      {"clear", "interface"},
      {"clear", "interface", "eth1/1/1", "prbs"},
      {"set", "interface", "eth1/1/1"},
      {"set", "interface", "eth1/1/1", "prbs", "asic"},
      {"set", "port", "eth1/1/1"},
  };
  for (const auto& command : commands) {
    SCOPED_TRACE(folly::join(" ", command));
    expectFailsWith(
        runCli(command),
        "Invalid argument: Incomplete command, please use one of the "
        "subcommands");
  }
}

TEST_F(CommandArgumentErrorTest, malformedArguments) {
  expectFailsWith(
      runCli({"show", "bgp", "table", "prefix", "not-a-prefix"}),
      "Invalid argument: Invalid BGP prefix: not-a-prefix");
  expectFailsWith(
      runCli({"set", "sdk", "reg-dump", "maybe"}),
      "Invalid argument: Unexpected state 'maybe', expecting 'enable|disable'");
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

TEST_F(ReadCommandThriftErrorTest, showTeflowOnAgentWithoutTeFlows) {
  EXPECT_CALL(getMockAgent(), getTeFlowTableDetails(_))
      .WillRepeatedly(
          Throw(thrift::FbossBaseError("getTeFlowTableDetails is deprecated")));

  expectFailsWith(
      runCli({"show", "teflow"}), "show teflow is no longer supported");
}

TEST_F(ReadCommandThriftErrorTest, showFsdbSubscribers) {
  setupMockedFsdbServer();
  fsdb::FsdbException error;
  error.message() = kInjectedError;
  error.errorCode() = fsdb::FsdbErrorCode::ID_NOT_FOUND;
  EXPECT_CALL(getMockFsdb(), sync_getAllOperSubscriberInfos(_))
      .WillRepeatedly(Throw(error));

  expectFailsWith(
      runCli({"show", "fsdb", "subscribers"}),
      fmt::format("FsdbException ID_NOT_FOUND: {}", kInjectedError));
}

TEST_F(ReadCommandThriftErrorTest, showHardware) {
  EXPECT_CALL(getMockAgent(), getProductInfo(_))
      .WillRepeatedly(Throw(fbossError()));

  expectFailsWith(runCli({"show", "hardware"}), kInjectedError);
}

} // namespace facebook::fboss
