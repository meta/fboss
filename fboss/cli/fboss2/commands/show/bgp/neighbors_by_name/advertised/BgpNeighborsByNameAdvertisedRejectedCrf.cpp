/*
 *  Copyright (c) 2004-present, Meta Platforms, Inc.
 *  All rights reserved.
 *
 *  This source code is licensed under the BSD-style license found in the
 *  LICENSE file in the root directory of this source tree. An additional grant
 *  of patent rights can be found in the PATENTS file in the same directory.
 *
 */

#include "fboss/cli/fboss2/commands/show/bgp/neighbors_by_name/advertised/BgpNeighborsByNameAdvertisedRejectedCrf.h"

#include "fboss/cli/fboss2/CmdHandler.cpp"

namespace facebook::fboss {

BgpNeighborsByNameAdvertisedRejectedCrf::RetType
BgpNeighborsByNameAdvertisedRejectedCrf::queryClient(
    const HostInfo& hostInfo,
    const std::vector<std::string>& regexPatterns,
    const std::vector<std::string>& prefixes) {
  return BgpNeighborsByNameAdvertisedRejected::queryRejectedPrefixes(
      hostInfo, regexPatterns[0], prefixes, /*crfOnly=*/true);
}

void BgpNeighborsByNameAdvertisedRejectedCrf::printOutput(
    const RetType& result,
    std::ostream& out) {
  BgpNeighborsByNameAdvertisedRejected::printRejectedResult(result, out);
}

template void CmdHandler<
    BgpNeighborsByNameAdvertisedRejectedCrf,
    BgpNeighborsByNameAdvertisedRejectedCrfTraits>::run();

} // namespace facebook::fboss
