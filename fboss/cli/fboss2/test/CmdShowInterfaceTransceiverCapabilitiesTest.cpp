// Copyright (c) Meta Platforms, Inc. and affiliates.

#include <gtest/gtest.h>

#include <sstream>

#include "fboss/cli/fboss2/commands/show/interface/transceiver/capabilities/CmdShowInterfaceTransceiverCapabilities.h"
#include "fboss/cli/fboss2/test/CmdHandlerTestBase.h"

namespace facebook::fboss {

namespace {

TransceiverInfo makeTransceiverInfo(
    const std::string& tcvrName,
    bool present,
    const std::vector<std::string>& programmedPorts,
    const std::vector<std::string>& interfaces,
    const DiagsCapability& diags) {
  TransceiverInfo info;
  info.tcvrState()->tcvrName() = tcvrName;
  info.tcvrState()->present() = present;
  for (const auto& port : programmedPorts) {
    info.tcvrState()->portNameToHostLanes()[port] = {0};
  }
  info.tcvrState()->interfaces() =
      std::set<std::string>(interfaces.begin(), interfaces.end());
  info.tcvrState()->diagCapability() = diags;
  return info;
}

std::vector<std::string> entryNames(
    const cli::ShowInterfaceTransceiverCapabilitiesModel& model) {
  std::vector<std::string> names;
  for (const auto& entry : *model.entries()) {
    names.push_back(*entry.name());
  }
  return names;
}

} // namespace

class CmdShowInterfaceTransceiverCapabilitiesTestFixture
    : public CmdHandlerTestBase {
 public:
  void SetUp() override {
    CmdHandlerTestBase::SetUp();
    DiagsCapability coherent;
    coherent.datapathRxLocalFault() = true;
    DiagsCapability grey;
    grey.snrLine() = true;
    transceiverInfo_[8] = makeTransceiverInfo(
        "eth1/9", true, {"eth1/9/1"}, {"eth1/9/1", "eth1/9/3"}, coherent);
    transceiverInfo_[9] = makeTransceiverInfo(
        "eth1/10",
        true,
        {"eth1/10/5", "eth1/10/1"},
        {"eth1/10/1", "eth1/10/5"},
        grey);
    // Present but with no programmed ports
    transceiverInfo_[1] =
        makeTransceiverInfo("eth1/2", true, {}, {"eth1/2/1"}, grey);
    // Not present, so never shown
    transceiverInfo_[3] =
        makeTransceiverInfo("eth1/4", false, {"eth1/4/1"}, {"eth1/4/1"}, grey);
  }

 protected:
  std::map<int, TransceiverInfo> transceiverInfo_;
};

TEST_F(CmdShowInterfaceTransceiverCapabilitiesTestFixture, wikiDocHooks) {
  EXPECT_FALSE(
      CmdShowInterfaceTransceiverCapabilitiesTraits::description().empty());
  EXPECT_FALSE(
      CmdShowInterfaceTransceiverCapabilities::sampleModel()
          .entries()
          ->empty());
}

// With no interfaces given, every present transceiver is shown with its
// programmed ports, including transceivers with none.
TEST_F(
    CmdShowInterfaceTransceiverCapabilitiesTestFixture,
    defaultShowsPresentTransceivers) {
  auto model = CmdShowInterfaceTransceiverCapabilities::createModel(
      transceiverInfo_, {});

  EXPECT_EQ(
      entryNames(model),
      std::vector<std::string>({"eth1/2", "eth1/9", "eth1/10"}));
  const auto& entries = *model.entries();
  EXPECT_EQ(*entries[0].interfaces(), std::vector<std::string>());
  EXPECT_EQ(*entries[1].interfaces(), std::vector<std::string>({"eth1/9/1"}));
  EXPECT_EQ(
      *entries[2].interfaces(),
      std::vector<std::string>({"eth1/10/1", "eth1/10/5"}));
  EXPECT_EQ(*entries[1].transceiverId(), 8);
  EXPECT_TRUE(*entries[1].diagsCapability()->datapathRxLocalFault());
  EXPECT_FALSE(*entries[1].diagsCapability()->snrLine());
}

// A queried interface is shown if it belongs to a present transceiver, even if
// it isn't currently programmed.
TEST_F(CmdShowInterfaceTransceiverCapabilitiesTestFixture, queriedInterfaces) {
  auto model = CmdShowInterfaceTransceiverCapabilities::createModel(
      transceiverInfo_, {"eth1/9/3", "eth1/4/1", "eth1/10/1"});

  EXPECT_EQ(
      entryNames(model), std::vector<std::string>({"eth1/9/3", "eth1/10/1"}));
  for (const auto& entry : *model.entries()) {
    EXPECT_FALSE(entry.interfaces().has_value());
  }
}

TEST_F(CmdShowInterfaceTransceiverCapabilitiesTestFixture, printOutput) {
  DiagsCapability diags;
  diags.diagnostics() = true;
  diags.vdm() = true;
  diags.cdb() = true;
  diags.txOutputControl() = true;
  diags.prbsLine() = true;
  diags.prbsLineCapabilities() = {prbs::PrbsPolynomial::PRBS31Q};
  diags.loopbackSystem() = true;
  diags.snrLine() = true;
  diags.snrSystem() = true;
  diags.precodingSupport()->system() = true;
  diags.datapathTxLossOfAlignment() = true;
  diags.datapathTxRemoteFault() = true;
  diags.datapathTxLocalFault() = true;
  diags.datapathRxRemoteFault() = true;
  diags.datapathRxLocalFault() = true;

  cli::TransceiverCapabilitiesEntry entry;
  entry.name() = "eth1/9/1";
  entry.transceiverId() = 8;
  entry.diagsCapability() = diags;
  cli::ShowInterfaceTransceiverCapabilitiesModel model;
  model.entries() = {entry};

  std::stringstream ss;
  CmdShowInterfaceTransceiverCapabilities().printOutput(model, ss);

  const std::string expected =
      "eth1/9/1\n"
      "  General\n"
      "    Diagnostics                       Yes\n"
      "    VDM                               Yes\n"
      "    CDB                               Yes\n"
      "    Tx Output Control                 Yes\n"
      "    Rx Output Control                 No\n"
      "  PRBS\n"
      "    Line                              Yes\n"
      "    System                            No\n"
      "    Line Polynomials                  PRBS31Q\n"
      "    System Polynomials                -\n"
      "  Loopback\n"
      "    Line                              No\n"
      "    System                            Yes\n"
      "  SNR\n"
      "    Line                              Yes\n"
      "    System                            Yes\n"
      "  Precoding\n"
      "    Line                              No\n"
      "    System                            Yes\n"
      "  Datapath Alarms\n"
      "    Tx LOA / RF / LF                  Yes / Yes / Yes\n"
      "    Rx LOA / RF / LF                  No / Yes / Yes\n"
      "    Tx / Rx PCS Alarm                 No / No\n"
      "  Meta Custom\n"
      "    Mode Mismatch Flag                No\n"
      "    DSP Temp Margin                   No\n"
      "    Laser Temp Margin                 No\n";
  EXPECT_EQ(ss.str(), expected);
}

// Per-transceiver entries list their programmed ports in the header
TEST_F(
    CmdShowInterfaceTransceiverCapabilitiesTestFixture,
    printTransceiverHeader) {
  cli::TransceiverCapabilitiesEntry withPorts;
  withPorts.name() = "eth1/10";
  withPorts.interfaces() = {"eth1/10/1", "eth1/10/5"};
  cli::TransceiverCapabilitiesEntry withoutPorts;
  withoutPorts.name() = "eth1/2";
  withoutPorts.interfaces() = std::vector<std::string>();
  cli::ShowInterfaceTransceiverCapabilitiesModel model;
  model.entries() = {withPorts, withoutPorts};

  std::stringstream ss;
  CmdShowInterfaceTransceiverCapabilities().printOutput(model, ss);

  EXPECT_NE(
      ss.str().find("eth1/10  Interfaces: eth1/10/1, eth1/10/5\n  General\n"),
      std::string::npos);
  EXPECT_NE(
      ss.str().find("\neth1/2  Interfaces: none\n  General\n"),
      std::string::npos);
}

TEST_F(CmdShowInterfaceTransceiverCapabilitiesTestFixture, printEmpty) {
  std::stringstream ss;
  CmdShowInterfaceTransceiverCapabilities().printOutput({}, ss);
  EXPECT_EQ(ss.str(), "No transceiver capabilities available\n");
}

} // namespace facebook::fboss
