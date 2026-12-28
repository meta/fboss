// Copyright (c) Meta Platforms, Inc. and affiliates.

#pragma once

#include "fboss/cli/fboss2/CmdHandler.h"
#include "fboss/cli/fboss2/commands/show/interface/phy/CmdShowInterfacePhy.h"
#include "fboss/cli/fboss2/commands/show/interface/phy/rx_status/gen-cpp2/model_types.h"
#include "fboss/cli/fboss2/utils/CmdUtils.h"

#include <string_view>

namespace facebook::fboss {

struct CmdShowInterfacePhyRxStatusTraits : public ReadCommandTraits {
  using ParentCmd = CmdShowInterfacePhy;
  using Tags = CliTags<CliTag::Phy>;
  static constexpr utils::ObjectArgTypeId ObjectArgTypeId =
      utils::ObjectArgTypeId::OBJECT_ARG_TYPE_ID_NONE;
  using ObjectArgType = std::monostate;
  using RetType = cli::ShowInterfacePhyRxStatusModel;

  static std::string_view description();
};

class CmdShowInterfacePhyRxStatus : public CmdHandler<
                                        CmdShowInterfacePhyRxStatus,
                                        CmdShowInterfacePhyRxStatusTraits> {
 public:
  using RetType = CmdShowInterfacePhyRxStatusTraits::RetType;

  void validateArgs(
      const utils::PortList& queriedIfs,
      const utils::PhyChipType& chipType) const;

  RetType queryClient(
      const HostInfo& hostInfo,
      const utils::PortList& queriedIfs,
      const utils::PhyChipType& phyChipType);

  void printOutput(const RetType& model, std::ostream& out = std::cout);

  static RetType sampleModel();
};

} // namespace facebook::fboss
