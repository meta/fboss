// Copyright (c) Meta Platforms, Inc. and affiliates.

/**
 * Smoke test for every registered read command.
 *
 * Walks the read-only command tree (the commands fboss2-readonly registers)
 * and generates one test case per runnable command, named after its path
 * (e.g. AllReadCommands/ReadCommandSmokeTest.Runs/show_interface_counters).
 * Each case runs the command with no positional argument and --fmt json and
 * expects exit code 0 and a JSON object keyed by "localhost". For a curated
 * set of agent commands the per-host value must also round-trip through the
 * command's RetType.
 *
 * A case is skipped, with the reason in the skip message, when the command:
 * - streams until interrupted, needs the BMC (a separate host), needs a
 *   Task/SEV justification, writes dumps, or is known not to work here
 *   (kNeverRun);
 * - cannot run without a positional argument or a subcommand (a required
 *   CLI11 positional, an argument type that rejects an empty list,
 *   kNeedsArgument or kNeedsSubcommand);
 * - needs /etc/coop to be a git repository and it is not;
 * - needs a service other than the agent and nothing listens on that
 *   service's thrift port (kBackends). The port is probed, so a switch that
 *   runs the service still runs the command;
 * - needs a VOQ or FABRIC switch and the agent reports none
 *   (kVoqOrFabricOnly);
 * - needs an agent RPC that the agent serves only in mono mode, and the agent
 *   runs in multi-switch mode (kMonolithicOnly).
 *
 * Requirements:
 * - FBOSS agent must be running. Only read commands run; nothing is
 *   configured.
 */

#include <CLI/App.hpp>
#include <CLI/CLI.hpp>
#include <fmt/format.h>
#include <folly/ScopeGuard.h>
#include <folly/SocketAddress.h>
#include <folly/String.h>
#include <folly/json/dynamic.h>
#include <folly/json/json.h>
#include <gtest/gtest.h>
#include <sys/socket.h>
#include <thrift/lib/cpp2/protocol/Serializer.h>
#include <unistd.h>
#include <algorithm>
#include <cctype>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <functional>
#include <initializer_list>
#include <map>
#include <optional>
#include <ostream>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "fboss/agent/gen-cpp2/switch_config_types.h"
#include "fboss/agent/if/gen-cpp2/FbossCtrl.h"
#include "fboss/agent/if/gen-cpp2/FbossCtrlAsyncClient.h"
#include "fboss/cli/fboss2/CmdGlobalOptions.h"
#include "fboss/cli/fboss2/CmdList.h"
#include "fboss/cli/fboss2/CmdSubcommands.h"
#include "fboss/cli/fboss2/commands/show/acl/CmdShowAcl.h"
#include "fboss/cli/fboss2/commands/show/aggregateport/CmdShowAggregatePort.h"
#include "fboss/cli/fboss2/commands/show/arp/CmdShowArp.h"
#include "fboss/cli/fboss2/commands/show/interface/CmdShowInterface.h"
#include "fboss/cli/fboss2/commands/show/interface/counters/CmdShowInterfaceCounters.h"
#include "fboss/cli/fboss2/commands/show/interface/errors/CmdShowInterfaceErrors.h"
#include "fboss/cli/fboss2/commands/show/lldp/CmdShowLldp.h"
#include "fboss/cli/fboss2/commands/show/mac/CmdShowMacDetails.h"
#include "fboss/cli/fboss2/commands/show/ndp/CmdShowNdp.h"
#include "fboss/cli/fboss2/commands/show/port/CmdShowPort.h"
#include "fboss/cli/fboss2/commands/show/product/CmdShowProduct.h"
#include "fboss/cli/fboss2/commands/show/route/CmdShowRoute.h"
#include "fboss/cli/fboss2/commands/show/route/CmdShowRouteSummary.h"
#include "fboss/cli/fboss2/test/integration_test/Fboss2IntegrationTest.h"
#include "fboss/cli/fboss2/utils/CLIParserUtils.h"
#include "fboss/cli/fboss2/utils/CmdClientUtils.h"
#include "fboss/cli/fboss2/utils/CmdClientUtilsCommon.h"
#include "fboss/cli/fboss2/utils/CmdInitUtils.h"
#include "fboss/cli/fboss2/utils/CmdUtilsCommon.h"
#include "fboss/cli/fboss2/utils/HostInfo.h"

