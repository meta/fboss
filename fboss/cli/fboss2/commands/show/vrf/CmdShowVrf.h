// Copyright (c) Meta Platforms, Inc. and affiliates.

#pragma once

#include <fboss/agent/if/gen-cpp2/ctrl_types.h>
#include <string_view>
#include <vector>
#include "fboss/cli/fboss2/CmdHandler.h"
#include "fboss/cli/fboss2/commands/show/vrf/gen-cpp2/model_types.h"

namespace facebook::fboss {

struct CmdShowVrfTraits : public ReadCommandTraits {
  using Tags = CliTags<CliTag::Forwarding>;
  static constexpr utils::ObjectArgTypeId ObjectArgTypeId =
      utils::ObjectArgTypeId::OBJECT_ARG_TYPE_ID_NONE;
  using ObjectArgType = std::monostate;
  using RetType = cli::ShowVrfModel;

  static std::string_view description();
};

class CmdShowVrf : public CmdHandler<CmdShowVrf, CmdShowVrfTraits> {
 public:
  using ObjectArgType = CmdShowVrfTraits::ObjectArgType;
  using RetType = CmdShowVrfTraits::RetType;

  RetType queryClient(const HostInfo& hostInfo);
  RetType createModel(const std::vector<VrfInfo>& vrfs);
  void printOutput(const RetType& model, std::ostream& out = std::cout);

  static RetType sampleModel();
};

} // namespace facebook::fboss
