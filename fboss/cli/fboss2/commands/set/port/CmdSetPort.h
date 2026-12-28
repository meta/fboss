// (c) Meta Platforms, Inc. and affiliates. Confidential and proprietary.

#pragma once

#include "fboss/cli/fboss2/CmdHandler.h"
#include "fboss/cli/fboss2/utils/CmdUtils.h"

namespace facebook::fboss {

struct CmdSetPortTraits : public WriteCommandTraits {
  static constexpr utils::ObjectArgTypeId ObjectArgTypeId =
      utils::ObjectArgTypeId::OBJECT_ARG_TYPE_ID_PORT_LIST;
  using ObjectArgType = utils::PortList;
  using RetType = std::string;
};

class CmdSetPort : public CmdHandler<CmdSetPort, CmdSetPortTraits> {
 public:
  // Only its subcommands do anything.
  [[noreturn]] void validateArgs(
      const ObjectArgType& /* queriedPortIds */) const;

  RetType queryClient(
      const HostInfo& hostInfo,
      const ObjectArgType& queriedPortIds);

  void printOutput(const RetType& model);
};

} // namespace facebook::fboss
