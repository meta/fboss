// (c) Meta Platforms, Inc. and its affiliates. Confidential and proprietary.

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <folly/IPAddressV4.h>
#include <thrift/lib/cpp2/reflection/testing.h>
#include <map>
#include <optional>
#include <string>
#include <utility>

#include "fboss/agent/AddressUtil.h"
#include "fboss/cli/fboss2/commands/show/interface/CmdShowInterface.h"
#include "fboss/cli/fboss2/commands/show/interface/gen-cpp2/model_types.h"
#include "fboss/cli/fboss2/test/CmdHandlerTestBase.h"

using namespace ::testing;

namespace facebook::fboss {

namespace {

cfg::SwitchInfo makeSwitchInfo(cfg::SwitchType switchType) {
  cfg::SwitchInfo switchInfo;
  switchInfo.switchType() = switchType;
  return switchInfo;
}

cfg::DsfNode makeDsfNode(
    const std::string& name,
    int32_t localSystemPortOffset,
    int32_t globalSystemPortOffset) {
  cfg::DsfNode node;
  node.name() = name;
  node.localSystemPortOffset() = localSystemPortOffset;
  node.globalSystemPortOffset() = globalSystemPortOffset;
  return node;
}

facebook::fboss::IpPrefix makeAgentPrefix(
    const std::string& ip,
    int16_t prefixLength) {
  facebook::fboss::IpPrefix prefix;
  prefix.ip() = facebook::network::toBinaryAddress(folly::IPAddress(ip));
  prefix.prefixLength() = prefixLength;
  return prefix;
}

cli::IpPrefix makeCliPrefix(const std::string& ip, int16_t prefixLength) {
  cli::IpPrefix prefix;
  prefix.ip() = ip;
  prefix.prefixLength() = prefixLength;
  return prefix;
}

facebook::fboss::PortInfoThrift makeVoqPort(
    int32_t portId,
    const std::string& name,
    cfg::PortType portType,
    cfg::Scope scope) {
  facebook::fboss::PortInfoThrift port;
  port.portId() = portId;
  port.name() = name;
  port.operState() = facebook::fboss::PortOperState::UP;
  port.speedMbps() = 400000;
  port.portType() = portType;
  port.scope() = scope;
  return port;
}

facebook::fboss::InterfaceDetail makeSystemPortRif(
    int32_t systemPortId,
    const std::vector<facebook::fboss::IpPrefix>& addresses) {
  facebook::fboss::InterfaceDetail intf;
  intf.interfaceId() = systemPortId;
  intf.mtu() = 9000;
  intf.address() = addresses;
  return intf;
}

cli::Interface makeCliInterface(
    const std::string& name,
    const std::string& description,
    const std::string& status,
    const std::string& speed,
    cfg::PortType portType) {
  cli::Interface intf;
  intf.name() = name;
  intf.description() = description;
  intf.status() = status;
  intf.speed() = speed;
  intf.portType() = portType;
  intf.scope() = cfg::Scope::GLOBAL;
  return intf;
}

} // namespace

class CmdShowInterfaceTestFixture : public CmdHandlerTestBase {
 public:
  HostInfo hostInfo{"hostName"};
  std::map<int32_t, facebook::fboss::PortInfoThrift> portEntries;
  std::map<int32_t, facebook::fboss::InterfaceDetail> intfDetails;
  std::map<int64_t, cfg::DsfNode> dsfNodes;
  std::vector<std::string> queriedEntries;
  void SetUp() override {
    CmdHandlerTestBase::SetUp();
    portEntries = createPortEntries();
    intfDetails = createInterfaceDetails();
    dsfNodes = {};
  }

