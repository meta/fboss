// (c) Facebook, Inc. and its affiliates. Confidential and proprietary.

#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <thrift/lib/cpp2/reflection/testing.h>

#include <folly/IPAddressV4.h>

#include "fboss/agent/AddressUtil.h"

#include "fboss/cli/fboss2/commands/show/lldp/CmdShowLldp.h"
#include "fboss/cli/fboss2/commands/show/lldp/gen-cpp2/model_types.h"
#include "fboss/cli/fboss2/test/CmdHandlerTestBase.h"

using namespace ::testing;

namespace facebook::fboss {

/*
 * Set up test data
 */
std::vector<facebook::fboss::LinkNeighborThrift> createLldpEntries() {
  facebook::fboss::LinkNeighborThrift lldpEntry1;
  lldpEntry1.localPort() = 102;
  lldpEntry1.systemName() = "fsw001.p001.f01.atn1";
  lldpEntry1.printablePortId() = "Ethernet3/2/1";
  lldpEntry1.localPortName() = "eth1/1/1";
  lldpEntry1.systemDescription() = "FBOSS";

  fboss::LinkNeighborThrift lldpEntry2;
  lldpEntry2.localPort() = 106;
  lldpEntry2.systemName() = "fsw002.p001.f01.atn1";
  lldpEntry2.printablePortId() = "Ethernet3/2/1";
  lldpEntry2.localPortName() = "eth2/1/1";
  lldpEntry2.systemDescription() = "FBOSS";

  fboss::LinkNeighborThrift lldpEntry3;
  lldpEntry3.localPort() = 110;
  lldpEntry3.systemName() = "fsw003.p001.f01.atn1";
  lldpEntry3.printablePortId() = "Ethernet3/2/1";
  lldpEntry3.localPortName() = "eth3/1/1";
  lldpEntry3.systemDescription() = "FBOSS";

  fboss::LinkNeighborThrift lldpEntry4;
  lldpEntry4.localPort() = 114;
  lldpEntry4.systemName() = "fsw004.p001.f01.atn1";
  lldpEntry4.printablePortId() = "Ethernet3/2/1";
  lldpEntry4.localPortName() = "eth3/2/1";
  lldpEntry4.systemDescription() = "FBOSS";

  fboss::LinkNeighborThrift lldpEntry5;
  lldpEntry5.localPort() = 118;
  lldpEntry5.systemName() = "fsw005.p001.f01.atn1";
  lldpEntry5.printablePortId() = "Ethernet3/2/1";
  lldpEntry5.localPortName() = "eth3/10/1";
  lldpEntry5.systemDescription() = "FBOSS";

  std::vector<fboss::LinkNeighborThrift> entries{
      lldpEntry1, lldpEntry2, lldpEntry3, lldpEntry4, lldpEntry5};
  return entries;
}

std::map<int32_t, facebook::fboss::PortInfoThrift> createPortInfo() {
  facebook::fboss::PortInfoThrift entry1;
  entry1.portId() = 102;
  entry1.operState() = facebook::fboss::PortOperState::UP;
  entry1.description() = "u-001: fsw001.p001 (F=spine:L=d-051)";

  facebook::fboss::PortInfoThrift entry2;
  entry2.portId() = 106;
  entry2.operState() = facebook::fboss::PortOperState::UP;
  entry2.description() = "u-001: fsw002.p001 (F=spine:L=d-051)";

  facebook::fboss::PortInfoThrift entry3;
  entry3.portId() = 110;
  entry3.operState() = facebook::fboss::PortOperState::UP;
  entry3.description() = "u-001: fsw003.p001 (F=spine:L=d-051)";

  facebook::fboss::PortInfoThrift entry4;
  entry4.portId() = 114;
  entry4.operState() = facebook::fboss::PortOperState::UP;
  entry4.description() = "u-001: fsw004.p001 (F=spine:L=d-051)";

  facebook::fboss::PortInfoThrift entry5;
  entry5.portId() = 118;
  entry5.operState() = facebook::fboss::PortOperState::UP;
  entry5.description() = "u-001: fsw005.p001 (F=spine:L=d-051)";

  std::map<int32_t, facebook::fboss::PortInfoThrift> portEntries;
  portEntries.insert(std::make_pair(1, entry1));
  portEntries.insert(std::make_pair(2, entry2));
  portEntries.insert(std::make_pair(3, entry3));
  portEntries.insert(std::make_pair(4, entry4));
  portEntries.insert(std::make_pair(5, entry5));

  return portEntries;
}

namespace {

facebook::fboss::PortInfoThrift makeLldpPort(
    int32_t portId,
    const std::string& name,
    facebook::fboss::PortOperState operState,
    const std::string& description) {
  facebook::fboss::PortInfoThrift port;
  port.portId() = portId;
  port.name() = name;
  port.operState() = operState;
  port.description() = description;
  return port;
}

facebook::fboss::LinkNeighborThrift makeNeighbor(
    int32_t localPort,
    const std::string& localPortName,
    const std::string& remotePort) {
  facebook::fboss::LinkNeighborThrift neighbor;
  neighbor.localPort() = localPort;
  neighbor.localPortName() = localPortName;
  neighbor.printablePortId() = remotePort;
  return neighbor;
}

cli::LldpEntry makeLldpEntry(
    const std::string& localPort,
    const std::string& status,
    const std::string& expectedPeer,
    const std::string& systemName,
    const std::string& remotePort,
    const std::string& remotePlatform,
    const std::string& remotePortDescription) {
  cli::LldpEntry entry;
  entry.localPort() = localPort;
  entry.status() = status;
  entry.expectedPeer() = expectedPeer;
  entry.systemName() = systemName;
  entry.remotePort() = remotePort;
  entry.remotePlatform() = remotePlatform;
  entry.remotePortDescription() = remotePortDescription;
  return entry;
}

} // namespace

class CmdShowLldpTestFixture : public CmdHandlerTestBase {
 public:
  std::vector<fboss::LinkNeighborThrift> lldpEntries;
  std::map<int32_t, facebook::fboss::PortInfoThrift> portEntries;
  std::vector<std::string> queriedIfs;
  folly::IPAddressV4 hostIp;

