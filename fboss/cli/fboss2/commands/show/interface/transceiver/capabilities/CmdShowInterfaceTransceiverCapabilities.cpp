// Copyright (c) Meta Platforms, Inc. and affiliates.

#include "fboss/cli/fboss2/commands/show/interface/transceiver/capabilities/CmdShowInterfaceTransceiverCapabilities.h"
#include "fboss/cli/fboss2/CmdHandler.cpp"

#include <fmt/format.h>
#include <folly/String.h>
#include <thrift/lib/cpp/util/EnumUtils.h>
#include <algorithm>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

#include "fboss/qsfp_service/if/gen-cpp2/QsfpService.h"

namespace facebook::fboss {

namespace {

constexpr int kLabelWidth = 34;

std::string yesNo(bool value) {
  return value ? "Yes" : "No";
}

std::string polynomials(const std::vector<prbs::PrbsPolynomial>& polys) {
  if (polys.empty()) {
    return "-";
  }
  std::vector<std::string> names;
  names.reserve(polys.size());
  for (const auto& poly : polys) {
    names.push_back(apache::thrift::util::enumNameSafe(poly));
  }
  return folly::join(", ", names);
}

using Rows = std::vector<std::pair<std::string, std::string>>;

void printSection(
    const std::string& section,
    const Rows& rows,
    std::ostream& out) {
  out << "  " << section << "\n";
  for (const auto& [label, value] : rows) {
    out << fmt::format("    {:<{}}{}\n", label, kLabelWidth, value);
  }
}

} // namespace

std::string_view CmdShowInterfaceTransceiverCapabilitiesTraits::description() {
  return "Displays the diagnostic capabilities qsfp_service has discovered for the transceiver of each interface: "
         "CMIS diagnostics, VDM and CDB support, Tx/Rx output control, PRBS generator/checker support and "
         "polynomials, loopback, SNR and precoding override support, the C-CMIS datapath alarms (Tx/Rx Loss of Alignment, Remote Fault "
         "and Local Fault) and PCS alarms the module reports, and the Meta custom features (mode mismatch flag, DSP "
         "and laser temperature margins). With no interfaces given, it shows every present transceiver and its "
         "programmed interfaces.";
}

CmdShowInterfaceTransceiverCapabilities::RetType
CmdShowInterfaceTransceiverCapabilities::createModel(
    const std::map<int, TransceiverInfo>& transceiverInfo,
    const std::vector<std::string>& queriedIfs) {
  const std::unordered_set<std::string> queriedIfSet(
      queriedIfs.begin(), queriedIfs.end());

  RetType model;
  for (const auto& [tcvrId, tcvrInfo] : transceiverInfo) {
    const auto& tcvrState = *tcvrInfo.tcvrState();
    if (!*tcvrState.present()) {
      continue;
    }
    if (queriedIfSet.empty()) {
      std::vector<std::string> ports;
      for (const auto& [portName, _] : *tcvrState.portNameToHostLanes()) {
        ports.push_back(portName);
      }
      std::sort(ports.begin(), ports.end(), utils::comparePortName);
      cli::TransceiverCapabilitiesEntry entry;
      entry.name() = *tcvrState.tcvrName();
      entry.transceiverId() = tcvrId;
      entry.diagsCapability() = *tcvrState.diagCapability();
      entry.interfaces() = std::move(ports);
      model.entries()->push_back(std::move(entry));
      continue;
    }
    for (const auto& portName : *tcvrState.interfaces()) {
      if (queriedIfSet.contains(portName)) {
        cli::TransceiverCapabilitiesEntry entry;
        entry.name() = portName;
        entry.transceiverId() = tcvrId;
        entry.diagsCapability() = *tcvrState.diagCapability();
        model.entries()->push_back(std::move(entry));
      }
    }
  }
  if (!queriedIfSet.empty()) {
    std::sort(
        model.entries()->begin(),
        model.entries()->end(),
        [](const auto& a, const auto& b) {
          return utils::comparePortName(*a.name(), *b.name());
        });
  }
  return model;
}

CmdShowInterfaceTransceiverCapabilities::RetType
CmdShowInterfaceTransceiverCapabilities::queryClient(
    const HostInfo& hostInfo,
    const utils::PortList& queriedIfs) {
  std::map<int, TransceiverInfo> transceiverInfo;
  auto qsfpClient =
      utils::createClient<apache::thrift::Client<QsfpService>>(hostInfo);
  qsfpClient->sync_getTransceiverInfo(transceiverInfo, {});
  return createModel(transceiverInfo, queriedIfs.data());
}

void CmdShowInterfaceTransceiverCapabilities::printOutput(
    const RetType& model,
    std::ostream& out) {
  if (model.entries()->empty()) {
    out << "No transceiver capabilities available\n";
    return;
  }
  bool first = true;
  for (const auto& entry : *model.entries()) {
    if (!first) {
      out << "\n";
    }
    first = false;
    const auto& diags = *entry.diagsCapability();
    out << *entry.name();
    if (const auto& interfaces = entry.interfaces()) {
      out << "  Interfaces: "
          << (interfaces->empty() ? "none" : folly::join(", ", *interfaces));
    }
    out << "\n";

    printSection(
        "General",
        {
            {"Diagnostics", yesNo(*diags.diagnostics())},
            {"VDM", yesNo(*diags.vdm())},
            {"CDB", yesNo(*diags.cdb())},
            {"Tx Output Control", yesNo(*diags.txOutputControl())},
            {"Rx Output Control", yesNo(*diags.rxOutputControl())},
        },
        out);

    printSection(
        "PRBS",
        {
            {"Line", yesNo(*diags.prbsLine())},
            {"System", yesNo(*diags.prbsSystem())},
            {"Line Polynomials", polynomials(*diags.prbsLineCapabilities())},
            {"System Polynomials",
             polynomials(*diags.prbsSystemCapabilities())},
        },
        out);

    Rows loopback = {
        {"Line", yesNo(*diags.loopbackLine())},
        {"System", yesNo(*diags.loopbackSystem())},
    };
    if (const auto& lbCap = diags.loopbackCapability()) {
      loopback.insert(
          loopback.end(),
          {
              {"Media Side Output", yesNo(*lbCap->mediaSideOutput())},
              {"Media Side Input", yesNo(*lbCap->mediaSideInput())},
              {"Host Side Output", yesNo(*lbCap->hostSideOutput())},
              {"Host Side Input", yesNo(*lbCap->hostSideInput())},
              {"Per-Lane Host Side", yesNo(*lbCap->perLaneHostSide())},
              {"Per-Lane Media Side", yesNo(*lbCap->perLaneMediaSide())},
              {"Simultaneous Host and Media Side",
               yesNo(*lbCap->simultaneousHostAndMediaSide())},
          });
    }
    printSection("Loopback", loopback, out);

    printSection(
        "SNR",
        {
            {"Line", yesNo(*diags.snrLine())},
            {"System", yesNo(*diags.snrSystem())},
        },
        out);

    printSection(
        "Precoding",
        {
            {"Line", yesNo(*diags.precodingSupport()->line())},
            {"System", yesNo(*diags.precodingSupport()->system())},
        },
        out);

    printSection(
        "Datapath Alarms",
        {
            {"Tx LOA / RF / LF",
             fmt::format(
                 "{} / {} / {}",
                 yesNo(*diags.datapathTxLossOfAlignment()),
                 yesNo(*diags.datapathTxRemoteFault()),
                 yesNo(*diags.datapathTxLocalFault()))},
            {"Rx LOA / RF / LF",
             fmt::format(
                 "{} / {} / {}",
                 yesNo(*diags.datapathRxLossOfAlignment()),
                 yesNo(*diags.datapathRxRemoteFault()),
                 yesNo(*diags.datapathRxLocalFault()))},
            {"Tx / Rx PCS Alarm",
             fmt::format(
                 "{} / {}",
                 yesNo(*diags.datapathTxPcsAlarm()),
                 yesNo(*diags.datapathRxPcsAlarm()))},
        },
        out);

    printSection(
        "Meta Custom",
        {
            {"Mode Mismatch Flag", yesNo(*diags.modeMismatchFlag())},
            {"DSP Temp Margin", yesNo(*diags.dspTempMargin())},
            {"Laser Temp Margin", yesNo(*diags.laserTempMargin())},
        },
        out);
  }
}

CmdShowInterfaceTransceiverCapabilities::RetType
CmdShowInterfaceTransceiverCapabilities::sampleModel() {
  DiagsCapability coherent;
  coherent.diagnostics() = true;
  coherent.vdm() = true;
  coherent.cdb() = true;
  coherent.txOutputControl() = true;
  coherent.rxOutputControl() = true;
  coherent.prbsLine() = true;
  coherent.prbsSystem() = true;
  coherent.prbsLineCapabilities() = {prbs::PrbsPolynomial::PRBS31Q};
  coherent.prbsSystemCapabilities() = {
      prbs::PrbsPolynomial::PRBS13Q, prbs::PrbsPolynomial::PRBS31Q};
  coherent.loopbackLine() = true;
  coherent.loopbackSystem() = true;
  coherent.snrLine() = true;
  coherent.snrSystem() = true;
  coherent.datapathTxLossOfAlignment() = true;
  coherent.datapathTxRemoteFault() = true;
  coherent.datapathTxLocalFault() = true;
  coherent.datapathRxRemoteFault() = true;
  coherent.datapathRxLocalFault() = true;

  DiagsCapability grey;
  grey.diagnostics() = true;
  grey.vdm() = true;
  grey.cdb() = true;
  grey.txOutputControl() = true;
  grey.rxOutputControl() = true;
  grey.snrLine() = true;
  grey.snrSystem() = true;
  grey.precodingSupport()->line() = true;
  grey.precodingSupport()->system() = true;
  grey.modeMismatchFlag() = true;

  cli::TransceiverCapabilitiesEntry coherentEntry;
  coherentEntry.name() = "eth1/9";
  coherentEntry.transceiverId() = 8;
  coherentEntry.diagsCapability() = coherent;
  coherentEntry.interfaces() = {"eth1/9/1"};

  cli::TransceiverCapabilitiesEntry greyEntry;
  greyEntry.name() = "eth1/10";
  greyEntry.transceiverId() = 9;
  greyEntry.diagsCapability() = grey;
  greyEntry.interfaces() = {"eth1/10/1", "eth1/10/5"};

  RetType model;
  model.entries() = {coherentEntry, greyEntry};
  return model;
}

// Template instantiations
template void CmdHandler<
    CmdShowInterfaceTransceiverCapabilities,
    CmdShowInterfaceTransceiverCapabilitiesTraits>::run();
template const ValidFilterMapType CmdHandler<
    CmdShowInterfaceTransceiverCapabilities,
    CmdShowInterfaceTransceiverCapabilitiesTraits>::getValidFilters();

} // namespace facebook::fboss
