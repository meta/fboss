/*
 *  Copyright (c) Meta Platforms, Inc. and affiliates.
 *  All rights reserved.
 *
 *  This source code is licensed under the BSD-style license found in the
 *  LICENSE file in the root directory of this source tree. An additional grant
 *  of patent rights can be found in the PATENTS file in the same directory.
 *
 */

#pragma once

#include <iostream>
#include <string_view>

#include "fboss/cli/fboss2/CmdHandler.h"
#include "fboss/cli/fboss2/utils/HostInfo.h"
#include "neteng/fboss/bgp/if/gen-cpp2/bgp_thrift_types.h"

namespace facebook::fboss {

/* Every VRF known to BGP++, from getVrfs(). */
neteng::fboss::bgp::thrift::TGetVrfsResponse queryBgpVrfs(
    const HostInfo& hostInfo);

/* Synthetic getVrfs() response for the CLI reference wiki. */
neteng::fboss::bgp::thrift::TGetVrfsResponse sampleBgpVrfs();

struct CmdShowBgpVrfsTraits : public ReadCommandTraits {
  using Tags = CliTags<CliTag::Bgp>;
  using ParentCmd = void;
  static constexpr utils::ObjectArgTypeId ObjectArgTypeId =
      utils::ObjectArgTypeId::OBJECT_ARG_TYPE_ID_NONE;
  using ObjectArgType = std::monostate;
  using RetType = neteng::fboss::bgp::thrift::TGetVrfsResponse;

  static std::string_view description();
};

class CmdShowBgpVrfs : public CmdHandler<CmdShowBgpVrfs, CmdShowBgpVrfsTraits> {
 public:
  using RetType = CmdShowBgpVrfsTraits::RetType;

  RetType queryClient(const HostInfo& hostInfo) {
    return queryBgpVrfs(hostInfo);
  }

  void printOutput(const RetType& response, std::ostream& out = std::cout);

  static RetType sampleModel() {
    return sampleBgpVrfs();
  }
};

} // namespace facebook::fboss
