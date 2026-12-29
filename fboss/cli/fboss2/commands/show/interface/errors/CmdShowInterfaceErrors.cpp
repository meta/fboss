/*
 *  Copyright (c) 2004-present, Facebook, Inc.
 *  All rights reserved.
 *
 *  This source code is licensed under the BSD-style license found in the
 *  LICENSE file in the root directory of this source tree. An additional grant
 *  of patent rights can be found in the PATENTS file in the same directory.
 *
 */

#include "fboss/cli/fboss2/commands/show/interface/errors/CmdShowInterfaceErrors.h"
#include "fboss/cli/fboss2/CmdHandler.cpp"

#include <fmt/format.h>
#include <folly/MapUtil.h>
#include <algorithm>
#include <iostream>
#include <optional>
#include <unordered_set>

#include "fboss/agent/hw/StatsConstants.h"
#include "fboss/cli/fboss2/utils/CmdUtils.h"
#include "fboss/cli/fboss2/utils/Table.h"

namespace facebook::fboss {

namespace {

std::string rateCounterKey(
    const std::string& portName,
    folly::StringPiece statName) {
  return fmt::format("{}.{}.rate.60", portName, statName);
}

// Reads the agent's 60 second fb303 discard rates for the queried ports. A
// failed read leaves the rates unavailable rather than failing the command.
std::map<std::string, int64_t> queryDiscardRates(
    const HostInfo& hostInfo,
    const std::map<int32_t, facebook::fboss::PortInfoThrift>& portCounters,
    const std::vector<std::string>& queriedIfs) {
  const std::unordered_set<std::string> queriedSet(
      queriedIfs.begin(), queriedIfs.end());
  std::vector<std::string> keys;
  for (const auto& [_, portInfo] : portCounters) {
    const auto& portName = *portInfo.name();
    if (queriedSet.empty() || queriedSet.contains(portName)) {
      keys.push_back(rateCounterKey(portName, kInDiscards()));
      keys.push_back(rateCounterKey(portName, kInAclDiscards()));
    }
  }
  if (keys.empty()) {
    return {};
  }
  try {
    return utils::sumAgentFb303Counters(hostInfo, keys);
  } catch (const std::exception& e) {
    std::cerr << "Discard rates unavailable: " << e.what() << std::endl;
    return {};
  }
}

void fillDiscardSplit(
    cli::ErrorCounters& counter,
    const facebook::fboss::HwPortStats* hwPortStats,
    const std::map<std::string, int64_t>& discardRates) {
  const auto& portName = *counter.interfaceName();
  const auto aclDiscards = hwPortStats
      ? hwPortStats->inAclDiscards_().to_optional()
      : std::optional<int64_t>();
  if (aclDiscards) {
    cli::InputDiscardSplit split;
    split.aclDiscards() = *aclDiscards;
    split.otherDiscards() =
        std::max<int64_t>(0, *counter.inputDiscards() - *aclDiscards);
    counter.inputDiscardSplit() = std::move(split);
  }

  const auto discardsRate = folly::get_optional(
      discardRates, rateCounterKey(portName, kInDiscards()));
  if (!discardsRate) {
    return;
  }
  cli::InputDiscardRates rates;
  rates.discards() = *discardsRate;
  const auto aclDiscardsRate = folly::get_optional(
      discardRates, rateCounterKey(portName, kInAclDiscards()));
  if (aclDiscards && aclDiscardsRate) {
    rates.aclDiscards() = *aclDiscardsRate;
    rates.otherDiscards() =
        std::max<int64_t>(0, *discardsRate - *aclDiscardsRate);
  }
  counter.inputDiscardRates() = std::move(rates);
}

cli::InputDiscardSplit makeDiscardSplit(int64_t acl, int64_t other) {
  cli::InputDiscardSplit split;
  split.aclDiscards() = acl;
  split.otherDiscards() = other;
  return split;
}

cli::InputDiscardRates makeDiscardRates(int64_t acl, int64_t other) {
  cli::InputDiscardRates rates;
  rates.discards() = acl + other;
  rates.aclDiscards() = acl;
  rates.otherDiscards() = other;
  return rates;
}

} // namespace

CmdShowInterfaceErrors::RetType CmdShowInterfaceErrors::queryClient(
    const HostInfo& hostInfo,
    const std::vector<std::string>& queriedIfs) {
  auto client =
      utils::createClient<apache::thrift::Client<FbossCtrl>>(hostInfo);

  std::map<int32_t, facebook::fboss::PortInfoThrift> portCounters;
  client->sync_getAllPortInfo(portCounters);
  std::map<std::string, facebook::fboss::HwPortStats> hwPortStats;
  client->sync_getHwPortStats(hwPortStats);

  return createModel(
      portCounters,
      hwPortStats,
      queryDiscardRates(hostInfo, portCounters, queriedIfs),
      queriedIfs);
}

CmdShowInterfaceErrors::RetType CmdShowInterfaceErrors::createModel(
    const std::map<int32_t, facebook::fboss::PortInfoThrift>& portCounters,
    const std::map<std::string, facebook::fboss::HwPortStats>& hwPortStats,
    const std::map<std::string, int64_t>& discardRates,
    const std::vector<std::string>& queriedIfs) {
  utils::validatePortNames(queriedIfs, utils::getPortNames(portCounters));
  RetType ret;

  std::unordered_set<std::string> queriedSet(
      queriedIfs.begin(), queriedIfs.end());

  for (const auto& port : portCounters) {
    auto portInfo = port.second;
    if (queriedIfs.size() == 0 || queriedSet.count(portInfo.name().value())) {
      cli::ErrorCounters counter;

      counter.interfaceName() = portInfo.name().value();
      counter.inputErrors() = folly::copy(
          portInfo.input().value().errors().value().errors().value());
      counter.inputDiscards() = folly::copy(
          portInfo.input().value().errors().value().discards().value());
      counter.outputErrors() = folly::copy(
          portInfo.output().value().errors().value().errors().value());
      counter.outputDiscards() = folly::copy(
          portInfo.output().value().errors().value().discards().value());
      fillDiscardSplit(
          counter,
          folly::get_ptr(hwPortStats, *counter.interfaceName()),
          discardRates);

      ret.error_counters()->push_back(counter);
    }
  }

  std::sort(
      ret.error_counters()->begin(),
      ret.error_counters()->end(),
      [](cli::ErrorCounters& a, cli::ErrorCounters b) {
        return a.interfaceName().value() < b.interfaceName().value();
      });

  return ret;
}

Table::StyledCell CmdShowInterfaceErrors::stylizeCounterValue(
    int64_t counterValue) {
  return counterValue == 0
      ? Table::StyledCell(std::to_string(counterValue), Table::Style::NONE)
      : Table::StyledCell(std::to_string(counterValue), Table::Style::ERROR);
}

void CmdShowInterfaceErrors::printOutput(
    const RetType& model,
    std::ostream& out) {
  Table table;
  table.setHeader(
      {"Interface Name",
       "Input Errors",
       "Input Discards",
       "ACL Discards",
       "Other Discards",
       "ACL Discards/s",
       "Other Discards/s",
       "Output Errors",
       "Output Discards"});

  auto optionalCell = [this](const std::optional<int64_t>& value) {
    return value ? stylizeCounterValue(*value)
                 : Table::StyledCell("--", Table::Style::NONE);
  };

  for (const auto& counter : model.error_counters().value()) {
    const auto* split =
        apache::thrift::get_pointer(counter.inputDiscardSplit());
    const auto* rates =
        apache::thrift::get_pointer(counter.inputDiscardRates());
    table.addRow({
        counter.interfaceName().value(),
        stylizeCounterValue(folly::copy(counter.inputErrors().value())),
        stylizeCounterValue(folly::copy(counter.inputDiscards().value())),
        optionalCell(
            split ? std::optional<int64_t>(*split->aclDiscards())
                  : std::nullopt),
        optionalCell(
            split ? std::optional<int64_t>(*split->otherDiscards())
                  : std::nullopt),
        optionalCell(rates ? rates->aclDiscards().to_optional() : std::nullopt),
        optionalCell(
            rates ? rates->otherDiscards().to_optional() : std::nullopt),
        stylizeCounterValue(folly::copy(counter.outputErrors().value())),
        stylizeCounterValue(folly::copy(counter.outputDiscards().value())),
    });
  }
  out << table << std::endl;
}

std::string_view CmdShowInterfaceErrorsTraits::description() {
  return "Displays per-interface error and discard counters: input errors, input discards, output errors, and output discards. Input discards are split into drops by ACL rules (ACL Discards) and every other ingress drop (Other Discards), and the two /s columns give each part's rate in packets per second, averaged over the last minute from the agent's fb303 counters. Use it to spot ports dropping or corrupting traffic and to tell policy drops from forwarding drops in one run: a port whose Other Discards/s is high while ACL Discards/s stays at 0 is dropping traffic outside the ACL rules, for example after a VLAN or forwarding programming fault. The split counts are cumulative like Input Discards; if the ACL drop counter and Input Discards were last reset at different times, Other Discards stops at 0, so read the rates for a live problem. '--' means the switch does not report ACL drops for the port or its rate counters could not be read. In JSON the split and the rates are the nested inputDiscardSplit and inputDiscardRates objects, left out when unavailable; --filter and --aggregate do not apply to them.";
}

CmdShowInterfaceErrors::RetType CmdShowInterfaceErrors::sampleModel() {
  RetType model;

  cli::ErrorCounters counter1;
  counter1.interfaceName() = "eth1/1/1";
  counter1.inputErrors() = 0;
  counter1.inputDiscards() = 7;
  counter1.inputDiscardSplit() = makeDiscardSplit(7, 0);
  counter1.inputDiscardRates() = makeDiscardRates(0, 0);
  counter1.outputErrors() = 0;
  counter1.outputDiscards() = 2836;
  model.error_counters()->push_back(counter1);

  cli::ErrorCounters counter2;
  counter2.interfaceName() = "eth1/2/1";
  counter2.inputErrors() = 0;
  counter2.inputDiscards() = 1830164;
  counter2.inputDiscardSplit() = makeDiscardSplit(0, 1830164);
  counter2.inputDiscardRates() = makeDiscardRates(0, 30502);
  counter2.outputErrors() = 0;
  counter2.outputDiscards() = 84;
  model.error_counters()->push_back(counter2);

  cli::ErrorCounters counter3;
  counter3.interfaceName() = "eth1/11/1";
  counter3.inputErrors() = 0;
  counter3.inputDiscards() = 0;
  counter3.outputErrors() = 0;
  counter3.outputDiscards() = 5079;
  model.error_counters()->push_back(counter3);

  return model;
}

// Explicit template instantiation
template void
CmdHandler<CmdShowInterfaceErrors, CmdShowInterfaceErrorsTraits>::run();
template const ValidFilterMapType CmdHandler<
    CmdShowInterfaceErrors,
    CmdShowInterfaceErrorsTraits>::getValidFilters();

} // namespace facebook::fboss