  std::map<int32_t, facebook::fboss::PortInfoThrift> createPortEntries() {
    std::map<int32_t, facebook::fboss::PortInfoThrift> portMap;

    facebook::fboss::PortInfoThrift portEntry1;
    portEntry1.portId() = 1;
    portEntry1.name() = "eth1/1/1";
    portEntry1.description() = "d-021: twshared54324.lol2";
    portEntry1.operState() = facebook::fboss::PortOperState::UP;
    portEntry1.vlans() = {2001};
    portEntry1.speedMbps() = 100000;

    facebook::fboss::PortInfoThrift portEntry2;
    portEntry2.portId() = 2;
    portEntry2.name() = "eth2/1/1";
    portEntry2.description() = "d-022: gpuhost1234.lol2";
    portEntry2.operState() = facebook::fboss::PortOperState::UP;
    portEntry2.vlans() = {2002};
    portEntry2.speedMbps() = 200000;

    facebook::fboss::PortInfoThrift portEntry3;
    portEntry3.portId() = 3;
    portEntry3.name() = "eth3/1/1";
    portEntry3.description() = "ctsw001.c081.f00.lol1:Ethernet5/4/1";
    portEntry3.operState() = facebook::fboss::PortOperState::DOWN;
    portEntry3.vlans() = {4001};
    portEntry3.speedMbps() = 400000;

    portMap[*portEntry1.portId()] = portEntry1;
    portMap[*portEntry2.portId()] = portEntry2;
    portMap[*portEntry3.portId()] = portEntry3;

    return portMap;
  }

  std::map<int32_t, facebook::fboss::InterfaceDetail> createInterfaceDetails() {
    std::map<int32_t, facebook::fboss::InterfaceDetail> interfaceDetailsMap;

    facebook::fboss::InterfaceDetail intfDetail1;
    intfDetail1.interfaceName() = "downlink_1";
    intfDetail1.vlanId() = 2001;
    intfDetail1.mtu() = 1500;
    intfDetail1.address() = createIpPrefixesForIntf1();

    facebook::fboss::InterfaceDetail intfDetail2;
    intfDetail2.interfaceName() = "downlink_2";
    intfDetail2.vlanId() = 2002;
    intfDetail2.mtu() = 1500;
    intfDetail2.address() = createIpPrefixesForIntf2();

    facebook::fboss::InterfaceDetail intfDetail3;
    intfDetail3.interfaceName() = "uplink_1";
    intfDetail3.vlanId() = 4001;
    intfDetail3.mtu() = 9000;
    intfDetail3.address() = createIpPrefixesForIntf3();

    interfaceDetailsMap[*intfDetail1.vlanId()] = intfDetail1;
    interfaceDetailsMap[*intfDetail2.vlanId()] = intfDetail2;
    interfaceDetailsMap[*intfDetail3.vlanId()] = intfDetail3;

    return interfaceDetailsMap;
  }

  std::vector<facebook::fboss::IpPrefix> createIpPrefixesForIntf1() {
    facebook::fboss::IpPrefix prefix1;
    prefix1.ip() =
        facebook::network::toBinaryAddress(folly::IPAddressV4("10.1.1.1"));
    prefix1.prefixLength() = 31;

    facebook::fboss::IpPrefix prefix2;
    prefix2.ip() = facebook::network::toBinaryAddress(
        folly::IPAddressV6("2401:db00::0001:abcd"));
    prefix2.prefixLength() = 127;

    facebook::fboss::IpPrefix prefix3;
    prefix3.ip() = facebook::network::toBinaryAddress(
        folly::IPAddressV6("fe80::be:face:b00c"));
    prefix3.prefixLength() = 64;

    return {prefix1, prefix2, prefix3};
  }

  std::vector<facebook::fboss::IpPrefix> createIpPrefixesForIntf2() {
    facebook::fboss::IpPrefix prefix1;
    prefix1.ip() =
        facebook::network::toBinaryAddress(folly::IPAddressV4("10.1.2.1"));
    prefix1.prefixLength() = 31;

    facebook::fboss::IpPrefix prefix2;
    prefix2.ip() = facebook::network::toBinaryAddress(
        folly::IPAddressV6("2401:db00::0002:abcd"));
    prefix2.prefixLength() = 127;

    facebook::fboss::IpPrefix prefix3;
    prefix3.ip() = facebook::network::toBinaryAddress(
        folly::IPAddressV6("fe80::be:face:b00c"));
    prefix3.prefixLength() = 64;

    return {prefix1, prefix2, prefix3};
  }

  std::vector<facebook::fboss::IpPrefix> createIpPrefixesForIntf3() {
    facebook::fboss::IpPrefix prefix1;
    prefix1.ip() = facebook::network::toBinaryAddress(
        folly::IPAddressV6("2401:db00::0003:abcd"));
    prefix1.prefixLength() = 127;

    facebook::fboss::IpPrefix prefix2;
    prefix2.ip() = facebook::network::toBinaryAddress(
        folly::IPAddressV6("fe80::be:face:b00c"));
    prefix2.prefixLength() = 64;

    return {prefix1, prefix2};
  }

