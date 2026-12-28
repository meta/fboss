// (c) Meta Platforms, Inc. and affiliates. Confidential and proprietary.

#include "fboss/cli/fboss2/commands/show/dsf/CmdShowDsf.h"
#include "fboss/cli/fboss2/CmdHandler.cpp"

#include <stdexcept>

namespace facebook::fboss {

void CmdShowDsf::validateArgs() const {
  throw std::invalid_argument(
      "Incomplete command, please use one of the subcommands");
}

CmdShowDsf::RetType CmdShowDsf::queryClient(const HostInfo& /* hostInfo */) {
  return {};
}

void CmdShowDsf::printOutput(const RetType& /* model */) {}

// Template instantiations
template void CmdHandler<CmdShowDsf, CmdShowDsfTraits>::run();
template const ValidFilterMapType
CmdHandler<CmdShowDsf, CmdShowDsfTraits>::getValidFilters();

} // namespace facebook::fboss
