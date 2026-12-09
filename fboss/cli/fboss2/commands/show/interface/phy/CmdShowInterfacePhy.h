// (c) Meta Platforms, Inc. and affiliates. Confidential and proprietary.

#pragma once

#include <ctime>
#include <string_view>
#include "fboss/cli/fboss2/CmdHandler.h"
#include "fboss/cli/fboss2/commands/show/interface/CmdShowInterface.h"
#include "fboss/cli/fboss2/commands/show/interface/phy/gen-cpp2/model_types.h"
#include "fboss/cli/fboss2/utils/CmdUtils.h"
#include "fboss/cli/fboss2/utils/Table.h"
#include "fboss/lib/phy/gen-cpp2/phy_types.h"

namespace facebook::fboss {

struct CmdShowInterfacePhyTraits : public ReadCommandTraits {
  using Tags = CliTags<CliTag::Phy>;
  using ParentCmd = CmdShowInterface;
  static constexpr utils::ObjectArgTypeId ObjectArgTypeId =
      utils::ObjectArgTypeId::OBJECT_ARG_TYPE_PHY_CHIP_TYPE;
  using ObjectArgType = utils::PhyChipType;
  using RetType = cli::ShowInterfacePhyModel;

  static std::string_view description() {
    return "Shows PHY-level link state and error counters for each interface, or for the interfaces given on the command line. The ASIC's own serdes (IPHY) is read from wedge_agent; on platforms with external PHYs or retimers (XPHY), those are read from qsfp_service and shown as a second block per interface. Add asic or xphy to show only one of them. Each block starts with the link state, flap count, speed and when the data was collected, followed by, where the PHY reports them: PCS link status; RS FEC corrected and uncorrected codewords, pre-FEC BER and FEC tail (the highest symbol-error count seen in a codeword); a histogram of codewords by number of symbol errors; FEC alignment lock per FEC lane; interface type and link training; RX PMD signal detect, CDR lock, eye and SNR per serdes lane; TX PMD equalizer taps; and serdes receive parameters. The Live columns are the current state; the Changed columns show whether, or how many times, that state has changed. Rising uncorrected codewords or a FEC tail close to the code's correction limit point to a marginal link; N/A means the PHY does not report that value.";
  }
};

class CmdShowInterfacePhy
    : public CmdHandler<CmdShowInterfacePhy, CmdShowInterfacePhyTraits> {
 public:
  using ObjectArgType = CmdShowInterfacePhyTraits::ObjectArgType;
  using RetType = CmdShowInterfacePhyTraits::RetType;

  RetType queryClient(
      const HostInfo& hostInfo,
      const utils::PortList& queriedIfs,
      const utils::PhyChipType& phyChipType);
  static RetType sampleModel() {
    phy::PhySideState line;
    line.side() = phy::Side::LINE;
    line.interfaceType() = phy::InterfaceType::SR4;
    line.pcs().ensure().pcsRxStatusLive() = true;
    line.pcs()->pcsRxStatusLatched() = false;
    auto& fecLanes = *line.pcs()->rsFecState().ensure().lanes();
    for (int16_t lane = 0; lane < 16; ++lane) {
      phy::RsFecLaneState fecLane;
      fecLane.lane() = lane;
      fecLane.fecAlignmentLockLive() = true;
      fecLane.fecAlignmentLockChanged() = false;
      fecLanes[lane] = fecLane;
    }
    line.pmd()->linkTrainingStatus()->linkTrainingEnabled() = false;

    phy::PhySideStats lineStats;
    lineStats.side() = phy::Side::LINE;
    auto& rsFec = lineStats.pcs().ensure().rsFec().ensure();
    rsFec.correctedCodewords() = 180827939;
    rsFec.uncorrectedCodewords() = 83;
    rsFec.preFECBer() = 5.8875e-10;
    rsFec.preFECBerSource() = phy::PreFECBerSource::CORRECTED_BITS;
    rsFec.fecTail() = 2;
    rsFec.codewordStats() = {
        {0, 3718768377796}, {1, 17403287}, {2, 5421}, {3, 10}};
    for (int16_t symbolErrors = 4; symbolErrors < 16; ++symbolErrors) {
      (*rsFec.codewordStats())[symbolErrors] = 0;
    }

    const std::vector<int32_t> signalDetectChanges = {13, 13, 13, 14};
    for (int16_t lane = 0; lane < 4; ++lane) {
      phy::LaneState laneState;
      laneState.lane() = lane;
      laneState.signalDetectLive() = true;
      laneState.cdrLockLive() = true;
      laneState.serdesParameters()->lane() = lane;
      (*line.pmd()->lanes())[lane] = laneState;

      phy::LaneStats laneStats;
      laneStats.lane() = lane;
      laneStats.signalDetectChangedCount() = signalDetectChanges[lane];
      laneStats.cdrLockChangedCount() = 0;
      (*lineStats.pmd()->lanes())[lane] = laneStats;
    }

    phy::PhyInfo info;
    info.state()->phyChip()->type() = phy::DataPlanePhyChipType::IPHY;
    info.state()->speed() = cfg::PortSpeed::FOURHUNDREDG;
    info.state()->linkState() = true;
    info.state()->timeCollected() = static_cast<int32_t>(
        std::chrono::system_clock::to_time_t(utils::cliNow()) - 10);
    info.state()->line() = line;
    info.stats()->linkFlapCount() = 15;
    info.stats()->line() = lineStats;

    RetType model;
    model.phyInfo()["eth1/1/1"][phy::DataPlanePhyChipType::IPHY] = info;
    return model;
  }

  void printOutput(const RetType& model, std::ostream& out = std::cout);
  void printPhyInfo(
      std::ostream& out,
      phy::PhyInfo& phyInfo,
      const std::string& ifName);
  void printSideStateAndStat(
      std::ostream& out,
      phy::PhySideState& sideState,
      phy::PhySideStats& sideStats,
      const std::string& prefix);
  void printLinkTrainingInfo(
      std::ostream& out,
      phy::PmdState& pmdState,
      const std::string& prefix);
  void printPmdLaneRxInfo(
      std::ostream& out,
      phy::PhySideState& sideState,
      phy::PhySideStats& sideStats,
      const std::set<int>& pmdLanes,
      const std::string& prefix);
  void printPmdLaneTxInfo(
      std::ostream& out,
      phy::PhySideState& sideState,
      const std::set<int>& pmdLanes,
      const std::string& prefix);
  void printSerdesParametersInfo(
      std::ostream& out,
      phy::PmdState& pmdState,
      const std::string& prefix);
  Table::StyledCell makeColorCellForLiveFlag(const std::string& flag);
  RetType createModel(
      const HostInfo& hostInfo,
      const utils::PortList& queriedIfs,
      const utils::PhyChipType& phyChipType);
};

} // namespace facebook::fboss
