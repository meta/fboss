// (c) Meta Platforms, Inc. and affiliates. Confidential and proprietary.

#include "fboss/cli/fboss2/commands/show/interface/prbs/CmdShowInterfacePrbs.h"
#include "fboss/cli/fboss2/CmdHandler.cpp"

#include <stdexcept>

namespace facebook::fboss {

void CmdShowInterfacePrbs::validateArgs(
    const std::vector<std::string>& /* queriedIfs */,
    const ObjectArgType& /* components */) const {
  throw std::invalid_argument(
      "Incomplete command, please use one of the subcommands");
}

CmdShowInterfacePrbsTraits::RetType CmdShowInterfacePrbs::queryClient(
    const HostInfo& /* hostInfo */,
    const std::vector<std::string>& /* queriedIfs */,
    const ObjectArgType& /* components */) {
  return {};
}

void CmdShowInterfacePrbs::printOutput(const RetType& /* model */) {}

// Template instantiations
template void
CmdHandler<CmdShowInterfacePrbs, CmdShowInterfacePrbsTraits>::run();
template const ValidFilterMapType
CmdHandler<CmdShowInterfacePrbs, CmdShowInterfacePrbsTraits>::getValidFilters();

} // namespace facebook::fboss