using namespace facebook::fboss;

namespace {

constexpr auto kHost = "localhost";

struct ReadCommand {
  std::vector<std::string> path;
  // Argument types of this command and of every ancestor that has a handler;
  // the ancestors' positional arguments are parsed for this command too.
  std::vector<utils::ObjectArgTypeId> argTypes;

  std::string pathStr() const {
    return folly::join(" ", path);
  }
};

void PrintTo(const ReadCommand& cmd, std::ostream* os) {
  *os << cmd.pathStr();
}

bool hasPrefix(std::string_view path, std::string_view prefix) {
  return path == prefix ||
      (path.size() > prefix.size() && path.starts_with(prefix) &&
       path[prefix.size()] == ' ');
}

// Commands this suite never runs, whatever the switch has.
const std::map<std::string_view, std::string_view>& kNeverRun() {
  static const std::map<std::string_view, std::string_view> kSkips = {
      {"show bmc info", "needs the BMC REST API on a separate host"},
      {"show environment", "needs the BMC REST API on a separate host"},
      {"show hardware", "needs the BMC REST API on a separate host"},
      {"show debugdump vendor",
       "needs a Task/SEV reason and runs privileged vendor shell commands"},
      {"show techsupport",
       "runs privileged shell commands through the Monitor service; its "
       "agent queries are covered by the individual commands"},
      {"show bgp techsupport",
       "bundles other bgp commands and shell output; covered by the "
       "individual commands"},
      {"show sdk dump", "makes the SDK write a dump file on the switch"},
      {"show sdk agent", "makes the SDK write a dump file on the switch"},
      {"show teflow",
       "the agent no longer serves TE flows; the command reports that it is "
       "no longer supported"},
  };
  return kSkips;
}

// Commands that only print usage, or fail, without a positional argument.
// Matched by path prefix.
const std::map<std::string_view, std::string_view>& kNeedsArgument() {
  static const std::map<std::string_view, std::string_view> kSkips = {
      {"show bgp neighbors advertised", "needs a neighbor address"},
      {"show bgp neighbors received", "needs a neighbor address"},
      {"show bgp neighbors session-id", "needs a session ID"},
      {"show bgp neighbors-by-name", "needs a neighbor name regex"},
      {"show bgp rib-policy criteria", "needs a prefix"},
      {"show bgp stream subscriber", "needs a subscriber ID"},
      {"show bgp table community", "needs a community"},
      {"show bgp table more-specifics", "needs a prefix"},
      {"show bgp table prefix", "needs a prefix"},
      {"show fabric inputBalance", "needs destination switch names"},
      {"show interface phy rx-status", "needs an interface"},
      {"show interface prbs state",
       "needs an interface; with none it fails on the first port without "
       "PRBS state"},
      {"show interface prbs stats",
       "needs an interface; with none it fails on the first port without "
       "PRBS stats"},
      {"show interface transceiver eeprom",
       "needs one port and an EEPROM page, offset and length"},
      {"show transceiver loopback", "needs a port"},
  };
  return kSkips;
}

// Commands whose own handler only reports that a subcommand is needed.
// Matched exactly: their subcommands do run.
const std::set<std::string_view>& kNeedsSubcommand() {
  static const std::set<std::string_view> kPaths = {
      "show dsf",
      "show interface prbs",
  };
  return kPaths;
}

// Commands the agent rejects unless a switch is VOQ or FABRIC. Matched by
// path prefix.
const std::vector<std::string_view>& kVoqOrFabricOnly() {
  static const std::vector<std::string_view> kPaths = {
      "show dsf subscription",
      "show dsfnodes",
      "show fabric reachability",
      "show fabric topology",
  };
  return kPaths;
}

// Commands whose agent RPC is served only when the agent runs in mono mode
// (SwSwitch and HwSwitch in one process). In multi-switch mode the agent
// rejects the call. Matched by path prefix.
const std::map<std::string_view, std::string_view>& kMonolithicOnly() {
  static const std::map<std::string_view, std::string_view> kSkips = {
      {"show flowlet",
       "the agent serves getAllEcmpDetails only in mono mode "
       "(ThriftHandler::getAllEcmpDetails), and this agent runs in "
       "multi-switch mode"},
  };
  return kSkips;
}

// Argument types whose parser throws when the argument list is empty.
const std::set<utils::ObjectArgTypeId>& kArgTypesRejectingEmpty() {
  static const std::set<utils::ObjectArgTypeId> kTypes = {
      utils::ObjectArgTypeId::OBJECT_ARG_TYPE_LINK_DIRECTION,
      utils::ObjectArgTypeId::OBJECT_ARG_TYPE_PORT_STATE,
      utils::ObjectArgTypeId::OBJECT_ARG_TYPE_PRBS_STATE,
      utils::ObjectArgTypeId::OBJECT_ARG_TYPE_VLAN_ID,
  };
  return kTypes;
}

struct Backend {
  std::string_view name;
  std::function<int()> port;
  // Command path prefixes that cannot run without this service. Commands
  // that tolerate its absence (e.g. "show port" or "show interface phy"
  // without qsfp_service) are left out.
  std::vector<std::string_view> commands;
};

const std::vector<Backend>& kBackends() {
  static const std::vector<Backend> kList = {
      {"qsfp_service",
       [] { return CmdGlobalOptions::getInstance()->getQsfpThriftPort(); },
       {"show interface capabilities",
        "show interface counters mka",
        "show interface phymap",
        "show interface status",
        "show interface transceiver",
        "show transceiver",
        "show version qsfp"}},
      {"fsdb",
       [] { return CmdGlobalOptions::getInstance()->getFsdbThriftPort(); },
       {"show fsdb", "show version fsdb"}},
      {"bgpd",
       [] { return CmdGlobalOptions::getInstance()->getBgpThriftPort(); },
       {"show bgp", "show config running bgp", "show version bgp"}},
      {"openr",
       [] { return CmdGlobalOptions::getInstance()->getOpenrThriftPort(); },
       {"show openr", "show version openr"}},
      {"coop",
       [] { return CmdGlobalOptions::getInstance()->getCoopThriftPort(); },
       {"show config patchers",
        "show config version",
        "show interface access-policy",
        "show version coop"}},
      {"mka_service",
       [] { return CmdGlobalOptions::getInstance()->getMkaThriftPort(); },
       {"show interface phymap", "show mka", "show version mka"}},
      {"rackmon",
       [] { return CmdGlobalOptions::getInstance()->getRackmonThriftPort(); },
       {"show version rackmon"}},
      {"sensor_service",
       [] {
         return CmdGlobalOptions::getInstance()->getSensorServiceThriftPort();
       },
       {"show version sensors"}},
      {"data_corral_service",
       [] {
         return CmdGlobalOptions::getInstance()
             ->getDataCorralServiceThriftPort();
       },
       {"show version data_corral"}},
      {"led_service",
       [] { return CmdGlobalOptions::getInstance()->getLedThriftPort(); },
       {"show version led"}},
      {"te_srv6_agent",
       [] {
         return CmdGlobalOptions::getInstance()->getTeSrv6AgentThriftPort();
       },
       {"show te_srv6_agent", "show version te_srv6_agent"}},
      {"vip_injector",
       [] { return CmdGlobalOptions::getInstance()->getVipInjectorPort(); },
       {"show vip"}},
      {"drainer",
       [] {
         return CmdGlobalOptions::getInstance()->getLocalDrainerThriftPort();
       },
       {"show state drain"}},
      {"smcproxy",
       [] { return CmdGlobalOptions::getInstance()->getSmcThriftPort(); },
       {"show amifboss"}},
  };
  return kList;
}

// Whether something accepts TCP connections on the address the CLI uses for
// localhost.
bool isListening(int port) {
  const folly::SocketAddress addr(HostInfo(kHost).getIp(), port);
  sockaddr_storage storage{};
  const auto len = addr.getAddress(&storage);
  const int fd = ::socket(addr.getFamily(), SOCK_STREAM | SOCK_CLOEXEC, 0);
  if (fd < 0) {
    return false;
  }
  SCOPE_EXIT {
    ::close(fd);
  };
  return ::connect(fd, reinterpret_cast<const sockaddr*>(&storage), len) == 0;
}

bool needsBackend(const Backend& backend, const std::string& path) {
  return std::any_of(
      backend.commands.begin(),
      backend.commands.end(),
      [&](std::string_view prefix) { return hasPrefix(path, prefix); });
}

std::optional<std::string> missingBackend(const std::string& path) {
  for (const auto& backend : kBackends()) {
    if (!needsBackend(backend, path)) {
      continue;
    }
    const int port = backend.port();
    if (!isListening(port)) {
      return fmt::format(
          "needs {}, and nothing listens on port {}", backend.name, port);
    }
  }
  return std::nullopt;
}

std::optional<std::string> lookup(
    const std::map<std::string_view, std::string_view>& skips,
    const std::string& path) {
  for (const auto& [prefix, reason] : skips) {
    if (hasPrefix(path, prefix)) {
      return std::string(reason);
    }
  }
  return std::nullopt;
}

// Builds the command tree on its own CLI::App and CmdSubcommands, so looking
// at it registers nothing on the process-wide option singletons.
bool hasRequiredPositional(const std::vector<std::string>& path) {
  const auto cmds = utils::registeredCommands(/* readOnly = */ true);
  CLI::App app;
  CmdSubcommands().init(
      app,
      cmds.cmdTree,
      cmds.additionalCmdTree,
      cmds.specialCmds,
      VerbRegistration::kOnlyUsed);
  CLI::App* cmd = &app;
  for (const auto& token : path) {
    cmd = utils::getSubcommandIf(*cmd, token);
    if (cmd == nullptr) {
      return false;
    }
  }
  const auto options = cmd->get_options(
      [](const CLI::Option* opt) { return opt->get_positional(); });
  return std::any_of(options.begin(), options.end(), [](const auto* opt) {
    return opt->get_required();
  });
}

std::optional<std::string> argumentSkipReason(const ReadCommand& cmd) {
  const auto path = cmd.pathStr();
  if (kNeedsSubcommand().count(path)) {
    return std::string("needs a subcommand; on its own it only says so");
  }
  if (auto reason = lookup(kNeedsArgument(), path)) {
    return fmt::format("needs a positional argument: {}", *reason);
  }
  for (const auto argType : cmd.argTypes) {
    if (kArgTypesRejectingEmpty().count(argType)) {
      return fmt::format(
          "needs a positional argument (ObjectArgTypeId {} rejects an empty "
          "list)",
          static_cast<int>(argType));
    }
  }
  if (hasRequiredPositional(cmd.path)) {
    return std::string("needs a positional argument (required by CLI11)");
  }
  return std::nullopt;
}

bool hasVoqOrFabricSwitch() {
  auto client =
      utils::createClient<apache::thrift::Client<FbossCtrl>>(HostInfo(kHost));
  std::map<int64_t, cfg::SwitchInfo> switchInfos;
  client->sync_getSwitchIdToSwitchInfo(switchInfos);
  return std::any_of(
      switchInfos.begin(), switchInfos.end(), [](const auto& idAndInfo) {
        const auto type = *idAndInfo.second.switchType();
        return type == cfg::SwitchType::VOQ || type == cfg::SwitchType::FABRIC;
      });
}

std::optional<std::string> skipReason(const ReadCommand& cmd) {
  const auto path = cmd.pathStr();
  if (cmd.path.front() == "stream") {
    return std::string("streams until interrupted");
  }
  if (auto reason = lookup(kNeverRun(), path)) {
    return reason;
  }
  if (auto reason = argumentSkipReason(cmd)) {
    return reason;
  }
  if (hasPrefix(path, "show config history") &&
      !std::filesystem::exists("/etc/coop/.git")) {
    return std::string("needs /etc/coop to be a git repository");
  }
  if (auto reason = missingBackend(path)) {
    return reason;
  }
  if (std::any_of(
          kVoqOrFabricOnly().begin(),
          kVoqOrFabricOnly().end(),
          [&](std::string_view prefix) { return hasPrefix(path, prefix); }) &&
      !hasVoqOrFabricSwitch()) {
    return std::string("needs a VOQ or FABRIC switch; this switch has none");
  }
  if (auto reason = lookup(kMonolithicOnly(), path);
      reason && utils::isMultiSwitchEnabled(HostInfo(kHost))) {
    return reason;
  }
  return std::nullopt;
}

template <typename CmdT>
void expectRoundTripsThroughRetType(const folly::dynamic& hostValue) {
  using RetType = typename CmdT::RetType;
  RetType model;
  apache::thrift::SimpleJSONSerializer::deserialize(
      folly::toJson(hostValue), model);
  EXPECT_EQ(
      folly::parseJson(
          apache::thrift::SimpleJSONSerializer::serialize<std::string>(model)),
      hostValue);
}

using RetTypeCheck = std::function<void(const folly::dynamic&)>;

const std::map<std::string, RetTypeCheck>& kRetTypeChecks() {
  static const std::map<std::string, RetTypeCheck> kChecks = {
      {"show acl", expectRoundTripsThroughRetType<CmdShowAcl>},
      {"show aggregate-port",
       expectRoundTripsThroughRetType<CmdShowAggregatePort>},
      {"show arp", expectRoundTripsThroughRetType<CmdShowArp>},
      {"show interface", expectRoundTripsThroughRetType<CmdShowInterface>},
      {"show interface counters",
       expectRoundTripsThroughRetType<CmdShowInterfaceCounters>},
      {"show interface errors",
       expectRoundTripsThroughRetType<CmdShowInterfaceErrors>},
      {"show lldp", expectRoundTripsThroughRetType<CmdShowLldp>},
      {"show mac details", expectRoundTripsThroughRetType<CmdShowMacDetails>},
      {"show ndp", expectRoundTripsThroughRetType<CmdShowNdp>},
      {"show port", expectRoundTripsThroughRetType<CmdShowPort>},
      {"show product", expectRoundTripsThroughRetType<CmdShowProduct>},
      {"show route", expectRoundTripsThroughRetType<CmdShowRoute>},
      {"show route summary",
       expectRoundTripsThroughRetType<CmdShowRouteSummary>},
  };
  return kChecks;
}

template <typename CmdT>
void collect(
    const CmdT& cmd,
    std::vector<std::string> path,
    std::vector<utils::ObjectArgTypeId> argTypes,
    std::map<std::string, ReadCommand>& out) {
  path.push_back(cmd.name);
  if (cmd.commandHandler) {
    if (cmd.argTypeHandler) {
      argTypes.push_back((*cmd.argTypeHandler)());
    }
    ReadCommand readCmd{path, argTypes};
    auto key = readCmd.pathStr();
    out.emplace(std::move(key), std::move(readCmd));
  }
  for (const auto& sub : cmd.subcommands) {
    collect(sub, path, argTypes, out);
  }
}

std::vector<ReadCommand> registeredReadCommands() {
  const auto cmds = utils::registeredCommands(/* readOnly = */ true);
  // Keyed by path: a command registered in both trees (e.g. "show port")
  // is run once.
  std::map<std::string, ReadCommand> byPath;
  for (const auto* tree : {&cmds.cmdTree, &cmds.additionalCmdTree}) {
    for (const auto& root : *tree) {
      collect(root, {root.verb}, {}, byPath);
    }
  }
  std::vector<ReadCommand> result;
  result.reserve(byPath.size());
  for (auto& [_, cmd] : byPath) {
    result.push_back(std::move(cmd));
  }
  return result;
}

std::string testName(const ::testing::TestParamInfo<ReadCommand>& info) {
  auto name = folly::join("_", info.param.path);
  std::replace_if(
      name.begin(),
      name.end(),
      [](unsigned char c) { return !std::isalnum(c); },
      '_');
  return name;
}

} // namespace

