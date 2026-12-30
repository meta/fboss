// Copyright (c) Meta Platforms, Inc. and affiliates.

#include "fboss/cli/fboss2/commands/show/interface/ipv6/CmdShowInterfaceIpv6.h"
#include "fboss/cli/fboss2/CmdHandler.cpp"

#include <stdexcept>

namespace facebook::fboss {

void CmdShowInterfaceIpv6::validateArgs(
    const std::vector<std::string>& /* queriedIfs */) const {
  throw std::invalid_argument(
      "Incomplete command, please use one of the subcommands");
}

CmdShowInterfaceIpv6Traits::RetType CmdShowInterfaceIpv6::queryClient(
    const HostInfo& /* hostInfo */,
    const std::vector<std::string>& /* queriedIfs */) {
  return {};
}

void CmdShowInterfaceIpv6::printOutput(const RetType& /* model */) {}

// Template instantiations
template void
CmdHandler<CmdShowInterfaceIpv6, CmdShowInterfaceIpv6Traits>::run();
template const ValidFilterMapType
CmdHandler<CmdShowInterfaceIpv6, CmdShowInterfaceIpv6Traits>::getValidFilters();

} // namespace facebook::fboss
