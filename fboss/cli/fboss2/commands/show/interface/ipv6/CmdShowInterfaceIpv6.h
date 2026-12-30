// Copyright (c) Meta Platforms, Inc. and affiliates.

#pragma once

#include <string>
#include <vector>
#include "fboss/cli/fboss2/CmdHandler.h"
#include "fboss/cli/fboss2/commands/show/interface/CmdShowInterface.h"

namespace facebook::fboss {

struct CmdShowInterfaceIpv6Traits : public ReadCommandTraits,
                                    public CliDocsExempt {
  using Tags = CliTags<CliTag::Forwarding>;
  using ParentCmd = CmdShowInterface;
  static constexpr utils::ObjectArgTypeId ObjectArgTypeId =
      utils::ObjectArgTypeId::OBJECT_ARG_TYPE_ID_NONE;
  using ObjectArgType = std::monostate;
  using RetType = std::string;
};

class CmdShowInterfaceIpv6
    : public CmdHandler<CmdShowInterfaceIpv6, CmdShowInterfaceIpv6Traits> {
 public:
  // Only its subcommands do anything.
  [[noreturn]] void validateArgs(
      const std::vector<std::string>& /* queriedIfs */) const;

  RetType queryClient(
      const HostInfo& hostInfo,
      const std::vector<std::string>& queriedIfs);

  void printOutput(const RetType& model);
};

} // namespace facebook::fboss
