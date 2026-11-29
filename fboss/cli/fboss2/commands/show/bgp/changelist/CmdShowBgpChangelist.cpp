/*
 *  Copyright (c) 2004-present, Facebook, Inc.
 *  All rights reserved.
 *
 *  This source code is licensed under the BSD-style license found in the
 *  LICENSE file in the root directory of this source tree. An additional grant
 *  of patent rights can be found in the PATENTS file in the same directory.
 *
 */

#include "fboss/cli/fboss2/commands/show/bgp/changelist/CmdShowBgpChangelist.h"

#include "fboss/cli/fboss2/commands/show/bgp/CanonicalRibResolver.h"
#include "fboss/cli/fboss2/commands/show/bgp/CmdShowUtils.h"
#include "fboss/cli/fboss2/utils/CmdClientUtilsCommon.h"
#include "neteng/fboss/bgp/if/gen-cpp2/TBgpService.h"

namespace facebook::fboss {

CmdShowBgpChangelist::RetType CmdShowBgpChangelist::queryClient(
    const HostInfo& hostInfo) {
  auto client = utils::createClient<apache::thrift::Client<
      facebook::neteng::fboss::bgp::thrift::TBgpService>>(hostInfo);

  const auto vrfId = getVrfOption(kBgpChangelistCmdName);
  auto entries = vrfId ? [&]() {
    std::vector<TRibEntry> allEntries;
    for (const auto afi : {TBgpAfi::AFI_IPV4, TBgpAfi::AFI_IPV6}) {
      TGetChangeListEntriesRequest request;
      request.vrf_id() = *vrfId;
      request.afi() = afi;
      TGetChangeListEntriesResponse response;
      client->sync_getChangeListEntriesInVrf(response, request);
      allEntries.insert(
          allEntries.end(),
          response.entries()->begin(),
          response.entries()->end());
    }
    return allEntries;
  }()
                       : queryCanonicalRibWithFallback(
      *client,
      [](auto& c, TCanonicalRibState& state, TBgpAfi afi) {
        c.sync_getChangeListEntriesCanonical(state, afi);
      },
      [](auto& c, std::vector<TRibEntry>& out, TBgpAfi afi) {
        c.sync_getChangeListEntries(out, afi);
      });

  TRibEntryWithHost result;
  result.tRibEntries() = std::move(entries);
  result.host() = hostInfo.getName();
  result.oobName() = hostInfo.getOobName();
  result.ip() = hostInfo.getIpStr();
  return result;
}

void CmdShowBgpChangelist::printOutput(RetType& entries, std::ostream& out) {
  printRIBEntries(out, entries);
}

} // namespace facebook::fboss
