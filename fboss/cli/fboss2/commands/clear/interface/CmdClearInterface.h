// (c) Meta Platforms, Inc. and affiliates. Confidential and proprietary.

#pragma once

#include "fboss/cli/fboss2/CmdHandler.h"

namespace facebook::fboss {

struct CmdClearInterfaceTraits : public WriteCommandTraits {
  static constexpr utils::ObjectArgTypeId ObjectArgTypeId =
      utils::ObjectArgTypeId::OBJECT_ARG_TYPE_ID_PORT_LIST;
  using ObjectArgType = std::vector<std::string>;
  using RetType = std::string;
};

class CmdClearInterface
    : public CmdHandler<CmdClearInterface, CmdClearInterfaceTraits> {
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
