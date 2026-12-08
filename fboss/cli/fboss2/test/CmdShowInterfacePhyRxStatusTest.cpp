// Copyright (c) Meta Platforms, Inc. and affiliates.

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <thrift/lib/cpp2/reflection/testing.h>
#include <sstream>

#include "fboss/cli/fboss2/commands/show/interface/phy/rx_status/CmdShowInterfacePhyRxStatus.h"
#include "fboss/cli/fboss2/test/CmdHandlerTestBase.h"

using namespace ::testing;

namespace facebook::fboss {

namespace {

std::map<phy::Side, phy::RxSideStatus> makeRxStatus() {
  phy::RxLaneStatus lane;
  lane.lane() = 0;
  lane.signalDetectLive() = true;
  lane.signalDetectChanged() = false;
  lane.cdrLockLive() = false;
  lane.cdrLockChanged() = true;
  lane.snr() = 12.25;

  phy::RxSideStatus line;
  line.linkUp() = false;
  line.lanes() = {{0, lane}};

  return {{phy::Side::SYSTEM, phy::RxSideStatus{}}, {phy::Side::LINE, line}};
}

} // namespace

class CmdShowInterfacePhyRxStatusTestFixture : public CmdHandlerTestBase {};

TEST_F(CmdShowInterfacePhyRxStatusTestFixture, wikiDocHooks) {
  EXPECT_FALSE(CmdShowInterfacePhyRxStatusTraits::description().empty());
  EXPECT_FALSE(CmdShowInterfacePhyRxStatus::sampleModel().rxStatus()->empty());
}

TEST_F(CmdShowInterfacePhyRxStatusTestFixture, noInterfaceThrows) {
  EXPECT_THROW(
      CmdShowInterfacePhyRxStatus().queryClient(
          localhost(),
          utils::PortList(),
          utils::PhyChipType(std::vector<std::string>{})),
      std::invalid_argument);
}

TEST_F(CmdShowInterfacePhyRxStatusTestFixture, queryClientSkipsFailedPorts) {
  setupMockedAgentServer();
  const auto rxStatus = makeRxStatus();
  EXPECT_CALL(getQsfpService(), getXphyRxLaneStatus(_, Pointee(Eq("eth1/1/1"))))
      .WillOnce([&rxStatus](auto& out, auto&&) { out = rxStatus; });
  EXPECT_CALL(getQsfpService(), getXphyRxLaneStatus(_, Pointee(Eq("eth1/2/1"))))
      .WillOnce([](auto&, auto&&) {
        thrift::FbossBaseError error;
        error.message() = "no external PHY";
        throw error;
      });

  auto model = CmdShowInterfacePhyRxStatus().queryClient(
      localhost(),
      utils::PortList({"eth1/1/1", "eth1/2/1"}),
      utils::PhyChipType(std::vector<std::string>{}));

  cli::ShowInterfacePhyRxStatusModel expected;
  expected.rxStatus() = {{"eth1/1/1", rxStatus}};
  EXPECT_THRIFT_EQ(expected, model);
}

TEST_F(CmdShowInterfacePhyRxStatusTestFixture, printOutputEmptyModel) {
  std::stringstream output;
  CmdShowInterfacePhyRxStatus().printOutput(
      cli::ShowInterfacePhyRxStatusModel{}, output);
  EXPECT_TRUE(output.str().empty());
}

TEST_F(CmdShowInterfacePhyRxStatusTestFixture, printOutput) {
  cli::ShowInterfacePhyRxStatusModel model;
  model.rxStatus() = {{"eth1/1/1", makeRxStatus()}};

  std::stringstream output;
  CmdShowInterfacePhyRxStatus().printOutput(model, output);

  const std::string expected =
      " Interface  Side    Link Up  Lane  Signal Detect  SD Changed  CDR Lock  CDR Lock Changed  SNR (dB) \n"
      "-------------------------------------------------------------------------------------------------------------\n"
      " eth1/1/1   SYSTEM  N/A      N/A   N/A            N/A         N/A       N/A               N/A      \n"
      " eth1/1/1   LINE    False    0     True           False       False     True              12.25    \n\n";
  EXPECT_EQ(expected, output.str());
}

} // namespace facebook::fboss
