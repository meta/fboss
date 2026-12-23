/*
 *  Copyright (c) 2004-present, Meta Platforms, Inc.
 *  All rights reserved.
 *
 *  This source code is licensed under the BSD-style license found in the
 *  LICENSE file in the root directory of this source tree. An additional grant
 *  of patent rights can be found in the PATENTS file in the same directory.
 *
 */

#include "fboss/cli/fboss2/commands/show/bgp/nexthopinfo/CmdShowBgpNexthopInfo.h"

#include "fboss/cli/fboss2/CmdHandler.cpp"

#include <algorithm>
#include <map>
#include <optional>
#include <stdexcept>

#include "fboss/cli/fboss2/commands/show/bgp/CanonicalRibResolver.h"
#include "fboss/cli/fboss2/commands/show/bgp/CmdShowUtils.h"
#include "fboss/cli/fboss2/utils/CmdClientUtilsCommon.h"

namespace facebook::fboss {

namespace {
constexpr auto kCmdName = "show_bgp_nexthopinfo";

// Render an age in seconds as a compact "…ago" string.
std::string humanizeAge(int64_t seconds) {
  if (seconds < 0) {
    seconds = 0;
  }
  const int64_t days = seconds / 86400;
  seconds %= 86400;
  const int64_t hours = seconds / 3600;
  seconds %= 3600;
  const int64_t minutes = seconds / 60;
  const int64_t secs = seconds % 60;

  std::string out;
  if (days > 0) {
    out += std::to_string(days) + "d";
  }
  if (hours > 0) {
    out += std::to_string(hours) + "h";
  }
  if (minutes > 0) {
    out += std::to_string(minutes) + "m";
  }
  if (out.empty()) {
    out += std::to_string(secs) + "s";
  }
  return out + " ago";
}

// Unset age => "-"; otherwise return a compact "…ago" string.
std::string ageOrDash(const std::optional<int64_t>& ageSeconds) {
  return ageSeconds.has_value() ? humanizeAge(*ageSeconds) : "-";
}

std::string nexthopIpStr(const TNexthopInfo& entry) {
  const auto& prefixBin = *entry.next_hop()->prefix_bin();
  return folly::IPAddress::fromBinary(
             folly::ByteRange(
                 reinterpret_cast<const unsigned char*>(prefixBin.data()),
                 prefixBin.size()))
      .str();
}

// Detailed, per-nexthop "zoom" view shown when a specific IP is queried.
// Callers must handle cache misses (empty next_hop) before calling this.
void printDetailEntry(const TNexthopInfo& entry, std::ostream& out) {
  utils::Table table;
  table.setHeader({"Field", "Value"});
  table.addRow({"Nexthop", nexthopIpStr(entry)});
  if (const auto vrfId = entry.resolution_vrf_id().to_optional()) {
    table.addRow({"Resolution VRF", folly::to<std::string>(*vrfId)});
  }
  table.addRow({"Reachable", *entry.is_reachable() ? "Yes" : "No"});
  table.addRow(
      {"IGP Cost",
       entry.igp_cost().has_value() ? folly::to<std::string>(*entry.igp_cost())
                                    : "N/A"});
  table.addRow(
      {"Directly Connected",
       entry.is_connected().has_value() ? (*entry.is_connected() ? "Yes" : "No")
                                        : "Unknown"});
  table.addRow(
      {"Resolved For Selection",
       *entry.is_resolved_for_selection() ? "Yes" : "No"});
  table.addRow(
      {"Dependent Routes", folly::to<std::string>(*entry.route_count())});
  table.addRow(
      {"Last Reachability Change",
       ageOrDash(entry.last_reachability_change_age_s().to_optional())});
  table.addRow(
      {"Last IGP Cost Change",
       ageOrDash(entry.last_igp_cost_change_age_s().to_optional())});
  out << table << std::endl;
}
} // namespace

CmdShowBgpNexthopInfo::RetType CmdShowBgpNexthopInfo::queryClient(
    const HostInfo& hostInfo,
    const ObjectArgType& queriedIps) {
  using neteng::fboss::bgp::thrift::TGetNexthopInfosRequest;
  using neteng::fboss::bgp::thrift::TGetNexthopInfosResponse;

  // Without --vrf, show every nexthop; with --vrf, those used by that VRF.
  const auto vrfId = getVrfOption(kCmdName);
  auto client = utils::createClient<apache::thrift::Client<
      facebook::neteng::fboss::bgp::thrift::TBgpService>>(hostInfo);

  return runMethodWithLegacyFallback(
      [&] {
        TGetNexthopInfosRequest request;
        if (vrfId) {
          request.vrf_id() = *vrfId;
        }
        request.nexthops() = queriedIps;
        TGetNexthopInfosResponse response;
        client->sync_getNexthopInfosInVrf(response, request);

        RetType result;
        result.detailed() = !queriedIps.empty();
        if (queriedIps.empty()) {
          result.entries() = std::move(*response.entries());
          return result;
        }

        std::map<std::string, std::vector<const TNexthopInfo*>> entriesByIp;
        for (const auto& entry : *response.entries()) {
          entriesByIp[nexthopIpStr(entry)].push_back(&entry);
        }
        for (const auto& ip : queriedIps) {
          const auto entry = folly::IPAddress::validate(ip)
              ? entriesByIp.find(folly::IPAddress(ip).str())
              : entriesByIp.end();
          if (entry == entriesByIp.end()) {
            result.entries()->emplace_back();
            result.queried_nexthops()->push_back(ip);
            continue;
          }
          for (const auto* info : entry->second) {
            result.entries()->push_back(*info);
            result.queried_nexthops()->push_back(ip);
          }
        }
        return result;
      },
      [&] {
        if (vrfId.value_or(0) != 0) {
          throw std::runtime_error(
              "Target BGP daemon does not support next-hop queries in VRF " +
              std::to_string(*vrfId));
        }
        RetType result;
        result.detailed() = !queriedIps.empty();
        if (queriedIps.empty()) {
          client->sync_getNexthopInfos(*result.entries(), queriedIps);
          return result;
        }
        for (const auto& ip : queriedIps) {
          client->sync_getNexthopInfoForNexthop(
              result.entries()->emplace_back(), ip);
          result.queried_nexthops()->push_back(ip);
        }
        return result;
      });
}

void CmdShowBgpNexthopInfo::printOutput(
    const RetType& data,
    std::ostream& out) {
  if (*data.detailed()) {
    const auto& entries = *data.entries();
    const auto& queried = *data.queried_nexthops();
    for (size_t i = 0; i < entries.size(); ++i) {
      const auto& prefixBin = *entries[i].next_hop()->prefix_bin();
      if (prefixBin.empty()) {
        // Miss: name the exact address the operator queried.
        const std::string ip = i < queried.size() ? queried[i] : std::string{};
        out << "Nexthop " << ip << " not found in the nexthop cache"
            << std::endl;
        continue;
      }
      printDetailEntry(entries[i], out);
    }
    return;
  }

  utils::Table table;
  const bool showResolutionVrf = std::any_of(
      data.entries()->begin(), data.entries()->end(), [](const auto& entry) {
        return entry.resolution_vrf_id().has_value();
      });
  std::vector<utils::Table::RowData> header = {
      "Nexthop",
      "Reachable",
      "IGP Cost",
      "Resolved For Selection",
      "Dependent Routes"};
  if (showResolutionVrf) {
    header.emplace_back("Resolution VRF");
  }
  table.setHeader(header);

  size_t rows = 0;
  for (const auto& entry : *data.entries()) {
    const auto& prefixBin = *entry.next_hop()->prefix_bin();
    if (prefixBin.empty()) {
      continue;
    }

    const auto reachable = *entry.is_reachable() ? "Yes" : "No";
    const auto igpCost = entry.igp_cost().has_value()
        ? folly::to<std::string>(*entry.igp_cost())
        : "N/A";

    std::vector<utils::Table::RowData> row = {
        nexthopIpStr(entry),
        reachable,
        igpCost,
        *entry.is_resolved_for_selection() ? "Yes" : "No",
        folly::to<std::string>(*entry.route_count())};
    if (showResolutionVrf) {
      const auto vrfId = entry.resolution_vrf_id().to_optional();
      row.emplace_back(vrfId ? folly::to<std::string>(*vrfId) : "-");
    }
    table.addRow(row);
    ++rows;
  }

  if (rows == 0) {
    out << "No nexthop cache entries found" << std::endl;
    return;
  }

  out << table << std::endl;
}

std::string_view CmdShowBgpNexthopInfoTraits::description() {
  return "Displays the next hops tracked by the BGP RIB. Without --vrf it lists every tracked next hop in all VRFs, and the number of dependent BGP paths covers all VRFs. With --vrf it lists only the next hops used by paths in that route VRF, and the number of dependent BGP paths covers only that VRF. Each next hop shows its resolution VRF when the daemon supplies it. Reachable is the status reported by the resolver. Resolved for selection also requires an IGP cost unless the platform allows selection without one. With no argument it lists every tracked next hop with its reachability, IGP cost, selection state, and number of dependent BGP paths. Pass one or more addresses for a per-next-hop view that adds whether the next hop is directly connected and how long ago its reachability and IGP cost last changed; an address that is not tracked is reported by name rather than silently skipped. A next hop that is reachable but not resolved for selection is the case to look for when a path is present in 'show bgp table' yet never becomes best. If the RIB is tracking no next hops, the command prints 'No nexthop cache entries found', which is a normal state rather than an error.";
}

CmdShowBgpNexthopInfo::RetType CmdShowBgpNexthopInfo::sampleModel() {
  /*
   * Reachability, direct connection and resolved-for-selection are distinct
   * properties. igpCost and igpCostChangeAge are optional so an unresolved next
   * hop can render "N/A" without also claiming a cost changed.
   */
  auto nexthop = [](const std::string& address,
                    bool reachable,
                    bool isConnected,
                    std::optional<int32_t> igpCost,
                    bool isResolvedForSelection,
                    int64_t routeCount) {
    TNexthopInfo info;
    info.next_hop() = sampleIpPrefix(address);
    info.is_reachable() = reachable;
    if (igpCost.has_value()) {
      info.igp_cost() = *igpCost;
      info.last_igp_cost_change_age_s() = 39654;
    }
    info.is_connected() = isConnected;
    info.is_resolved_for_selection() = isResolvedForSelection;
    info.route_count() = routeCount;
    info.last_reachability_change_age_s() = 39654;
    return info;
  };

  RetType result;
  result.detailed() = false;
  result.entries() = {
      // Healthy multi-hop next hop: reachable, resolved, carrying the routes
      // that depend on it. Not directly connected, hence the non-zero cost.
      nexthop(
          "192.0.2.11",
          /*reachable=*/true,
          /*isConnected=*/false,
          /*igpCost=*/10,
          /*isResolvedForSelection=*/true,
          171),
      // Reachable without a cost, but not resolved for selection.
      nexthop(
          "192.0.2.12",
          /*reachable=*/true,
          /*isConnected=*/false,
          /*igpCost=*/std::nullopt,
          /*isResolvedForSelection=*/false,
          171),
      // Directly connected and unreachable: no IGP cost, so the cost column
      // renders "N/A" and no cost-change age is claimed.
      nexthop(
          "192.0.2.13",
          /*reachable=*/false,
          /*isConnected=*/true,
          /*igpCost=*/std::nullopt,
          /*isResolvedForSelection=*/false,
          0)};
  return result;
}

template void
CmdHandler<CmdShowBgpNexthopInfo, CmdShowBgpNexthopInfoTraits>::run();

} // namespace facebook::fboss
