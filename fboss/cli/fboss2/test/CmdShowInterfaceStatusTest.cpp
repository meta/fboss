// (c) Facebook, Inc. and its affiliates. Confidential and proprietary.

#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <thrift/lib/cpp2/reflection/testing.h>

#include "fboss/cli/fboss2/commands/show/interface/status/CmdShowInterfaceStatus.h"
#include "fboss/cli/fboss2/commands/show/interface/status/gen-cpp2/model_types.h"
#include "fboss/cli/fboss2/test/CmdHandlerTestBase.h"

using namespace ::testing;

namespace facebook::fboss {

std::map<int32_t, facebook::fboss::PortInfoThrift> createStatusPorts() {
  std::map<int32_t, facebook::fboss::PortInfoThrift> portMap;

  facebook::fboss::PortInfoThrift portEntry1;
  portEntry1.portId() = 1;
  portEntry1.name() = "eth1/1/1";
  portEntry1.description() = "u-001: ssw001.s001 (F=spine:L=d-050)";
  portEntry1.operState() = facebook::fboss::PortOperState::UP;
  portEntry1.vlans() = {2001};
  portEntry1.speedMbps() = 100000;

  facebook::fboss::TransceiverIdxThrift transceiverId1;
  transceiverId1.transceiverId() = 100;
  portEntry1.transceiverIdx() = transceiverId1;

  facebook::fboss::PortInfoThrift portEntry2;
  portEntry2.portId() = 2;
  portEntry2.name() = "eth2/1/1";
  portEntry2.description() =
      "d-043: rsw043.p050 (F=rack:L=u-001:D=xyz2.0001.0050.0043)";
  portEntry2.operState() = facebook::fboss::PortOperState::UP;
  portEntry2.vlans() = {2002};
  portEntry2.speedMbps() = 200000;

  facebook::fboss::TransceiverIdxThrift transceiverId2;
  transceiverId2.transceiverId() = 101;
  portEntry2.transceiverIdx() = transceiverId2;

  facebook::fboss::PortInfoThrift portEntry3;
  portEntry3.portId() = 3;
  portEntry3.name() = "eth3/1/1";
  portEntry3.description() = "u-044: unused";
  portEntry3.operState() = facebook::fboss::PortOperState::DOWN;
  portEntry3.vlans() = {2003};
  portEntry3.speedMbps() = 400000;

  facebook::fboss::TransceiverIdxThrift transceiverId3;
  transceiverId3.transceiverId() = 102;
  portEntry3.transceiverIdx() = transceiverId3;

  portMap[folly::copy(portEntry1.portId().value())] = portEntry1;
  portMap[folly::copy(portEntry2.portId().value())] = portEntry2;
  portMap[folly::copy(portEntry3.portId().value())] = portEntry3;

  return portMap;
}

std::map<int32_t, facebook::fboss::TransceiverInfo> createStatusTransceivers() {
  std::map<int32_t, facebook::fboss::TransceiverInfo> transceivers;

  facebook::fboss::TransceiverInfo transceiver1;
  facebook::fboss::Vendor vendor1;
  vendor1.name() = "INTEL CORP";
  vendor1.partNumber() = "SPTSBP2CLCKS";
  transceiver1.tcvrState()->vendor() = vendor1;

  facebook::fboss::TransceiverInfo transceiver2;
  facebook::fboss::Vendor vendor2;
  vendor2.name() = "INNOLIGHT";
  vendor2.partNumber() = "TR-FC13H-HFB";
  transceiver2.tcvrState()->vendor() = vendor2;

  transceivers[100] = transceiver1;
  transceivers[101] = transceiver2;

  return transceivers;
}

namespace {

// eth3/1/1 has a transceiver that qsfp_service does not report; eth4/1/1 has
// no transceiver and no VLAN.
cli::ShowIntStatusModel createUnpopulatedPortsModel() {
  cli::InterfaceStatus unusedPort;
  unusedPort.name() = "eth3/1/1";
  unusedPort.description() = "u-044: unused";
  unusedPort.status() = "down";
  unusedPort.vlan() = 2003;
  unusedPort.speed() = "400G";
  unusedPort.vendor() = "Not Present";
  unusedPort.mpn() = "Not Present";

  cli::InterfaceStatus noTransceiverPort;
  noTransceiverPort.name() = "eth4/1/1";
  noTransceiverPort.status() = "down";
  noTransceiverPort.speed() = "100G";
  noTransceiverPort.vendor() = "Not Present";
  noTransceiverPort.mpn() = "Not Present";

  cli::ShowIntStatusModel model;
  model.interfaces() = {unusedPort, noTransceiverPort};
  return model;
}

} // namespace

class CmdShowInterfaceStatusTestFixture : public CmdHandlerTestBase {
 public:
  std::map<int32_t, facebook::fboss::PortInfoThrift> portEntries;
  std::map<int32_t, facebook::fboss::TransceiverInfo> transceiverInfo;
  std::vector<std::string> queriedEntries;
  void SetUp() override {
    CmdHandlerTestBase::SetUp();
    portEntries = createStatusPorts();
    transceiverInfo = createStatusTransceivers();
  }
};

TEST_F(CmdShowInterfaceStatusTestFixture, queryClient) {
  setupMockedAgentServer();
  facebook::fboss::PortInfoThrift noTransceiverPort;
  noTransceiverPort.portId() = 4;
  noTransceiverPort.name() = "eth4/1/1";
  noTransceiverPort.operState() = facebook::fboss::PortOperState::DOWN;
  noTransceiverPort.speedMbps() = 100000;
  portEntries[4] = noTransceiverPort;
  EXPECT_CALL(getMockAgent(), getAllPortInfo(_)).WillOnce([&](auto& entries) {
    entries = portEntries;
  });
  std::vector<int32_t> requestedTransceivers;
  EXPECT_CALL(getQsfpService(), getTransceiverInfo(_, _))
      .WillOnce([&](auto& entries, auto transceiverIds) {
        requestedTransceivers = *transceiverIds;
        entries = transceiverInfo;
      });

  const std::vector<std::string> queriedIfs{"eth4/1/1", "eth3/1/1"};
  auto model = CmdShowInterfaceStatus().queryClient(localhost(), queriedIfs);

  const std::vector<int32_t> expectedTransceivers{100, 101, 102};
  EXPECT_EQ(requestedTransceivers, expectedTransceivers);
  EXPECT_THRIFT_EQ(createUnpopulatedPortsModel(), model);
}

TEST_F(CmdShowInterfaceStatusTestFixture, createModel) {
  auto cmd = CmdShowInterfaceStatus();
  auto model = cmd.createModel(portEntries, transceiverInfo, queriedEntries);
  auto statusModel = model.interfaces().value();

  EXPECT_EQ(statusModel.size(), 3);

  EXPECT_EQ(statusModel[0].name().value(), "eth1/1/1");
  ASSERT_TRUE(statusModel[0].vlan().has_value());
  EXPECT_EQ(*apache::thrift::get_pointer(statusModel[0].vlan()), 2001);
  EXPECT_EQ(statusModel[0].speed().value(), "100G");
  EXPECT_EQ(statusModel[0].vendor().value(), "INTEL CORP");
  EXPECT_EQ(statusModel[0].mpn().value(), "SPTSBP2CLCKS");

  EXPECT_EQ(statusModel[1].name().value(), "eth2/1/1");
  ASSERT_TRUE(statusModel[1].vlan().has_value());
  EXPECT_EQ(*apache::thrift::get_pointer(statusModel[1].vlan()), 2002);
  EXPECT_EQ(statusModel[1].speed().value(), "200G");
  EXPECT_EQ(statusModel[1].vendor().value(), "INNOLIGHT");
  EXPECT_EQ(statusModel[1].mpn().value(), "TR-FC13H-HFB");

  EXPECT_EQ(statusModel[2].name().value(), "eth3/1/1");
  ASSERT_TRUE(statusModel[2].vlan().has_value());
  EXPECT_EQ(*apache::thrift::get_pointer(statusModel[2].vlan()), 2003);
  EXPECT_EQ(statusModel[2].speed().value(), "400G");
  EXPECT_EQ(statusModel[2].vendor().value(), "Not Present");
  EXPECT_EQ(statusModel[2].mpn().value(), "Not Present");
}

TEST_F(CmdShowInterfaceStatusTestFixture, printOutput) {
  auto cmd = CmdShowInterfaceStatus();
  auto model = cmd.createModel(portEntries, transceiverInfo, queriedEntries);

  std::stringstream ss;
  cmd.printOutput(model, ss);

  std::string output = ss.str();

  std::string expectedOutput =
      " Interface  Description                                                Status  Vlan  Speed  Vendor       Part Number  \n"
      "------------------------------------------------------------------------------------------------------------------------------\n"
      " eth1/1/1   u-001: ssw001.s001 (F=spine:L=d-050)                       up      2001  100G   INTEL CORP   SPTSBP2CLCKS \n"
      " eth2/1/1   d-043: rsw043.p050 (F=rack:L=u-001:D=xyz2.0001.0050.0043)  up      2002  200G   INNOLIGHT    TR-FC13H-HFB \n"
      " eth3/1/1   u-044: unused                                              down    2003  400G   Not Present  Not Present  \n\n";

  EXPECT_EQ(output, expectedOutput);
}

TEST_F(CmdShowInterfaceStatusTestFixture, printOutputWithoutVlan) {
  std::stringstream ss;
  CmdShowInterfaceStatus().printOutput(createUnpopulatedPortsModel(), ss);

  std::string expectedOutput =
      " Interface  Description    Status  Vlan  Speed  Vendor       Part Number \n"
      "---------------------------------------------------------------------------------\n"
      " eth3/1/1   u-044: unused  down    2003  400G   Not Present  Not Present \n"
      " eth4/1/1                  down    --    100G   Not Present  Not Present \n\n";

  EXPECT_EQ(ss.str(), expectedOutput);
}

// CLI reference wiki hooks: a human description and a non-empty sample model.
// Property checks only (no golden text).
TEST_F(CmdShowInterfaceStatusTestFixture, wikiDocHooks) {
  EXPECT_FALSE(CmdShowInterfaceStatusTraits::description().empty());
  EXPECT_FALSE(CmdShowInterfaceStatus::sampleModel().interfaces()->empty());
}

TEST_F(CmdShowInterfaceStatusTestFixture, createModelRejectsUnknownPort) {
  EXPECT_THAT(
      [&] {
        CmdShowInterfaceStatus().createModel(
            portEntries, transceiverInfo, {"eth1/1/1", "eth9/9/9"});
      },
      ThrowsMessage<std::invalid_argument>(StrEq("Unknown port(s): eth9/9/9")));
}

TEST_F(CmdShowInterfaceStatusTestFixture, createModelFiltersKnownPorts) {
  auto model = CmdShowInterfaceStatus().createModel(
      portEntries, transceiverInfo, {"eth2/1/1"});

  ASSERT_EQ(model.interfaces()->size(), 1);
  EXPECT_EQ(*model.interfaces()->front().name(), "eth2/1/1");
}

} // namespace facebook::fboss