  void SetUp() override {
    CmdHandlerTestBase::SetUp();
    lldpEntries = createLldpEntries();
    portEntries = createPortInfo();
    hostIp = folly::IPAddressV4::tryFromString("127.0.0.1").value();
  }

  // Names each local port after the LLDP entry seen on it.
  void nameLocalPorts() {
    for (auto& [_, portInfo] : portEntries) {
      for (const auto& entry : lldpEntries) {
        if (*entry.localPort() == *portInfo.portId()) {
          portInfo.name() = *entry.localPortName();
        }
      }
    }
  }
};

TEST_F(CmdShowLldpTestFixture, createModel) {
  auto cmd = CmdShowLldp();
  auto model = cmd.createModel(lldpEntries, portEntries, queriedIfs);
  auto entries = model.lldpEntries().value();

  EXPECT_EQ(entries.size(), 5);

  EXPECT_EQ(entries[0].localPort().value(), "eth1/1/1");
  EXPECT_EQ(entries[0].systemName().value(), "fsw001.p001.f01.atn1");
  EXPECT_EQ(entries[0].remotePort().value(), "Ethernet3/2/1");

  EXPECT_EQ(entries[1].localPort().value(), "eth2/1/1");
  EXPECT_EQ(entries[1].systemName().value(), "fsw002.p001.f01.atn1");
  EXPECT_EQ(entries[1].remotePort().value(), "Ethernet3/2/1");

  EXPECT_EQ(entries[2].localPort().value(), "eth3/1/1");
  EXPECT_EQ(entries[2].systemName().value(), "fsw003.p001.f01.atn1");
  EXPECT_EQ(entries[2].remotePort().value(), "Ethernet3/2/1");
}

TEST_F(CmdShowLldpTestFixture, extractExpectedPort) {
  const std::vector<std::string> descriptions{
      // Minipack: the second space-separated token.
      "d-001: rsw001.p050 (F=rack:L=u-001:D=vll2.0001.0050.0001)",
      // Wedge: the peer comes first, followed by ':' and its port.
      "fsw001.p062.f01.vll3:eth4/1/1",
      "ssw001.s001.f01.vll1:eth1/1/1",
      "ctsw001.c081.f00.lol1:Ethernet5/4/1",
      "rsw001.p001.f01.vll1:eth1/1/1",
      "rusw001.u001.c081.lol1:eth1/1/1",
      "rtsw001.u001.c081.lol1:eth1/1/1",
      "resw001.r001.c081.lol1:eth1/1/1",
      // Glacier: the local port comes first.
      "et2-1-1.xsw001.x022.uco1:T=us:U=facebook",
      "et5-20-1.bag351.nao3:T=us:U=facebook",
      "et6-1-1.fa001-du001.ftw5:T=usIF:U=facebook",
  };
  const std::map<std::string, std::string> expected{
      {"d-001: rsw001.p050 (F=rack:L=u-001:D=vll2.0001.0050.0001)",
       "rsw001.p050"},
      {"fsw001.p062.f01.vll3:eth4/1/1", "fsw001.p062.f01.vll3"},
      {"ssw001.s001.f01.vll1:eth1/1/1", "ssw001.s001"},
      {"ctsw001.c081.f00.lol1:Ethernet5/4/1", "ctsw001.c081"},
      {"rsw001.p001.f01.vll1:eth1/1/1", "rsw001.p001"},
      {"rusw001.u001.c081.lol1:eth1/1/1", "rusw001.u001"},
      {"rtsw001.u001.c081.lol1:eth1/1/1", "rtsw001.u001"},
      {"resw001.r001.c081.lol1:eth1/1/1", "resw001.r001"},
      {"et2-1-1.xsw001.x022.uco1:T=us:U=facebook", "xsw001.x022"},
      {"et5-20-1.bag351.nao3:T=us:U=facebook", "bag351.nao3"},
      {"et6-1-1.fa001-du001.ftw5:T=usIF:U=facebook", ""},
  };

  auto cmd = CmdShowLldp();
  std::map<std::string, std::string> actual;
  for (const auto& description : descriptions) {
    actual[description] = cmd.extractExpectedPort(description);
  }

  EXPECT_EQ(actual, expected);
}

TEST_F(CmdShowLldpTestFixture, extractExpectedPortWithTooFewFields) {
  const std::vector<std::string> descriptions{
      "ssw001",
      "ctsw001",
      "rsw001",
      "rusw001",
      "rtsw001",
      "resw001",
      "et2-1-1.xsw001"};

  auto cmd = CmdShowLldp();
  std::map<std::string, std::string> actual;
  for (const auto& description : descriptions) {
    actual[description] = cmd.extractExpectedPort(description);
  }

  const std::map<std::string, std::string> expected{
      {"ssw001", ""},
      {"ctsw001", ""},
      {"rsw001", ""},
      {"rusw001", ""},
      {"rtsw001", ""},
      {"resw001", ""},
      {"et2-1-1.xsw001", ""},
  };
  EXPECT_EQ(actual, expected);
}

TEST_F(CmdShowLldpTestFixture, printOutput) {
  auto cmd = CmdShowLldp();
  auto model = cmd.createModel(lldpEntries, portEntries, queriedIfs);

  std::stringstream ss;
  cmd.printOutput(model, ss);

  std::string output = ss.str();
  std::string expectOutput =
      " Local Int  Status  Expected-Peer  LLDP-Peer             Peer-Int       Platform  Peer Description                     \n"
      "-------------------------------------------------------------------------------------------------------------------------------\n"
      " eth1/1/1   up      fsw001.p001    fsw001.p001.f01.atn1  Ethernet3/2/1  FBOSS     u-001: fsw001.p001 (F=spine:L=d-051) \n"
      " eth2/1/1   up      fsw002.p001    fsw002.p001.f01.atn1  Ethernet3/2/1  FBOSS     u-001: fsw002.p001 (F=spine:L=d-051) \n"
      " eth3/1/1   up      fsw003.p001    fsw003.p001.f01.atn1  Ethernet3/2/1  FBOSS     u-001: fsw003.p001 (F=spine:L=d-051) \n"
      " eth3/2/1   up      fsw004.p001    fsw004.p001.f01.atn1  Ethernet3/2/1  FBOSS     u-001: fsw004.p001 (F=spine:L=d-051) \n"
      " eth3/10/1  up      fsw005.p001    fsw005.p001.f01.atn1  Ethernet3/2/1  FBOSS     u-001: fsw005.p001 (F=spine:L=d-051) \n\n";
  EXPECT_EQ(output, expectOutput);
}

TEST_F(CmdShowLldpTestFixture, queryClient) {
  setupMockedAgentServer();
  const std::map<int32_t, facebook::fboss::PortInfoThrift> ports{
      {10,
       makeLldpPort(
           10,
           "eth1/2/1",
           facebook::fboss::PortOperState::UP,
           "u-001: ssw001.s001 (F=spine:L=d-050)")},
      {11,
       [] {
         auto port = makeLldpPort(
             11,
             "eth1/10/1",
             facebook::fboss::PortOperState::DOWN,
             "u-002: ssw099.s001 (F=spine:L=d-050)");
         port.expectedLLDPeerName() = "ssw002.s001";
         return port;
       }()},
      {12,
       makeLldpPort(
           12,
           "eth1/3/1",
           facebook::fboss::PortOperState::UP,
           "fsw001.p062.f01.vll3:eth4/1/1")},
      {13,
       makeLldpPort(
           13,
           "eth1/4/1",
           facebook::fboss::PortOperState::UP,
           "u-004: ssw004.s001 (F=spine:L=d-050)")},
  };
  // A neighbor that sends no system name or description is shown by its
  // chassis ID with no platform.
  auto anonymousNeighbor = makeNeighbor(11, "eth1/10/1", "Ethernet1/1/1");
  anonymousNeighbor.printableChassisId() = "02:90:fb:00:00:01";
  auto spineNeighbor = makeNeighbor(10, "eth1/2/1", "eth3/1/1");
  spineNeighbor.systemName() = "ssw001.s001.f01.qzd1";
  spineNeighbor.systemDescription() = "FBOSS";
  auto fabricNeighbor = makeNeighbor(12, "eth1/3/1", "eth4/1/1");
  fabricNeighbor.systemName() = "fsw001.p062.f01.vll3";
  fabricNeighbor.systemDescription() = "FBOSS";
  auto unqueriedNeighbor = makeNeighbor(13, "eth1/4/1", "eth3/4/1");
  unqueriedNeighbor.systemName() = "ssw004.s001.f01.qzd1";
  const std::vector<facebook::fboss::LinkNeighborThrift> neighbors{
      anonymousNeighbor, spineNeighbor, fabricNeighbor, unqueriedNeighbor};
  EXPECT_CALL(getMockAgent(), getLldpNeighbors(_)).WillOnce([&](auto& entries) {
    entries = neighbors;
  });
  EXPECT_CALL(getMockAgent(), getAllPortInfo(_)).WillOnce([&](auto& entries) {
    entries = ports;
  });

  const std::vector<std::string> queried{"eth1/10/1", "eth1/2/1", "eth1/3/1"};
  auto model = CmdShowLldp().queryClient(localhost(), queried);

  // The configured expected peer wins over the one in the description.
  cli::ShowLldpModel expected;
  expected.lldpEntries() = {
      makeLldpEntry(
          "eth1/2/1",
          "up",
          "ssw001.s001",
          "ssw001.s001.f01.qzd1",
          "eth3/1/1",
          "FBOSS",
          "u-001: ssw001.s001 (F=spine:L=d-050)"),
      makeLldpEntry(
          "eth1/3/1",
          "up",
          "fsw001.p062.f01.vll3",
          "fsw001.p062.f01.vll3",
          "eth4/1/1",
          "FBOSS",
          "fsw001.p062.f01.vll3:eth4/1/1"),
      makeLldpEntry(
          "eth1/10/1",
          "down",
          "ssw002.s001",
          "02:90:fb:00:00:01",
          "Ethernet1/1/1",
          "",
          "u-002: ssw099.s001 (F=spine:L=d-050)"),
  };
  EXPECT_THRIFT_EQ(expected, model);
}

TEST_F(CmdShowLldpTestFixture, printOutputWithoutExpectedPeer) {
  cli::ShowLldpModel model;
  model.lldpEntries() = {
      makeLldpEntry(
          "eth1/5/1",
          "down",
          "",
          "rsw001.p001.f01.qzd1.tfbnw.net",
          "Ethernet1/1/1",
          "Arista",
          ""),
      makeLldpEntry(
          "eth1/6/1",
          "up",
          "ssw002.s001",
          "ssw003.s001.f01.qzd1",
          "eth3/2/1",
          "FBOSS",
          "u-002: ssw002.s001 (F=spine:L=d-050)"),
  };

  std::stringstream ss;
  CmdShowLldp().printOutput(model, ss);

  // A missing expected peer reads EMPTY and the peer's FB domain is dropped.
  std::string expectedOutput =
      " Local Int  Status  Expected-Peer  LLDP-Peer             Peer-Int       Platform  Peer Description                     \n"
      "-------------------------------------------------------------------------------------------------------------------------------\n"
      " eth1/5/1   down    EMPTY          rsw001.p001.f01.qzd1  Ethernet1/1/1  Arista                                         \n"
      " eth1/6/1   up      ssw002.s001    ssw003.s001.f01.qzd1  eth3/2/1       FBOSS     u-002: ssw002.s001 (F=spine:L=d-050) \n\n";
  EXPECT_EQ(ss.str(), expectedOutput);
}

// CLI reference wiki hooks: a human description and a non-empty sample model.
// Property checks only (no golden text).
TEST_F(CmdShowLldpTestFixture, wikiDocHooks) {
  EXPECT_FALSE(CmdShowLldpTraits::description().empty());
  EXPECT_FALSE(CmdShowLldp::sampleModel().lldpEntries()->empty());
}

TEST_F(CmdShowLldpTestFixture, createModelRejectsUnknownPort) {
  nameLocalPorts();
  EXPECT_THAT(
      [&] {
        CmdShowLldp().createModel(lldpEntries, portEntries, {"discards"});
      },
      ThrowsMessage<std::invalid_argument>(StrEq("Unknown port(s): discards")));
}

TEST_F(CmdShowLldpTestFixture, createModelFiltersKnownPorts) {
  nameLocalPorts();
  auto model =
      CmdShowLldp().createModel(lldpEntries, portEntries, {"eth2/1/1"});

  ASSERT_EQ(model.lldpEntries()->size(), 1);
  EXPECT_EQ(*model.lldpEntries()->front().localPort(), "eth2/1/1");
}

} // namespace facebook::fboss
