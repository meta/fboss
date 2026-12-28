// (c) Meta Platforms, Inc. and affiliates. Confidential and proprietary.

#include "fboss/cli/fboss2/commands/set/interface/prbs/CmdSetInterfacePrbs.h"
#include "fboss/cli/fboss2/CmdHandler.cpp"

#include <stdexcept>

namespace facebook::fboss {

void CmdSetInterfacePrbs::validateArgs(
    const utils::PortList& /* queriedIfs */,
    const ObjectArgType& /* components */) const {
  throw std::invalid_argument(
      "Incomplete command, please use one of the subcommands");
}

CmdSetInterfacePrbs::RetType CmdSetInterfacePrbs::queryClient(
    const HostInfo& /* hostInfo */,
    const utils::PortList& /* queriedIfs */,
    const ObjectArgType& /* components */) {
  return {};
}

void CmdSetInterfacePrbs::printOutput(const RetType& /* model */) {}

// Explicit template instantiation
template void CmdHandler<CmdSetInterfacePrbs, CmdSetInterfacePrbsTraits>::run();
template const ValidFilterMapType
CmdHandler<CmdSetInterfacePrbs, CmdSetInterfacePrbsTraits>::getValidFilters();

} // namespace facebook::fboss
