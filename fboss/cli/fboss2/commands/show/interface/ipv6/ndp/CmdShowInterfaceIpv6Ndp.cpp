// Copyright (c) Meta Platforms, Inc. and affiliates.

#include "fboss/cli/fboss2/commands/show/interface/ipv6/ndp/CmdShowInterfaceIpv6Ndp.h"
#include "fboss/cli/fboss2/CmdHandler.cpp"

#include <fmt/format.h>
#include <folly/IPAddress.h>
#include <folly/IPAddressV6.h>
#include <folly/MacAddress.h>
#include <folly/String.h>
#include <folly/json/dynamic.h>
#include <folly/json/json.h>
#include <thrift/lib/cpp2/protocol/Serializer.h>
#include <algorithm>
#include <set>
#include <stdexcept>
#include <utility>

#include "fboss/agent/gen-cpp2/switch_config_types.h"
#include "fboss/agent/gen-cpp2/switch_state_types.h"
#include "fboss/agent/if/gen-cpp2/FbossCtrl.h"
#include "fboss/cli/fboss2/utils/CmdClientUtilsCommon.h"
#include "fboss/cli/fboss2/utils/Table.h"

namespace facebook::fboss {

namespace {

using utils::Table;
using Subnet = std::pair<folly::IPAddressV6, uint8_t>;

std::vector<state::InterfaceFields> parseInterfaceMaps(
    const std::string& interfaceMapsJson) {
  const auto interfaceMaps = folly::parseJson(interfaceMapsJson);
  std::vector<state::InterfaceFields> interfaces;
  for (const auto& switchInterfaces : interfaceMaps.values()) {
    for (const auto& intf : switchInterfaces.values()) {
      interfaces.push_back(
          apache::thrift::SimpleJSONSerializer::deserialize<
              state::InterfaceFields>(folly::toJson(intf)));
    }
  }
  return interfaces;
}

// The prefixes IPv6RouteAdvertiser puts in RAs, in the same order: the
// subnet of every IPv6 address except /128s, the auto-generated link-local
// address included.
std::set<Subnet> getAdvertisedSubnets(const state::InterfaceFields& intf) {
  std::set<Subnet> subnets;
  for (const auto& [ip, length] : *intf.addresses()) {
    folly::IPAddress addr(ip);
    auto mask = static_cast<uint8_t>(length);
    if (!addr.isV6() || mask == 128) {
      continue;
    }
    subnets.emplace(addr.asV6().mask(mask), mask);
  }
  return subnets;
}

// IPv6RouteAdvertiser sends every prefix with the on-link and autonomous
// flags (0xc0) and the interface lifetimes.
cli::Ipv6NdpPrefixEntry makePrefixEntry(
    const cfg::NdpConfig& ndp,
    const Subnet& subnet) {
  cli::Ipv6NdpPrefixEntry prefix;
  prefix.prefix() =
      fmt::format("{}/{}", subnet.first.str(), static_cast<int>(subnet.second));
  prefix.advertise() = true;
  prefix.onLink() = true;
  prefix.autonomous() = true;
  prefix.validLifetimeSeconds() = *ndp.prefixValidLifetimeSeconds();
  prefix.preferredLifetimeSeconds() = *ndp.prefixPreferredLifetimeSeconds();
  return prefix;
}

// getAllInterfaces() reports the MAC as a string. The state's copy is the
// agent's MacAddress::u64NBO() value, so it is only a fallback for an
// interface getAllInterfaces() did not return.
folly::MacAddress getInterfaceMac(
    const state::InterfaceFields& intf,
    const InterfaceDetail* detail) {
  if (detail && !detail->mac()->empty()) {
    return folly::MacAddress(*detail->mac());
  }
  return folly::MacAddress::fromNBO(static_cast<uint64_t>(*intf.mac()));
}

cli::InterfaceIpv6NdpEntry makeInterfaceEntry(
    const state::InterfaceFields& intf,
    const InterfaceDetail* detail) {
  const auto& ndp = *intf.ndpConfig();
  cli::InterfaceIpv6NdpEntry entry;
  entry.name() = *intf.name();
  entry.interfaceId() = *intf.interfaceId();
  if (intf.vlanId()) {
    entry.vlanId() = *intf.vlanId();
  }
  entry.routerAdvertisementSeconds() = *ndp.routerAdvertisementSeconds();
  entry.curHopLimit() = *ndp.curHopLimit();
  entry.routerLifetime() = *ndp.routerLifetime();
  entry.prefixValidLifetimeSeconds() = *ndp.prefixValidLifetimeSeconds();
  entry.prefixPreferredLifetimeSeconds() =
      *ndp.prefixPreferredLifetimeSeconds();
  entry.routerAdvertisementManagedBit() = *ndp.routerAdvertisementManagedBit();
  entry.routerAdvertisementOtherBit() = *ndp.routerAdvertisementOtherBit();
  entry.routerAddressConfigured() = ndp.routerAddress().has_value();
  if (ndp.routerAddress()) {
    entry.routerAddress() = *ndp.routerAddress();
  } else {
    entry.routerAddress() =
        folly::IPAddressV6(
            folly::IPAddressV6::LINK_LOCAL, getInterfaceMac(intf, detail))
            .str();
  }
  for (const auto& subnet : getAdvertisedSubnets(intf)) {
    entry.prefixes()->push_back(makePrefixEntry(ndp, subnet));
  }
  return entry;
}

bool matchesName(
    const state::InterfaceFields& intf,
    const InterfaceDetail* detail,
    const std::string& name) {
  if (name == *intf.name() || name == std::to_string(*intf.interfaceId())) {
    return true;
  }
  if (!detail) {
    return false;
  }
  const auto& ports = *detail->portNames();
  return std::find(ports.begin(), ports.end(), name) != ports.end();
}

std::string onOff(bool on) {
  return on ? "on" : "off";
}

} // namespace

CmdShowInterfaceIpv6Ndp::RetType CmdShowInterfaceIpv6Ndp::queryClient(
    const HostInfo& hostInfo,
    const std::vector<std::string>& queriedIfs) {
  auto client =
      utils::createClient<apache::thrift::Client<FbossCtrl>>(hostInfo);
  std::string interfaceMaps;
  client->sync_getCurrentStateJSON(interfaceMaps, "interfaceMaps");
  std::map<int32_t, InterfaceDetail> interfaceDetails;
  client->sync_getAllInterfaces(interfaceDetails);
  return createModel(interfaceMaps, interfaceDetails, queriedIfs);
}

CmdShowInterfaceIpv6Ndp::RetType CmdShowInterfaceIpv6Ndp::createModel(
    const std::string& interfaceMapsJson,
    const std::map<int32_t, InterfaceDetail>& interfaceDetails,
    const std::vector<std::string>& queriedIfs) {
  RetType model;
  std::set<std::string> unmatched(queriedIfs.begin(), queriedIfs.end());
  for (const auto& intf : parseInterfaceMaps(interfaceMapsJson)) {
    auto detail = interfaceDetails.find(*intf.interfaceId());
    const InterfaceDetail* detailPtr =
        detail == interfaceDetails.end() ? nullptr : &detail->second;
    bool selected = queriedIfs.empty();
    for (const auto& name : queriedIfs) {
      if (matchesName(intf, detailPtr, name)) {
        selected = true;
        unmatched.erase(name);
      }
    }
    if (selected) {
      model.interfaces()->push_back(makeInterfaceEntry(intf, detailPtr));
    }
  }
  if (!unmatched.empty()) {
    throw std::invalid_argument(
        fmt::format(
            "No interface name, interface ID or member port matches: {}",
            folly::join(", ", unmatched)));
  }
  std::sort(
      model.interfaces()->begin(),
      model.interfaces()->end(),
      [](const auto& a, const auto& b) {
        return *a.interfaceId() < *b.interfaceId();
      });
  return model;
}

void CmdShowInterfaceIpv6Ndp::printOutput(
    const RetType& model,
    std::ostream& out) {
  Table interfaces;
  interfaces.setHeader(
      {"Interface",
       "ID",
       "RA Interval",
       "Hop Limit",
       "RA Lifetime",
       "Prefix Valid",
       "Prefix Preferred",
       "M",
       "O",
       "RA Address"});
  Table prefixes;
  prefixes.setHeader(
      {"Interface",
       "Prefix",
       "Advertise",
       "On-Link",
       "Autonomous",
       "Valid",
       "Preferred"});
  for (const auto& intf : *model.interfaces()) {
    interfaces.addRow(
        {*intf.name(),
         std::to_string(*intf.interfaceId()),
         std::to_string(*intf.routerAdvertisementSeconds()),
         std::to_string(*intf.curHopLimit()),
         std::to_string(*intf.routerLifetime()),
         std::to_string(*intf.prefixValidLifetimeSeconds()),
         std::to_string(*intf.prefixPreferredLifetimeSeconds()),
         onOff(*intf.routerAdvertisementManagedBit()),
         onOff(*intf.routerAdvertisementOtherBit()),
         *intf.routerAddress()});
    for (const auto& prefix : *intf.prefixes()) {
      prefixes.addRow(
          {*intf.name(),
           *prefix.prefix(),
           onOff(*prefix.advertise()),
           onOff(*prefix.onLink()),
           onOff(*prefix.autonomous()),
           std::to_string(*prefix.validLifetimeSeconds()),
           std::to_string(*prefix.preferredLifetimeSeconds())});
    }
  }
  out << interfaces << std::endl;
  out << prefixes << std::endl;
}

std::string_view CmdShowInterfaceIpv6NdpTraits::description() {
  return "Shows each interface's IPv6 router advertisement (RA) settings as "
         "the agent applies them, read from its switch state: the RA "
         "interval, hop limit, router lifetime, default prefix lifetimes, M "
         "and O flags and RA source address, then every prefix the RAs carry "
         "(each IPv6 subnet of the interface except /128s, link-local "
         "included) with whether it is advertised, its on-link (L) and "
         "autonomous (A) flags and its lifetimes. The agent advertises every "
         "such prefix on-link and autonomous, with the interface lifetimes. "
         "Select interfaces by name, ID or member port, e.g. `show interface "
         "eth1/1/1 ipv6 ndp`.";
}

CmdShowInterfaceIpv6Ndp::RetType CmdShowInterfaceIpv6Ndp::sampleModel() {
  cli::Ipv6NdpPrefixEntry host;
  host.prefix() = "2001:db8:a::/64";
  host.advertise() = true;
  host.onLink() = true;
  host.autonomous() = true;
  host.validLifetimeSeconds() = 2592000;
  host.preferredLifetimeSeconds() = 604800;

  cli::Ipv6NdpPrefixEntry bmc = host;
  bmc.prefix() = "2001:db8:b::/64";

  cli::Ipv6NdpPrefixEntry linkLocal = host;
  linkLocal.prefix() = "fe80::/64";

  cli::InterfaceIpv6NdpEntry intf;
  intf.name() = "fboss2001";
  intf.interfaceId() = 2001;
  intf.vlanId() = 2001;
  intf.routerAdvertisementSeconds() = 4;
  intf.curHopLimit() = 255;
  intf.routerLifetime() = 1800;
  intf.prefixValidLifetimeSeconds() = 2592000;
  intf.prefixPreferredLifetimeSeconds() = 604800;
  intf.routerAdvertisementManagedBit() = false;
  intf.routerAdvertisementOtherBit() = false;
  intf.routerAddress() = "fe80::ff:fe00:1";
  intf.routerAddressConfigured() = false;
  intf.prefixes() = std::vector<cli::Ipv6NdpPrefixEntry>{host, bmc, linkLocal};

  RetType model;
  model.interfaces()->push_back(intf);
  return model;
}

// Template instantiations
template void
CmdHandler<CmdShowInterfaceIpv6Ndp, CmdShowInterfaceIpv6NdpTraits>::run();
template const ValidFilterMapType CmdHandler<
    CmdShowInterfaceIpv6Ndp,
    CmdShowInterfaceIpv6NdpTraits>::getValidFilters();

} // namespace facebook::fboss