  void mockPortsAndInterfaces(
      const std::map<int32_t, facebook::fboss::PortInfoThrift>& ports,
      const std::map<int32_t, facebook::fboss::InterfaceDetail>& intfs) {
    EXPECT_CALL(getMockAgent(), getAllPortInfo(_)).WillOnce([ports](auto& out) {
      out = ports;
    });
    EXPECT_CALL(getMockAgent(), getAllInterfaces(_))
        .WillOnce([intfs](auto& out) { out = intfs; });
  }

  void mockSwitchType(cfg::SwitchType switchType) {
    EXPECT_CALL(getMockAgent(), getSwitchIdToSwitchInfo(_))
        .WillOnce([switchType](auto& out) {
          out = {{0, makeSwitchInfo(switchType)}};
        });
  }

  // VOQ ports have no VLANs; each one routes through the RIF of its system
  // port. Port IDs are chosen so that map order differs from name order.
  std::map<int32_t, facebook::fboss::PortInfoThrift> createVoqPortEntries() {
    return {
        {1,
         makeVoqPort(
             1,
             "eth1/10/1",
             cfg::PortType::INTERFACE_PORT,
             cfg::Scope::GLOBAL)},
        {5,
         makeVoqPort(
             5, "rcy1/1/5", cfg::PortType::RECYCLE_PORT, cfg::Scope::LOCAL)},
        {9,
         makeVoqPort(
             9, "eth1/2/1", cfg::PortType::INTERFACE_PORT, cfg::Scope::GLOBAL)},
    };
  }

  // System port RIFs, keyed by system port ID. 2001 belongs to the other DSF
  // node and is what eth1/10/1 would match if that node's offset were used.
  std::map<int32_t, facebook::fboss::InterfaceDetail>
  createVoqInterfaceDetails() {
    auto remoteRif =
        makeSystemPortRif(2001, {makeAgentPrefix("2401:db00:2::1", 64)});
    remoteRif.remoteIntfType() = RemoteInterfaceType::DYNAMIC_ENTRY;
    return {
        {1001,
         makeSystemPortRif(
             1001,
             {makeAgentPrefix("2401:db00::a", 127),
              makeAgentPrefix("10.0.0.0", 31)})},
        {105, makeSystemPortRif(105, {makeAgentPrefix("fd00::105", 128)})},
        {2001, remoteRif},
    };
  }

