// (c) Meta Platforms, Inc. and affiliates. Confidential and proprietary.

#include "fboss/cli/fboss2/commands/set/interface/CmdSetInterface.h"
#include "fboss/cli/fboss2/CmdHandler.cpp"

#include <stdexcept>

namespace facebook::fboss {

void CmdSetInterface::validateArgs(
    const std::vector<std::string>& /* queriedIfs */) const {
  throw std::invalid_argument(
      "Incomplete command, please use one of the subcommands");
}

CmdSetInterface::RetType CmdSetInterface::queryClient(
    const HostInfo& /* hostInfo */,
    const std::vector<std::string>& /* queriedIfs */) {
  return {};
}

void CmdSetInterface::printOutput(const RetType& /* model */) {}

// Explicit template instantiation
template void CmdHandler<CmdSetInterface, CmdSetInterfaceTraits>::run();
template const ValidFilterMapType
CmdHandler<CmdSetInterface, CmdSetInterfaceTraits>::getValidFilters();

} // namespace facebook::fboss
