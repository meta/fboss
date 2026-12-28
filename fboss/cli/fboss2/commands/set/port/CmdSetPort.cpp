// (c) Meta Platforms, Inc. and affiliates. Confidential and proprietary.

#include "fboss/cli/fboss2/commands/set/port/CmdSetPort.h"
#include "fboss/cli/fboss2/CmdHandler.cpp"

#include <stdexcept>

namespace facebook::fboss {

void CmdSetPort::validateArgs(const ObjectArgType& /* queriedPortIds */) const {
  throw std::invalid_argument(
      "Incomplete command, please use one of the subcommands");
}

CmdSetPort::RetType CmdSetPort::queryClient(
    const HostInfo& /* hostInfo */,
    const ObjectArgType& /* queriedPortIds */) {
  return {};
}

void CmdSetPort::printOutput(const RetType& /* model */) {}

// Explicit template instantiation
template void CmdHandler<CmdSetPort, CmdSetPortTraits>::run();
template const ValidFilterMapType
CmdHandler<CmdSetPort, CmdSetPortTraits>::getValidFilters();

} // namespace facebook::fboss
