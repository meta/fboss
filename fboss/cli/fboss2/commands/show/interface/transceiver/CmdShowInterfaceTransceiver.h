// (c) Meta Platforms, Inc. and affiliates. Confidential and proprietary.

#pragma once

#include <string_view>

#include "fboss/cli/fboss2/CmdHandler.h"
#include "fboss/cli/fboss2/commands/show/interface/CmdShowInterface.h"
#include "fboss/cli/fboss2/commands/show/interface/transceiver/gen-cpp2/model_types.h"
#include "fboss/cli/fboss2/utils/CmdUtils.h"
#include "fboss/qsfp_service/if/gen-cpp2/transceiver_types.h"

namespace facebook::fboss {

struct CmdShowInterfaceTransceiverTraits : public ReadCommandTraits {
  using Tags = CliTags<CliTag::Phy>;
  using ParentCmd = CmdShowInterface;
  static constexpr utils::ObjectArgTypeId ObjectArgTypeId =
      utils::ObjectArgTypeId::OBJECT_ARG_TYPE_ID_NONE;
  using ObjectArgType = std::monostate;
  using RetType = cli::ShowInterfaceTransceiverModel;

  // Human-authored guide prose for the CLI reference wiki. Superset of the
  // one-line help string registered in the command tree.
  static std::string_view description();
};

class CmdShowInterfaceTransceiver : public CmdHandler<
                                        CmdShowInterfaceTransceiver,
                                        CmdShowInterfaceTransceiverTraits> {
 public:
  using ObjectArgType = CmdShowInterfaceTransceiverTraits::ObjectArgType;
  using RetType = CmdShowInterfaceTransceiverTraits::RetType;

  RetType queryClient(
      const HostInfo& hostInfo,
      const utils::PortList& queriedIfs);

  // Builds the model from qsfp_service transceiver info: one entry per present
  // transceiver, limited to the transceivers of the queried interfaces if any.
  static RetType createModel(
      const std::map<int, TransceiverInfo>& transceiverInfo,
      const std::vector<std::string>& queriedIfs,
      bool verbose);

  static RetType queryTransceivers(
      const HostInfo& hostInfo,
      const utils::PortList& queriedIfs,
      bool verbose);

  static void printModel(const RetType& model, std::ostream& out);

  void printOutput(const RetType& model, std::ostream& out = std::cout);

  // Canned, synthetic model (no real switch data) used to render a
  // deterministic example for the CLI reference wiki. No live switch.
  static RetType sampleModel();
};

} // namespace facebook::fboss
