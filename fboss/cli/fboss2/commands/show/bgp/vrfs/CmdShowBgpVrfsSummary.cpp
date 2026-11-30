/*
 *  Copyright (c) Meta Platforms, Inc. and affiliates.
 *  All rights reserved.
 *
 *  This source code is licensed under the BSD-style license found in the
 *  LICENSE file in the root directory of this source tree. An additional grant
 *  of patent rights can be found in the PATENTS file in the same directory.
 *
 */

#include "fboss/cli/fboss2/commands/show/bgp/vrfs/CmdShowBgpVrfsSummary.h"

#include <string>
#include <string_view>

#include <folly/Conv.h>

#include "fboss/cli/fboss2/utils/Table.h"

namespace facebook::fboss {

void CmdShowBgpVrfsSummary::printOutput(
    const RetType& response,
    std::ostream& out) {
  utils::Table table;
  table.setHeader(
      {"VRF",
       "IPv4 Prefixes",
       "IPv6 Prefixes",
       "RIB Version",
       "Established Peers",
       "Update Groups"});

  for (const auto& vrf : *response.vrfs()) {
    auto rib = vrf.rib();
    auto peers = vrf.peers();
    table.addRow({
        folly::to<std::string>(*vrf.vrf_id()),
        rib ? folly::to<std::string>(*rib->num_prefixes_ipv4()) : "--",
        rib ? folly::to<std::string>(*rib->num_prefixes_ipv6()) : "--",
        peers ? folly::to<std::string>(*peers->rib_version()) : "--",
        peers ? folly::to<std::string>(peers->established_peer_addrs()->size())
              : "--",
        peers ? folly::to<std::string>(peers->update_group_ids()->size())
              : "--",
    });
  }
  out << table << '\n';
}

std::string_view CmdShowBgpVrfsSummaryTraits::description() {
  return "Displays one row per VRF (routing table) known to BGP++: the loc-RIB "
         "prefix counts per family, the shadow RIB version, the number of "
         "peers with an established session, and the number of update groups. "
         "'--' means that side of the VRF does not exist in the RIB or in the "
         "peer manager. Use 'show bgp vrfs' for the peer addresses and "
         "update-group IDs of each VRF.";
}

} // namespace facebook::fboss