  // localhost() is "test.host"; its DSF node carries the FB domain suffix.
  std::map<int64_t, cfg::DsfNode> createVoqDsfNodes() {
    return {
        {0, makeDsfNode("rdsw002.n001.test.tfbnw.net", 200, 2000)},
        {4, makeDsfNode("test.host.facebook.com", 100, 1000)},
    };
  }
};

TEST_F(CmdShowInterfaceTestFixture, createModel) {
  auto cmd = CmdShowInterface();
  auto model = cmd.createModel(
      hostInfo, portEntries, intfDetails, dsfNodes, queriedEntries);
  auto intfAddressModel = *model.interfaces();

  EXPECT_EQ(intfAddressModel.size(), 3);

  EXPECT_EQ(*intfAddressModel[0].name(), "eth1/1/1");
  EXPECT_EQ(*intfAddressModel[0].speed(), "100G");
  ASSERT_TRUE(intfAddressModel[0].vlan());
  EXPECT_EQ(*intfAddressModel[0].vlan(), 2001);
  EXPECT_EQ(*intfAddressModel[0].mtu(), 1500);
  EXPECT_EQ(*intfAddressModel[0].prefixes()[0].ip(), "10.1.1.1");
  EXPECT_EQ(*intfAddressModel[0].prefixes()[0].prefixLength(), 31);
  EXPECT_EQ(*intfAddressModel[0].prefixes()[1].ip(), "2401:db00::1:abcd");
  EXPECT_EQ(*intfAddressModel[0].prefixes()[1].prefixLength(), 127);
  EXPECT_EQ(*intfAddressModel[0].prefixes()[2].ip(), "fe80::be:face:b00c");
  EXPECT_EQ(*intfAddressModel[0].prefixes()[2].prefixLength(), 64);

  EXPECT_EQ(*intfAddressModel[1].name(), "eth2/1/1");
  EXPECT_EQ(*intfAddressModel[1].speed(), "200G");
  ASSERT_TRUE(intfAddressModel[1].vlan());
  EXPECT_EQ(*intfAddressModel[1].vlan(), 2002);
  EXPECT_EQ(*intfAddressModel[1].mtu(), 1500);
  EXPECT_EQ(*intfAddressModel[1].prefixes()[0].ip(), "10.1.2.1");
  EXPECT_EQ(*intfAddressModel[1].prefixes()[0].prefixLength(), 31);
  EXPECT_EQ(*intfAddressModel[1].prefixes()[1].ip(), "2401:db00::2:abcd");
  EXPECT_EQ(*intfAddressModel[1].prefixes()[1].prefixLength(), 127);
  EXPECT_EQ(*intfAddressModel[1].prefixes()[2].ip(), "fe80::be:face:b00c");
  EXPECT_EQ(*intfAddressModel[1].prefixes()[2].prefixLength(), 64);

  EXPECT_EQ(*intfAddressModel[2].name(), "eth3/1/1");
  EXPECT_EQ(*intfAddressModel[2].speed(), "400G");
  ASSERT_TRUE(intfAddressModel[2].vlan());
  EXPECT_EQ(*intfAddressModel[2].vlan(), 4001);
  EXPECT_EQ(*intfAddressModel[2].mtu(), 9000);
  EXPECT_EQ(*intfAddressModel[2].prefixes()[0].ip(), "2401:db00::3:abcd");
  EXPECT_EQ(*intfAddressModel[2].prefixes()[0].prefixLength(), 127);
  EXPECT_EQ(*intfAddressModel[2].prefixes()[1].ip(), "fe80::be:face:b00c");
  EXPECT_EQ(*intfAddressModel[2].prefixes()[1].prefixLength(), 64);
}

TEST_F(CmdShowInterfaceTestFixture, printOutput) {
  auto cmd = CmdShowInterface();
  auto model = cmd.createModel(
      hostInfo, portEntries, intfDetails, dsfNodes, queriedEntries);

  std::stringstream ss;
  cmd.printOutput(model, ss);

  std::string output = ss.str();
  std::string expectedOutput =
      "+-----------+--------+-------+------+------+-----------------------+-------------------------------------+\n"
      "| Interface | Status | Speed | VLAN | MTU  | Addresses             | Description                         |\n"
      "----------------------------------------------------------------------------------------------------------\n"
      "| eth1/1/1  | up     | 100G  | 2001 | 1500 | 10.1.1.1/31           | d-021: twshared54324.lol2           |\n"
      "|           |        |       |      |      | 2401:db00::1:abcd/127 |                                     |\n"
      "|           |        |       |      |      | fe80::be:face:b00c/64 |                                     |\n"
      "+-----------+--------+-------+------+------+-----------------------+-------------------------------------+\n"
      "| eth2/1/1  | up     | 200G  | 2002 | 1500 | 10.1.2.1/31           | d-022: gpuhost1234.lol2             |\n"
      "|           |        |       |      |      | 2401:db00::2:abcd/127 |                                     |\n"
      "|           |        |       |      |      | fe80::be:face:b00c/64 |                                     |\n"
      "+-----------+--------+-------+------+------+-----------------------+-------------------------------------+\n"
      "| eth3/1/1  | down   | 400G  | 4001 | 9000 | 2401:db00::3:abcd/127 | ctsw001.c081.f00.lol1:Ethernet5/4/1 |\n"
      "|           |        |       |      |      | fe80::be:face:b00c/64 |                                     |\n"
      "+-----------+--------+-------+------+------+-----------------------+-------------------------------------+\n";

  EXPECT_EQ(output, expectedOutput);
}

TEST_F(CmdShowInterfaceTestFixture, queryClientOnNpuSwitch) {
  setupMockedAgentServer();
  mockPortsAndInterfaces(portEntries, intfDetails);
  mockSwitchType(cfg::SwitchType::NPU);
  EXPECT_CALL(getMockAgent(), getDsfNodes(_)).Times(0);

  const std::vector<std::string> queriedIfs{"eth2/1/1"};
  auto model = CmdShowInterface().queryClient(localhost(), queriedIfs);

  auto expectedIntf = makeCliInterface(
      "eth2/1/1",
      "d-022: gpuhost1234.lol2",
      "up",
      "200G",
      cfg::PortType::INTERFACE_PORT);
  expectedIntf.scope() = cfg::Scope::LOCAL;
  expectedIntf.vlan() = 2002;
  expectedIntf.mtu() = 1500;
  expectedIntf.prefixes() = {
      makeCliPrefix("10.1.2.1", 31),
      makeCliPrefix("2401:db00::2:abcd", 127),
      makeCliPrefix("fe80::be:face:b00c", 64)};
  cli::ShowInterfaceModel expected;
  expected.interfaces() = {expectedIntf};
  EXPECT_THRIFT_EQ(expected, model);
}

TEST_F(CmdShowInterfaceTestFixture, queryClientWithoutSwitchInfoApi) {
  setupMockedAgentServer();
  mockPortsAndInterfaces(portEntries, intfDetails);
  EXPECT_CALL(getMockAgent(), getSwitchIdToSwitchInfo(_))
      .WillOnce(Throw(std::runtime_error("not implemented")));
  EXPECT_CALL(getMockAgent(), getDsfNodes(_)).Times(0);

  auto model = CmdShowInterface().queryClient(localhost(), queriedEntries);

  std::vector<std::string> names;
  for (const auto& intf : *model.interfaces()) {
    names.push_back(*intf.name());
  }
  const std::vector<std::string> expectedNames{
      "eth1/1/1", "eth2/1/1", "eth3/1/1"};
  EXPECT_EQ(names, expectedNames);
}

TEST_F(CmdShowInterfaceTestFixture, queryClientOnVoqSwitchUsesSystemPortRifs) {
  setupMockedAgentServer();
  mockPortsAndInterfaces(createVoqPortEntries(), createVoqInterfaceDetails());
  mockSwitchType(cfg::SwitchType::VOQ);
  EXPECT_CALL(getMockAgent(), getDsfNodes(_)).WillOnce([this](auto& out) {
    out = createVoqDsfNodes();
  });

  auto model = CmdShowInterface().queryClient(localhost(), queriedEntries);

  std::vector<std::pair<std::string, int32_t>> systemPorts;
  std::map<std::string, std::vector<cli::IpPrefix>> addresses;
  for (const auto& intf : *model.interfaces()) {
    systemPorts.emplace_back(*intf.name(), *intf.systemPortId());
    addresses[*intf.name()] = *intf.prefixes();
  }
  // Global ports offset from 1000 and local ports from 100, sorted by
  // linecard/module/port.
  const std::vector<std::pair<std::string, int32_t>> expectedSystemPorts{
      {"eth1/2/1", 1009}, {"eth1/10/1", 1001}, {"rcy1/1/5", 105}};
  const std::map<std::string, std::vector<cli::IpPrefix>> expectedAddresses{
      {"eth1/2/1", {}},
      {"eth1/10/1",
       {makeCliPrefix("2401:db00::a", 127), makeCliPrefix("10.0.0.0", 31)}},
      {"rcy1/1/5", {makeCliPrefix("fd00::105", 128)}},
  };
  EXPECT_EQ(systemPorts, expectedSystemPorts);
  EXPECT_EQ(addresses, expectedAddresses);
}

TEST_F(CmdShowInterfaceTestFixture, queryClientOnVoqSwitchTakesMtuFromRif) {
  setupMockedAgentServer();
  auto rifs = createVoqInterfaceDetails();
  rifs.at(105).mtu() = 1500;
  mockPortsAndInterfaces(createVoqPortEntries(), rifs);
  mockSwitchType(cfg::SwitchType::VOQ);
  EXPECT_CALL(getMockAgent(), getDsfNodes(_)).WillOnce([this](auto& out) {
    out = createVoqDsfNodes();
  });

  auto model = CmdShowInterface().queryClient(localhost(), queriedEntries);

  using VlanAndMtu = std::pair<std::optional<int32_t>, std::optional<int32_t>>;
  std::map<std::string, VlanAndMtu> vlanAndMtu;
  for (const auto& intf : *model.interfaces()) {
    vlanAndMtu[*intf.name()] = {
        intf.vlan().to_optional(), intf.mtu().to_optional()};
  }
  // VOQ ports have no VLAN. eth1/2/1's system port (1009) has no RIF.
  const std::map<std::string, VlanAndMtu> expected{
      {"eth1/2/1", {std::nullopt, std::nullopt}},
      {"eth1/10/1", {std::nullopt, 9000}},
      {"rcy1/1/5", {std::nullopt, 1500}},
  };
  EXPECT_EQ(vlanAndMtu, expected);
}

TEST_F(CmdShowInterfaceTestFixture, printOutputOnVoqSwitch) {
  setupMockedAgentServer();
  mockPortsAndInterfaces({}, {});
  mockSwitchType(cfg::SwitchType::VOQ);
  EXPECT_CALL(getMockAgent(), getDsfNodes(_));
  auto cmd = CmdShowInterface();
  cmd.queryClient(localhost(), queriedEntries);

  auto nif = makeCliInterface(
      "eth1/1/1",
      "u-001: rdsw002",
      "up",
      "400G",
      cfg::PortType::INTERFACE_PORT);
  nif.vlan() = 1;
  nif.mtu() = 9000;
  nif.prefixes() = {makeCliPrefix("2401:db00::a", 127)};
  nif.systemPortId() = 1001;
  auto fabric = makeCliInterface(
      "fab1/1/1", "f-001: fdsw001", "down", "800G", cfg::PortType::FABRIC_PORT);
  fabric.prefixes() = {makeCliPrefix("10.9.9.9", 31)};
  auto inband = makeCliInterface(
      "rcy1/1/1", "", "up", "10G", cfg::PortType::RECYCLE_PORT);
  inband.systemPortId() = 1003;
  auto recycle = makeCliInterface(
      "rcy1/1/2", "", "up", "10G", cfg::PortType::RECYCLE_PORT);
  cli::ShowInterfaceModel model;
  model.interfaces() = {nif, fabric, inband, recycle};

  std::stringstream ss;
  cmd.printOutput(model, ss);

  // The RIF column names eth ports only, fabric ports hide their addresses,
  // and only the first global recycle port is tagged as the inband port.
  std::string expectedOutput =
      "+-----------+-----------+--------+-------+------+------+------------------+----------------+\n"
      "| Interface | RIF       | Status | Speed | VLAN | MTU  | Addresses        | Description    |\n"
      "--------------------------------------------------------------------------------------------\n"
      "| eth1/1/1  | fboss1001 | up     | 400G  | 1    | 9000 | 2401:db00::a/127 | u-001: rdsw002 |\n"
      "+-----------+-----------+--------+-------+------+------+------------------+----------------+\n"
      "| fab1/1/1  |           | down   | 800G  |      |      |                  | f-001: fdsw001 |\n"
      "+-----------+-----------+--------+-------+------+------+------------------+----------------+\n"
      "| rcy1/1/1  |           | up     | 10G   |      |      |                  | Inband port    |\n"
      "+-----------+-----------+--------+-------+------+------+------------------+----------------+\n"
      "| rcy1/1/2  |           | up     | 10G   |      |      |                  |                |\n"
      "+-----------+-----------+--------+-------+------+------+------------------+----------------+\n";

  EXPECT_EQ(ss.str(), expectedOutput);
}

// CLI reference wiki hooks: a human description and a non-empty sample model.
// Property checks only (no golden text).
TEST_F(CmdShowInterfaceTestFixture, wikiDocHooks) {
  EXPECT_FALSE(CmdShowInterfaceTraits::description().empty());
  EXPECT_FALSE(CmdShowInterface::sampleModel().interfaces()->empty());
}

TEST_F(CmdShowInterfaceTestFixture, createModelRejectsUnknownPort) {
  EXPECT_THAT(
      [&] {
        CmdShowInterface().createModel(
            hostInfo, portEntries, intfDetails, dsfNodes, {"discards"});
      },
      ThrowsMessage<std::invalid_argument>(StrEq("Unknown port(s): discards")));
}

TEST_F(CmdShowInterfaceTestFixture, createModelFiltersKnownPorts) {
  facebook::fboss::PortInfoThrift fabricPort;
  fabricPort.portId() = 4;
  fabricPort.name() = "fab1/1/1";
  fabricPort.operState() = facebook::fboss::PortOperState::UP;
  fabricPort.speedMbps() = 400000;
  fabricPort.portType() = cfg::PortType::FABRIC_PORT;
  portEntries[*fabricPort.portId()] = fabricPort;

  auto model = CmdShowInterface().createModel(
      hostInfo, portEntries, intfDetails, dsfNodes, {"eth2/1/1", "fab1/1/1"});

  std::vector<std::string> names;
  for (const auto& intf : *model.interfaces()) {
    names.push_back(*intf.name());
  }
  EXPECT_THAT(names, ElementsAre("eth2/1/1", "fab1/1/1"));
}

} // namespace facebook::fboss