class ReadCommandSmokeTest : public Fboss2IntegrationTest,
                             public ::testing::WithParamInterface<ReadCommand> {
};

TEST_P(ReadCommandSmokeTest, Runs) {
  const auto& cmd = GetParam();
  if (auto reason = skipReason(cmd)) {
    GTEST_SKIP() << cmd.pathStr() << ": " << *reason;
  }

  auto result = runCli(cmd.path);
  ASSERT_EQ(result.exitCode, 0) << cmd.pathStr() << " failed:\n"
                                << result.stderr;

  folly::dynamic json;
  try {
    json = folly::parseJson(result.stdout);
  } catch (const std::exception& e) {
    FAIL() << cmd.pathStr() << " printed invalid JSON (" << e.what() << "):\n"
           << result.stdout;
  }
  ASSERT_TRUE(json.isObject()) << result.stdout;
  ASSERT_EQ(json.size(), 1) << result.stdout;
  ASSERT_TRUE(json.count(kHost)) << result.stdout;

  auto check = kRetTypeChecks().find(cmd.pathStr());
  if (check != kRetTypeChecks().end()) {
    check->second(json[kHost]);
  }
}

INSTANTIATE_TEST_SUITE_P(
    AllReadCommands,
    ReadCommandSmokeTest,
    ::testing::ValuesIn(registeredReadCommands()),
    testName);
