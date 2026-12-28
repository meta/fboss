// (c) Meta Platforms, Inc. and affiliates. Confidential and proprietary.

#pragma once

#include "fboss/cli/fboss2/CmdHandler.h"
#include "fboss/cli/fboss2/utils/CmdUtils.h"

namespace facebook::fboss {

struct CmdShowDsfTraits : public ReadCommandTraits, public CliDocsExempt {
  using Tags = CliTags<CliTag::Forwarding>;
  static constexpr utils::ObjectArgTypeId ObjectArgTypeId =
      utils::ObjectArgTypeId::OBJECT_ARG_TYPE_ID_NONE;
  using ObjectArgType = std::monostate;
  using RetType = std::string;
};

class CmdShowDsf : public CmdHandler<CmdShowDsf, CmdShowDsfTraits> {
 public:
  // Only its subcommands do anything.
  [[noreturn]] void validateArgs() const;

  RetType queryClient(const HostInfo& hostInfo);

  void printOutput(const RetType& model);
};

} // namespace facebook::fboss
