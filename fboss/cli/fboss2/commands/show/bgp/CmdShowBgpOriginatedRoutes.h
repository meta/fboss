/*
 *  Copyright (c) 2004-present, Facebook, Inc.
 *  All rights reserved.
 *
 *  This source code is licensed under the BSD-style license found in the
 *  LICENSE file in the root directory of this source tree. An additional grant
 *  of patent rights can be found in the PATENTS file in the same directory.
 *
 */

#pragma once

#include <string_view>

#include "fboss/cli/fboss2/CmdHandler.h"
#include "fboss/cli/fboss2/commands/show/bgp/CmdShowUtils.h"
#include "neteng/fboss/bgp/if/gen-cpp2/bgp_thrift_types.h"

namespace facebook::fboss {
using facebook::neteng::fboss::bgp::thrift::TOriginatedRoute;

inline constexpr auto kBgpOriginatedRoutesCmdName =
    "show_bgp_originated-routes";

struct CmdShowBgpOriginatedRoutesTraits : public ReadCommandTraits {
  using Tags = CliTags<CliTag::Bgp>;
  static constexpr utils::ObjectArgTypeId ObjectArgTypeId =
      utils::ObjectArgTypeId::OBJECT_ARG_TYPE_ID_NONE;
  using ObjectArgType = std::monostate;
  using RetType =
      facebook::neteng::fboss::bgp::thrift::TOriginatedRouteWithHost;

  std::vector<utils::LocalOption> LocalOptions = {
      {kBgpVrfOption, kBgpVrfOptionHelp}};

  // Human-authored guide prose for the CLI reference wiki. Superset of the
  // one-line help string registered in the command tree.
  static std::string_view description();
};

class CmdShowBgpOriginatedRoutes : public CmdHandler<
                                       CmdShowBgpOriginatedRoutes,
                                       CmdShowBgpOriginatedRoutesTraits> {
 public:
  using RetType = CmdShowBgpOriginatedRoutesTraits::RetType;

  RetType queryClient(const HostInfo& hostInfo);
  void printOutput(
      const RetType& originatedRouteWithHost,
      std::ostream& out = std::cout);

  // Canned, synthetic model (no real switch data) used to render a
  // deterministic example for the CLI reference wiki. No live switch.
  static RetType sampleModel();
};
} // namespace facebook::fboss
