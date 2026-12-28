// Copyright (c) Meta Platforms, Inc. and affiliates.

#include "fboss/cli/fboss2/commands/show/interface/phy/rx_status/CmdShowInterfacePhyRxStatus.h"
#include "fboss/cli/fboss2/CmdHandler.cpp"

#include "fboss/cli/fboss2/utils/Table.h"
#include "fboss/qsfp_service/if/gen-cpp2/QsfpService.h"
#include "thrift/lib/cpp/util/EnumUtils.h"

#include <fmt/format.h>

namespace facebook::fboss {

using utils::Table;

namespace {

Table::StyledCell flagCell(
    apache::thrift::optional_field_ref<const bool&> flag,
    Table::Style trueStyle,
    Table::Style falseStyle) {
  if (!flag.has_value()) {
    return Table::StyledCell("N/A", Table::Style::INFO);
  }
  return *flag ? Table::StyledCell("True", trueStyle)
               : Table::StyledCell("False", falseStyle);
}

std::string snrCell(apache::thrift::optional_field_ref<const float&> snr) {
  return snr.has_value() ? fmt::format("{:.2f}", *snr) : "N/A";
}

} // namespace

void CmdShowInterfacePhyRxStatus::validateArgs(
    const utils::PortList& queriedIfs,
    const utils::PhyChipType& /* chipType */) const {
  if (queriedIfs.data().empty()) {
    throw std::invalid_argument(
        "No interface specified. Usage: show interface <intf> phy rx-status");
  }
}

CmdShowInterfacePhyRxStatus::RetType CmdShowInterfacePhyRxStatus::queryClient(
    const HostInfo& hostInfo,
    const utils::PortList& queriedIfs,
    const utils::PhyChipType&) {
  auto qsfpClient =
      utils::createClient<apache::thrift::Client<QsfpService>>(hostInfo);
  RetType model;
  for (const auto& interface : queriedIfs.data()) {
    std::map<phy::Side, phy::RxSideStatus> rxStatus;
    try {
      qsfpClient->sync_getXphyRxLaneStatus(rxStatus, interface);
    } catch (const thrift::FbossBaseError& ex) {
      std::cerr << "Skipping " << interface << ": " << ex.what() << "\n";
      continue;
    }
    model.rxStatus()[interface] = std::move(rxStatus);
  }
  return model;
}

void CmdShowInterfacePhyRxStatus::printOutput(
    const RetType& model,
    std::ostream& out) {
  if (model.rxStatus()->empty()) {
    return;
  }
  Table table;
  table.setHeader(
      {"Interface",
       "Side",
       "Link Up",
       "Lane",
       "Signal Detect",
       "SD Changed",
       "CDR Lock",
       "CDR Lock Changed",
       "SNR (dB)"});
  for (const auto& [interface, sides] : *model.rxStatus()) {
    for (const auto& [side, sideStatus] : sides) {
      const auto sideName = apache::thrift::util::enumNameSafe(side);
      const auto linkUp = flagCell(
          sideStatus.linkUp(), Table::Style::GOOD, Table::Style::ERROR);
      if (sideStatus.lanes()->empty()) {
        table.addRow(
            {interface,
             sideName,
             linkUp,
             "N/A",
             "N/A",
             "N/A",
             "N/A",
             "N/A",
             "N/A"});
        continue;
      }
      for (const auto& [lane, laneStatus] : *sideStatus.lanes()) {
        table.addRow(
            {interface,
             sideName,
             linkUp,
             std::to_string(lane),
             flagCell(
                 laneStatus.signalDetectLive(),
                 Table::Style::GOOD,
                 Table::Style::ERROR),
             flagCell(
                 laneStatus.signalDetectChanged(),
                 Table::Style::WARN,
                 Table::Style::NONE),
             flagCell(
                 laneStatus.cdrLockLive(),
                 Table::Style::GOOD,
                 Table::Style::ERROR),
             flagCell(
                 laneStatus.cdrLockChanged(),
                 Table::Style::WARN,
                 Table::Style::NONE),
             snrCell(laneStatus.snr())});
      }
    }
  }
  out << table << std::endl;
}

std::string_view CmdShowInterfacePhyRxStatusTraits::description() {
  return "Reads RX signal detect, CDR lock and SNR for each lane of the external PHY (xphy) on both the system and line side of the given interfaces. Values are read from the PHY when the command runs, not from the periodically collected PHY stats, so they are available even where periodic collection of these attributes is disabled. At least one interface is required. Values the PHY does not report show as N/A.";
}

CmdShowInterfacePhyRxStatus::RetType
CmdShowInterfacePhyRxStatus::sampleModel() {
  phy::RxSideStatus sideStatus;
  sideStatus.linkUp() = true;
  for (int16_t lane = 0; lane < 2; ++lane) {
    phy::RxLaneStatus laneStatus;
    laneStatus.lane() = lane;
    laneStatus.signalDetectLive() = true;
    laneStatus.signalDetectChanged() = false;
    laneStatus.cdrLockLive() = true;
    laneStatus.cdrLockChanged() = false;
    laneStatus.snr() = 21.5;
    sideStatus.lanes()[lane] = laneStatus;
  }

  RetType model;
  model.rxStatus()["eth1/1/1"] = {
      {phy::Side::SYSTEM, sideStatus}, {phy::Side::LINE, sideStatus}};
  return model;
}

template void CmdHandler<
    CmdShowInterfacePhyRxStatus,
    CmdShowInterfacePhyRxStatusTraits>::run();
template const ValidFilterMapType CmdHandler<
    CmdShowInterfacePhyRxStatus,
    CmdShowInterfacePhyRxStatusTraits>::getValidFilters();

} // namespace facebook::fboss
