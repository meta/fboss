/*
 *  Copyright (c) Meta Platforms, Inc. and affiliates.
 *  All rights reserved.
 *
 *  This source code is licensed under the BSD-style license found in the
 *  LICENSE file in the root directory of this source tree. An additional grant
 *  of patent rights can be found in the PATENTS file in the same directory.
 *
 */

#include "fboss/cli/fboss2/commands/show/bgp/vrfs/CmdShowBgpVrfs.h"

#include <string>
#include <string_view>

#include <fmt/format.h>
#include <fmt/ranges.h>

#include "fboss/agent/Constants.h"
#include "fboss/cli/fboss2/utils/CmdClientUtilsCommon.h"
#include "neteng/fboss/bgp/if/gen-cpp2/TBgpService.h"

namespace facebook::fboss {
using neteng::fboss::bgp::thrift::TGetVrfsRequest;
using neteng::fboss::bgp::thrift::TGetVrfsResponse;
using neteng::fboss::bgp::thrift::TVrfInfo;

TGetVrfsResponse queryBgpVrfs(const HostInfo& hostInfo) {
  auto client = utils::createClient<
      apache::thrift::Client<neteng::fboss::bgp::thrift::TBgpService>>(
      hostInfo);
  TGetVrfsResponse response;
  client->sync_getVrfs(response, TGetVrfsRequest());
  return response;
}

TGetVrfsResponse sampleBgpVrfs() {
  TGetVrfsResponse response;

  TVrfInfo defaultVrf;
  defaultVrf.vrf_id() = 0;
  defaultVrf.rib().ensure();
  defaultVrf.rib()->num_prefixes_ipv4() = 1200;
  defaultVrf.rib()->num_prefixes_ipv6() = 3400;
  defaultVrf.peers().ensure();
  defaultVrf.peers()->rib_version() = 52817;
  defaultVrf.peers()->established_peer_addrs() = {
      "2001:db8:e11e:1062::4e", "2001:db8:e11e:1062::5f"};
  defaultVrf.peers()->update_group_ids() = {1, 2};
  response.vrfs()->push_back(std::move(defaultVrf));

  TVrfInfo quarantineVrf;
  quarantineVrf.vrf_id() = kQuarantineVrfId;
  quarantineVrf.peers().ensure();
  response.vrfs()->push_back(std::move(quarantineVrf));
  return response;
}

void CmdShowBgpVrfs::printOutput(const RetType& response, std::ostream& out) {
  if (response.vrfs()->empty()) {
    out << "No VRFs.\n";
    return;
  }

  for (const auto& vrf : *response.vrfs()) {
    out << "VRF " << *vrf.vrf_id() << '\n';
    if (vrf.rib().has_value()) {
      out << "  Prefixes: IPv4 " << *vrf.rib()->num_prefixes_ipv4() << ", IPv6 "
          << *vrf.rib()->num_prefixes_ipv6() << '\n';
    } else {
      out << "  RIB: no routing table\n";
    }

    if (!vrf.peers().has_value()) {
      out << "  Peers: no PeerManager context\n";
      continue;
    }
    out << "  RIB version: " << *vrf.peers()->rib_version() << '\n';
    const auto& groupIds = *vrf.peers()->update_group_ids();
    out << "  Update groups: "
        << (groupIds.empty() ? std::string("--")
                             : fmt::format("{}", fmt::join(groupIds, ", ")))
        << '\n';
    const auto& peers = *vrf.peers()->established_peer_addrs();
    out << "  Established peers: " << peers.size() << '\n';
    for (const auto& peer : peers) {
      out << "    " << peer << '\n';
    }
  }
}

std::string_view CmdShowBgpVrfsTraits::description() {
  return "Displays every VRF (routing table) known to BGP++. For each VRF it "
         "shows the loc-RIB per-family prefix counts, the shadow RIB version, "
         "the update groups serving it, and the addresses of its peers with "
         "an established session. A VRF can exist in the RIB, in the peer "
         "manager, or in both; a missing side is reported as such. Use 'show "
         "bgp vrfs summary' for one row per VRF.";
}

} // namespace facebook::fboss
