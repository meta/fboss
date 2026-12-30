// Copyright (c) Meta Platforms, Inc. and affiliates.

#pragma once

#include <cstdint>
#include <iostream>
#include <map>
#include <string>
#include <string_view>
#include <vector>
#include "fboss/agent/if/gen-cpp2/ctrl_types.h"
#include "fboss/cli/fboss2/CmdHandler.h"
#include "fboss/cli/fboss2/commands/show/interface/ipv6/CmdShowInterfaceIpv6.h"
#include "fboss/cli/fboss2/commands/show/interface/ipv6/ndp/gen-cpp2/model_types.h"

namespace facebook::fboss {

struct CmdShowInterfaceIpv6NdpTraits : public ReadCommandTraits {
  using Tags = CliTags<CliTag::Forwarding>;
  using ParentCmd = CmdShowInterfaceIpv6;
  static constexpr utils::ObjectArgTypeId ObjectArgTypeId =
      utils::ObjectArgTypeId::OBJECT_ARG_TYPE_ID_NONE;
  using ObjectArgType = std::monostate;
  using RetType = cli::ShowInterfaceIpv6NdpModel;

  // Human-authored guide prose for the CLI reference wiki. Superset of the
  // one-line help string registered in the command tree.
  static std::string_view description();
};

class CmdShowInterfaceIpv6Ndp : public CmdHandler<
                                    CmdShowInterfaceIpv6Ndp,
                                    CmdShowInterfaceIpv6NdpTraits> {
 public:
  using RetType = CmdShowInterfaceIpv6NdpTraits::RetType;

  RetType queryClient(
      const HostInfo& hostInfo,
      const std::vector<std::string>& queriedIfs);

  // Builds the model from the agent's switch state at "interfaceMaps" (the
  // NDP config and addresses the RAs are built from) and getAllInterfaces()
  // (to select interfaces by member port). An empty queriedIfs selects every
  // interface; otherwise each name must be an interface name, an interface
  // ID or a member port.
  static RetType createModel(
      const std::string& interfaceMapsJson,
      const std::map<int32_t, InterfaceDetail>& interfaceDetails,
      const std::vector<std::string>& queriedIfs);

  void printOutput(const RetType& model, std::ostream& out = std::cout);

  // Canned, synthetic model (no real switch data) used to render a
  // deterministic example for the CLI reference wiki. No live switch.
  static RetType sampleModel();
};

} // namespace facebook::fboss
