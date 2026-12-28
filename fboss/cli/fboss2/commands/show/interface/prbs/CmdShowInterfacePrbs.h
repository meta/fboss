// (c) Meta Platforms, Inc. and affiliates. Confidential and proprietary.

#pragma once

#include "fboss/cli/fboss2/CmdHandler.h"
#include "fboss/cli/fboss2/commands/show/interface/CmdShowInterface.h"

namespace facebook::fboss {

struct CmdShowInterfacePrbsTraits : public ReadCommandTraits,
                                    public CliDocsExempt {
  using Tags = CliTags<CliTag::Phy>;
  using ParentCmd = CmdShowInterface;
  static constexpr utils::ObjectArgTypeId ObjectArgTypeId =
      utils::ObjectArgTypeId::OBJECT_ARG_TYPE_PRBS_COMPONENT;
  using ObjectArgType = std::vector<std::string>;
  using RetType = std::string;
};

class CmdShowInterfacePrbs
    : public CmdHandler<CmdShowInterfacePrbs, CmdShowInterfacePrbsTraits> {
 public:
  // Only its subcommands do anything.
  [[noreturn]] void validateArgs(
      const std::vector<std::string>& /* queriedIfs */,
      const ObjectArgType& /* components */) const;

  RetType queryClient(
      const HostInfo& /* hostInfo */,
      const std::vector<std::string>& /* queriedIfs */,
      const ObjectArgType& /* components */);

  void printOutput(const RetType& /* model */);
};

} // namespace facebook::fboss
