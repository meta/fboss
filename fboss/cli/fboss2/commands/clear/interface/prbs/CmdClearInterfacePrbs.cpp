// (c) Meta Platforms, Inc. and affiliates. Confidential and proprietary.

#include "fboss/cli/fboss2/commands/clear/interface/prbs/CmdClearInterfacePrbs.h"
#include "fboss/cli/fboss2/CmdHandler.cpp"

#include <stdexcept>

namespace facebook::fboss {

void CmdClearInterfacePrbs::validateArgs(
    const std::vector<std::string>& /* queriedIfs */,
    const ObjectArgType& /* components */) const {
  throw std::invalid_argument(
      "Incomplete command, please use one of the subcommands");
}

CmdClearInterfacePrbs::RetType CmdClearInterfacePrbs::queryClient(
    const HostInfo& /* hostInfo */,
    const std::vector<std::string>& /* queriedIfs */,
    const ObjectArgType& /* components */) {
  return {};
}

void CmdClearInterfacePrbs::printOutput(const RetType& /* model */) {}

// Explicit template instantiation
template void
CmdHandler<CmdClearInterfacePrbs, CmdClearInterfacePrbsTraits>::run();
template const ValidFilterMapType CmdHandler<
    CmdClearInterfacePrbs,
    CmdClearInterfacePrbsTraits>::getValidFilters();

} // namespace facebook::fboss
