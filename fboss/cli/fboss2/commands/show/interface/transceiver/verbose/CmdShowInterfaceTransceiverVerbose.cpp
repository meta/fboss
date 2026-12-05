// Copyright (c) Meta Platforms, Inc. and affiliates.

#include "fboss/cli/fboss2/commands/show/interface/transceiver/verbose/CmdShowInterfaceTransceiverVerbose.h"
#include "fboss/cli/fboss2/CmdHandler.cpp"

namespace facebook::fboss {

std::string_view CmdShowInterfaceTransceiverVerboseTraits::description() {
  return "Same as \"show interface transceiver\", plus the global and per-lane interrupt flags and the module's alarm "
         "and warning thresholds, like wedge_qsfp_util --verbose.";
}

CmdShowInterfaceTransceiverVerbose::RetType
CmdShowInterfaceTransceiverVerbose::queryClient(
    const HostInfo& hostInfo,
    const utils::PortList& queriedIfs) {
  return CmdShowInterfaceTransceiver::queryTransceivers(
      hostInfo, queriedIfs, /*verbose=*/true);
}

void CmdShowInterfaceTransceiverVerbose::printOutput(
    const RetType& model,
    std::ostream& out) {
  CmdShowInterfaceTransceiver::printModel(model, out);
}

CmdShowInterfaceTransceiverVerbose::RetType
CmdShowInterfaceTransceiverVerbose::sampleModel() {
  auto model = CmdShowInterfaceTransceiver::sampleModel();
  model.verbose() = true;
  return model;
}

// Template instantiations
template void CmdHandler<
    CmdShowInterfaceTransceiverVerbose,
    CmdShowInterfaceTransceiverVerboseTraits>::run();
template const ValidFilterMapType CmdHandler<
    CmdShowInterfaceTransceiverVerbose,
    CmdShowInterfaceTransceiverVerboseTraits>::getValidFilters();

} // namespace facebook::fboss
