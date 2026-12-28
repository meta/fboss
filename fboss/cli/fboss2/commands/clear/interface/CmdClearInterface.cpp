// (c) Meta Platforms, Inc. and affiliates. Confidential and proprietary.

#include "fboss/cli/fboss2/commands/clear/interface/CmdClearInterface.h"
#include "fboss/cli/fboss2/CmdHandler.cpp"

#include <stdexcept>

namespace facebook::fboss {

void CmdClearInterface::validateArgs(
    const std::vector<std::string>& /* queriedIfs */) const {
  throw std::invalid_argument(
      "Incomplete command, please use one of the subcommands");
}

CmdClearInterface::RetType CmdClearInterface::queryClient(
    const HostInfo& /* hostInfo */,
    const std::vector<std::string>& /* queriedIfs */) {
  return {};
}

void CmdClearInterface::printOutput(const RetType& /* model */) {}

// Explicit template instantiation
template void CmdHandler<CmdClearInterface, CmdClearInterfaceTraits>::run();
template const ValidFilterMapType
CmdHandler<CmdClearInterface, CmdClearInterfaceTraits>::getValidFilters();

} // namespace facebook::fboss
