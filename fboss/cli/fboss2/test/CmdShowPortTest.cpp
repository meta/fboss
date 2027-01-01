// (c) Facebook, Inc. and its affiliates. Confidential and proprietary.

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <folly/IPAddressV4.h>
#include <folly/ScopeGuard.h>
#include <folly/synchronization/Baton.h>

#include <algorithm>
#include <iterator>
#include <sstream>
#include <thread>

#include <fmt/core.h>

#include "fboss/agent/AddressUtil.h"
#include "fboss/agent/if/gen-cpp2/ctrl_types.h"
#include "fboss/cli/fboss2/CmdGlobalOptions.h"
#include "fboss/cli/fboss2/utils/CmdClientUtils.h"

#include <thrift/lib/cpp2/reflection/testing.h>
#include "fboss/cli/fboss2/commands/show/port/CmdShowPort.h"
#include "fboss/cli/fboss2/commands/show/port/CmdShowPortQueue.h"
#include "fboss/cli/fboss2/commands/show/port/gen-cpp2/model_types.h"
#include "fboss/cli/fboss2/test/CmdHandlerTestBase.h"

#ifndef IS_OSS
#include "neteng/fboss/bgp/if/gen-cpp2/TBgpService.h"
using namespace facebook::neteng::fboss::bgp::thrift;
#endif

using namespace ::testing;

namespace facebook::fboss {

std::map<int64_t, cfg::SwitchInfo> createSwitchIdToSwitchInfo() {
  std::map<int64_t, cfg::SwitchInfo> switchIdToSwitchInfo;

  cfg::SwitchInfo switchInfo1;
  switchInfo1.switchType() = cfg::SwitchType::FABRIC;
  switchInfo1.asicType() = cfg::AsicType::ASIC_TYPE_TRIDENT2;
  switchInfo1.switchIndex() = 1;
  switchIdToSwitchInfo.insert({1, switchInfo1});

  return switchIdToSwitchInfo;
}

std::map<std::string, FabricEndpoint> createFabricConnectivity() {
  return {};
}

/*
 * Set up port test data
 */
std::map<int32_t, PortInfoThrift> createPortEntries() {
  std::map<int32_t, PortInfoThrift> portMap;

  PortInfoThrift portEntry1;
  portEntry1.portId() = 1;
  portEntry1.name() = "eth1/5/1";
  portEntry1.adminState() = PortAdminState::ENABLED;
  portEntry1.operState() = PortOperState::DOWN;
  portEntry1.speedMbps() = 100000;
  portEntry1.profileID() = "PROFILE_100G_4_NRZ_CL91_COPPER";
  portEntry1.hwLogicalPortId() = 1;
  TransceiverIdxThrift tcvr1;
  tcvr1.transceiverId() = 0;
  portEntry1.transceiverIdx() = tcvr1;
  PfcConfig pfcCfg;
  pfcCfg.tx() = true;
  pfcCfg.rx() = true;
  pfcCfg.watchdog() = true;
  portEntry1.pfc() = pfcCfg;
  portEntry1.isDrained() = false;
  portEntry1.userMetaData() = cfg::AclLookupClassPort::CLASS_PORT_RESTRICTED;
  portEntry1.ingressAclTableName() = "AccessPolicyBlockTable";
  portEntry1.coreId() = 1;
  portEntry1.virtualDeviceId() = 1;

  PortInfoThrift portEntry2;
  portEntry2.portId() = 2;
  portEntry2.name() = "eth1/5/2";
  portEntry2.adminState() = PortAdminState::DISABLED;
  portEntry2.operState() = PortOperState::DOWN;
  portEntry2.speedMbps() = 25000;
  portEntry2.profileID() = "PROFILE_25G_1_NRZ_CL74_COPPER";
  portEntry2.hwLogicalPortId() = 2;
  TransceiverIdxThrift tcvr2;
  tcvr2.transceiverId() = 1;
  portEntry2.transceiverIdx() = tcvr2;
  portEntry2.rxPause() = true;
  portEntry2.isDrained() = false;
  portEntry2.userMetaData() = cfg::AclLookupClassPort::CLASS_PORT_UNCONSTRAINED;
  portEntry2.coreId() = 2;
  portEntry2.virtualDeviceId() = 2;

  PortInfoThrift portEntry3;
  portEntry3.portId() = 3;
  portEntry3.name() = "eth1/5/3";
  portEntry3.adminState() = PortAdminState::ENABLED;
  portEntry3.operState() = PortOperState::UP;
  portEntry3.speedMbps() = 100000;
  portEntry3.profileID() = "PROFILE_100G_4_NRZ_CL91_COPPER";
  portEntry3.hwLogicalPortId() = 3;
  TransceiverIdxThrift tcvr3;
  tcvr3.transceiverId() = 2;
  portEntry3.transceiverIdx() = tcvr3;
  portEntry3.isDrained() = false;
  portEntry3.coreId() = 3;
  portEntry3.virtualDeviceId() = 3;

  PortInfoThrift portEntry4;
  portEntry4.portId() = 8;
  portEntry4.name() = "fab402/9/1";
  portEntry4.adminState() = PortAdminState::ENABLED;
  portEntry4.operState() = PortOperState::UP;
  portEntry4.speedMbps() = 100000;
  portEntry4.profileID() = "PROFILE_100G_4_NRZ_NOFEC_COPPER";
  portEntry4.hwLogicalPortId() = 8;
  TransceiverIdxThrift tcvr4;
  tcvr4.transceiverId() = 3;
  portEntry4.transceiverIdx() = tcvr4;
#ifdef IS_OSS
  portEntry4.isDrained() = false;
#else
  portEntry4.isDrained() = true;
#endif

  PortInfoThrift portEntry5;
  portEntry5.portId() = 7;
  portEntry5.name() = "eth1/10/2";
  portEntry5.adminState() = PortAdminState::ENABLED;
  portEntry5.operState() = PortOperState::UP;
  portEntry5.speedMbps() = 100000;
  portEntry5.profileID() = "PROFILE_100G_4_NRZ_CL91_OPTICAL";
  portEntry5.hwLogicalPortId() = 7;
  TransceiverIdxThrift tcvr5;
  tcvr5.transceiverId() = 4;
  portEntry5.transceiverIdx() = tcvr5;
  portEntry5.isDrained() = false;
  portEntry5.coreId() = 5;
  portEntry5.virtualDeviceId() = 5;

  PortInfoThrift portEntry6;
  portEntry6.portId() = 9;
  portEntry6.name() = "eth1/4/1";
  portEntry6.adminState() = PortAdminState::ENABLED;
  portEntry6.operState() = PortOperState::UP;
  portEntry6.speedMbps() = 100000;
  portEntry6.profileID() = "PROFILE_100G_4_NRZ_CL91_OPTICAL";
  portEntry6.hwLogicalPortId() = 9;
  TransceiverIdxThrift tcvr6;
  tcvr6.transceiverId() = 5;
  portEntry6.transceiverIdx() = tcvr6;
  portEntry6.isDrained() = false;
  portEntry6.coreId() = 6;
  portEntry6.virtualDeviceId() = 6;

  portMap[folly::copy(portEntry1.portId().value())] = portEntry1;
  portMap[folly::copy(portEntry2.portId().value())] = portEntry2;
  portMap[folly::copy(portEntry3.portId().value())] = portEntry3;
  portMap[folly::copy(portEntry4.portId().value())] = portEntry4;
  portMap[folly::copy(portEntry5.portId().value())] = portEntry5;
  portMap[folly::copy(portEntry6.portId().value())] = portEntry6;
  return portMap;
}

std::map<int32_t, PortInfoThrift> createInvalidPortEntries() {
  std::map<int32_t, PortInfoThrift> portMap;

  // port name format <module name><module number>/<port number>/<subport
  // number>
  // missing <module number>

  PortInfoThrift portEntry1, portEntry2;
  portEntry1.portId() = 1;
  portEntry1.name() = "eth/5/1";

  portEntry2.portId() = 2;
  portEntry2.name() = "eth/5/1";

  portMap[folly::copy(portEntry1.portId().value())] = portEntry1;
  portMap[folly::copy(portEntry2.portId().value())] = portEntry2;
  return portMap;
}

/*
 * Set up transceiver test data
 */
std::map<int, TransceiverInfo> createTransceiverEntries() {
  std::map<int, TransceiverInfo> transceiverMap;

  TransceiverInfo transceiverEntry1;
  transceiverEntry1.tcvrState()->present() = true;

  TransceiverInfo transceiverEntry2;
  transceiverEntry2.tcvrState()->present() = true;

  TransceiverInfo transceiverEntry3;
  transceiverEntry3.tcvrState()->present() = false;

  TransceiverInfo transceiverEntry4;
  transceiverEntry4.tcvrState()->present() = false;

  TransceiverInfo transceiverEntry5;
  transceiverEntry5.tcvrState()->present() = true;

  TransceiverInfo transceiverEntry6;
  transceiverEntry6.tcvrState()->present() = true;

  transceiverMap[0] = transceiverEntry1;
  transceiverMap[1] = transceiverEntry2;
  transceiverMap[2] = transceiverEntry3;
  transceiverMap[3] = transceiverEntry4;
  transceiverMap[4] = transceiverEntry5;
  transceiverMap[5] = transceiverEntry6;
  return transceiverMap;
}

cli::ShowPortModel createPortModel() {
  cli::ShowPortModel model;

  cli::PortEntry entry1, entry2, entry3, entry4, entry5, entry6;
  entry1.id() = 1;
  entry1.hwLogicalPortId() = 1;
  entry1.name() = "eth1/5/1";
  entry1.adminState() = "Enabled";
  entry1.linkState() = "Down";
  entry1.activeState() = "--";
  entry1.speed() = "100G";
  entry1.profileId() = "PROFILE_100G_4_NRZ_CL91_COPPER";
  entry1.tcvrID() = 0;
  entry1.tcvrPresent() = "Present";
  entry1.numUnicastQueues() = 0;
  // when pfc exists, pause shouldn't
  entry1.pfc() = "TX RX WD";
#ifdef IS_OSS
  entry1.isDrained() = "No";
#else
  entry1.isDrained() = "Yes";
#endif
  entry1.activeErrors() = "--";
  entry1.peerSwitchDrained() = "--";
  entry1.peerPortDrainedOrDown() = "--";
  entry1.coreId() = "1";
  entry1.virtualDeviceId() = "1";
  entry1.cableLengthMeters() = "--";
  entry1.userMetaData() = "Restricted";
  entry1.ingressAclTable() = "AccessPolicyBlockTable";

  entry2.id() = 2;
  entry2.hwLogicalPortId() = 2;
  entry2.name() = "eth1/5/2";
  entry2.adminState() = "Disabled";
  entry2.linkState() = "Down";
  entry2.activeState() = "--";
  entry2.speed() = "25G";
  entry2.profileId() = "PROFILE_25G_1_NRZ_CL74_COPPER";
  entry2.tcvrID() = 1;
  entry2.tcvrPresent() = "Present";
  entry2.numUnicastQueues() = 0;
  entry2.pause() = "RX";
  entry2.isDrained() = "No";
  entry2.activeErrors() = "--";
  entry2.peerSwitchDrained() = "--";
  entry2.peerPortDrainedOrDown() = "--";
  entry2.coreId() = "2";
  entry2.virtualDeviceId() = "2";
  entry2.cableLengthMeters() = "--";
  entry2.userMetaData() = "Unconstrained";
  entry2.ingressAclTable() = "--";

  entry3.id() = 3;
  entry3.hwLogicalPortId() = 3;
  entry3.name() = "eth1/5/3";
  entry3.adminState() = "Enabled";
  entry3.linkState() = "Up";
  entry3.activeState() = "--";
  entry3.speed() = "100G";
  entry3.profileId() = "PROFILE_100G_4_NRZ_CL91_COPPER";
  entry3.tcvrID() = 2;
  entry3.tcvrPresent() = "Absent";
  entry3.numUnicastQueues() = 0;
  entry3.pause() = "";
  entry3.isDrained() = "No";
  entry3.activeErrors() = "--";
  entry3.peerSwitchDrained() = "--";
  entry3.peerPortDrainedOrDown() = "--";
  entry3.coreId() = "3";
  entry3.virtualDeviceId() = "3";
  entry3.cableLengthMeters() = "--";
  entry3.userMetaData() = "--";
  entry3.ingressAclTable() = "--";

  entry4.id() = 8;
  entry4.hwLogicalPortId() = 8;
  entry4.name() = "fab402/9/1";
  entry4.adminState() = "Enabled";
  entry4.linkState() = "Up";
  entry4.activeState() = "--";
  entry4.speed() = "100G";
  entry4.profileId() = "PROFILE_100G_4_NRZ_NOFEC_COPPER";
  entry4.tcvrID() = 3;
  entry4.tcvrPresent() = "Absent";
  entry4.numUnicastQueues() = 0;
  entry4.pause() = "";
#ifdef IS_OSS
  entry4.isDrained() = "No";
#else
  entry4.isDrained() = "Yes";
#endif
  entry4.activeErrors() = "--";
  entry4.peerSwitchDrained() = "--";
  entry4.peerPortDrainedOrDown() = "--";
  entry4.coreId() = "--";
  entry4.virtualDeviceId() = "--";
  entry4.cableLengthMeters() = "--";
  entry4.userMetaData() = "--";
  entry4.ingressAclTable() = "--";

  entry5.id() = 7;
  entry5.hwLogicalPortId() = 7;
  entry5.name() = "eth1/10/2";
  entry5.adminState() = "Enabled";
  entry5.linkState() = "Up";
  entry5.activeState() = "--";
  entry5.speed() = "100G";
  entry5.profileId() = "PROFILE_100G_4_NRZ_CL91_OPTICAL";
  entry5.tcvrID() = 4;
  entry5.tcvrPresent() = "Present";
  entry5.numUnicastQueues() = 0;
  entry5.pause() = "";
  entry5.isDrained() = "No";
  entry5.activeErrors() = "--";
  entry5.peerSwitchDrained() = "--";
  entry5.peerPortDrainedOrDown() = "--";
  entry5.coreId() = "5";
  entry5.virtualDeviceId() = "5";
  entry5.cableLengthMeters() = "--";
  entry5.userMetaData() = "--";
  entry5.ingressAclTable() = "--";

  entry6.id() = 9;
  entry6.hwLogicalPortId() = 9;
  entry6.name() = "eth1/4/1";
  entry6.adminState() = "Enabled";
  entry6.linkState() = "Up";
  entry6.activeState() = "--";
  entry6.speed() = "100G";
  entry6.profileId() = "PROFILE_100G_4_NRZ_CL91_OPTICAL";
  entry6.tcvrID() = 5;
  entry6.tcvrPresent() = "Present";
  entry6.numUnicastQueues() = 0;
  entry6.pause() = "";
#ifdef IS_OSS
  entry6.isDrained() = "No";
#else
  entry6.isDrained() = "Yes";
#endif
  entry6.activeErrors() = "--";
  entry6.peerSwitchDrained() = "--";
  entry6.peerPortDrainedOrDown() = "--";
  entry6.coreId() = "6";
  entry6.virtualDeviceId() = "6";
  entry6.cableLengthMeters() = "--";
  entry6.userMetaData() = "--";
  entry6.ingressAclTable() = "--";

  // sorted by name
  model.portEntries() = {entry6, entry1, entry2, entry3, entry5, entry4};
  return model;
}

std::unordered_map<std::string, PeerPortInfo> createPeerPortInfo() {
  return {};
}

std::unordered_map<std::string, cfg::SwitchDrainState> createPeerDrainStates() {
  return {};
}
std::unordered_map<std::string, bool> createPeerPortStates() {
  return {};
}

std::vector<std::string> createDrainedInterfaces() {
#ifdef IS_OSS
  return {};
#else
  return {"eth1/4/1", "eth1/5/1"};
#endif
}

std::string createMockedBgpConfig() {
#ifdef IS_OSS
  return "";
#else
  std::string bgpConfigStr;
  bgp::thrift::BgpConfig bgpConfig;
  std::vector<std::string> drainedInterfaces = createDrainedInterfaces();
  bgpConfig.drained_interfaces() = std::move(drainedInterfaces);
  apache::thrift::SimpleJSONSerializer::serialize(bgpConfig, &bgpConfigStr);
  return bgpConfigStr;
#endif
}

class CmdShowPortTestFixture : public CmdHandlerTestBase {
 public:
  CmdShowPortTraits::ObjectArgType queriedEntries;
  std::map<int64_t, cfg::SwitchInfo> mockSwitchIdToSwitchInfo;
  std::map<int32_t, facebook::fboss::PortInfoThrift> mockPortEntries;
  std::map<std::string, FabricEndpoint> mockFabricConnectivity;
  std::map<int32_t, facebook::fboss::TransceiverInfo> mockTransceiverEntries;
  std::unordered_map<std::string, Endpoint> mockPortToPeer;
  std::map<std::string, facebook::fboss::HwPortStats> mockPortStats;
  std::unordered_map<std::string, cfg::SwitchDrainState> mockPeerDrainStates;
  std::unordered_map<std::string, PeerPortInfo> mockPeerPortInfo;
  std::unordered_map<std::string, bool> mockPeerPortStates;
  cli::ShowPortModel normalizedModel;
  std::vector<std::string> mockDrainedInterfaces;
  std::string mockBgpRunningConfig;
  MultiSwitchRunState mockMultiSwitchRunState;

  void SetUp() override {
    CmdHandlerTestBase::SetUp();
    mockSwitchIdToSwitchInfo = createSwitchIdToSwitchInfo();
    mockPortEntries = createPortEntries();
    mockFabricConnectivity = createFabricConnectivity();
    mockTransceiverEntries = createTransceiverEntries();
    normalizedModel = createPortModel();
    mockPeerDrainStates = createPeerDrainStates();
    mockPeerPortInfo = createPeerPortInfo();
    mockPeerPortStates = createPeerPortStates();
    mockDrainedInterfaces = createDrainedInterfaces();
    mockBgpRunningConfig = createMockedBgpConfig();
    mockMultiSwitchRunState.hwIndexToRunState()->insert(
        {100, SwitchRunState::CONFIGURED});
  }
};

TEST(
    CmdShowPortEventBaseTest,
    PlaintextClients_ConcurrentSyncCallsFromDifferentThreads_Succeed) {
  auto firstMockAgent = std::make_shared<MockFbossCtrlAgent>();
  auto secondMockAgent = std::make_shared<MockFbossCtrlAgent>();
  folly::Baton<> firstRequestStarted;
  folly::Baton<> unblockFirstRequest;
  EXPECT_CALL(*firstMockAgent, getAllPortInfo(_))
      .WillOnce(Invoke([&](auto& /* entries */) {
        firstRequestStarted.post();
        unblockFirstRequest.wait();
      }));
  EXPECT_CALL(*secondMockAgent, getAllPortInfo(_)).Times(1);

  apache::thrift::ScopedServerInterfaceThread firstServer(
      firstMockAgent,
      "::1",
      0,
      CmdHandlerTestBase::createFastMockServerConfig());
  apache::thrift::ScopedServerInterfaceThread secondServer(
      secondMockAgent,
      "::1",
      0,
      CmdHandlerTestBase::createFastMockServerConfig());
  const HostInfo hostInfo(
      "test.host", "test-oob.host", folly::IPAddressV6("::1"));

  auto firstClient =
      utils::createPlaintextClient<apache::thrift::Client<FbossCtrl>>(
          hostInfo, firstServer.getAddress().getPort());
  auto secondClient =
      utils::createPlaintextClient<apache::thrift::Client<FbossCtrl>>(
          hostInfo, secondServer.getAddress().getPort());

  std::thread firstWorker([&] {
    std::map<int32_t, PortInfoThrift> entries;
    firstClient->sync_getAllPortInfo(entries);
  });
  firstRequestStarted.wait();

  std::thread secondWorker([&] {
    std::map<int32_t, PortInfoThrift> entries;
    secondClient->sync_getAllPortInfo(entries);
  });
  secondWorker.join();

  unblockFirstRequest.post();
  firstWorker.join();
}

TEST(CmdShowPortEventBaseTest, PlaintextClient_FutureRpc_ReturnsResponse) {
  auto mockAgent = std::make_shared<MockFbossCtrlAgent>();
  const std::map<int32_t, PortInfoThrift> expectedEntries{
      {1, PortInfoThrift{}}};
  EXPECT_CALL(*mockAgent, getAllPortInfo(_))
      .WillOnce(Invoke([&](auto& entries) { entries = expectedEntries; }));

  apache::thrift::ScopedServerInterfaceThread server(
      mockAgent, "::1", 0, CmdHandlerTestBase::createFastMockServerConfig());
  const HostInfo hostInfo(
      "test.host", "test-oob.host", folly::IPAddressV6("::1"));
  auto client = utils::createPlaintextClient<apache::thrift::Client<FbossCtrl>>(
      hostInfo, server.getAddress().getPort());

  EXPECT_EQ(client->future_getAllPortInfo().get(), expectedEntries);
}

TEST_F(CmdShowPortTestFixture, sortByName) {
  auto model = CmdShowPort().createModel(
      mockPortEntries,
      mockTransceiverEntries,
      queriedEntries,
      mockPortStats,
      mockPortToPeer,
      mockPeerDrainStates,
      mockPeerPortInfo,
      mockDrainedInterfaces);

  EXPECT_THRIFT_EQ(normalizedModel, model);
}

TEST_F(CmdShowPortTestFixture, cbfc) {
  auto portEntries = mockPortEntries;
  CbfcInfo cbfc;
  cbfc.configName() = "cbfc";
  cbfc.virtualChannels() = {2, 6};
  cbfc.senderCreditSize() = 56;
  cbfc.senderPacketOverhead() = 16;
  cbfc.senderCreditLimit() = 8192;
  cbfc.receiverCreditLimit() = 4096;
  portEntries[3].cbfc() = cbfc;

  HwPortStats stats;
  stats.cbfcCfUpdateTx_() = 10;
  stats.cbfcCfUpdateRx_() = 20;
  stats.cbfcCcUpdateTx_() = 30;
  std::map<std::string, HwPortStats> portStats{{"eth1/5/3", stats}};

  auto model = CmdShowPort().createModel(
      portEntries,
      mockTransceiverEntries,
      queriedEntries,
      portStats,
      mockPortToPeer,
      mockPeerDrainStates,
      mockPeerPortInfo,
      mockDrainedInterfaces);

  for (const auto& entry : *model.portEntries()) {
    if (*entry.name() != "eth1/5/3") {
      EXPECT_FALSE(entry.cbfc().has_value());
      continue;
    }
    EXPECT_EQ(
        entry.cbfc(),
        "cbfc, VC 2 6, sender 56 B / 16 B, sender limit 8192, "
        "receiver limit 4096");
    EXPECT_EQ(entry.hwPortStats()->cbfcCfUpdateTx(), 10);
    EXPECT_EQ(entry.hwPortStats()->cbfcCfUpdateRx(), 20);
    EXPECT_EQ(entry.hwPortStats()->cbfcCcUpdateTx(), 30);
  }
}

TEST_F(CmdShowPortTestFixture, cbfcWithoutReceiverLimit) {
  auto portEntries = mockPortEntries;
  CbfcInfo cbfc;
  cbfc.configName() = "cbfc";
  cbfc.virtualChannels() = {2};
  cbfc.senderCreditSize() = 56;
  cbfc.senderPacketOverhead() = 16;
  cbfc.senderCreditLimit() = 8192;
  portEntries[3].cbfc() = cbfc;

  auto model = CmdShowPort().createModel(
      portEntries,
      mockTransceiverEntries,
      queriedEntries,
      mockPortStats,
      mockPortToPeer,
      mockPeerDrainStates,
      mockPeerPortInfo,
      mockDrainedInterfaces);

  auto entry = std::find_if(
      model.portEntries()->begin(),
      model.portEntries()->end(),
      [](const auto& portEntry) { return *portEntry.name() == "eth1/5/3"; });
  ASSERT_NE(entry, model.portEntries()->end());
  EXPECT_EQ(entry->cbfc(), "cbfc, VC 2, sender 56 B / 16 B, sender limit 8192");
}

TEST_F(CmdShowPortTestFixture, cumulativeAndWindowedStats) {
  PortQueueThrift namedQueue;
  namedQueue.id() = 2;
  namedQueue.name() = "silver";
  PortQueueThrift unnamedQueue;
  unnamedQueue.id() = 4;
  mockPortEntries.at(1).portQueues() = {namedQueue, unnamedQueue};

  HwPortStats hwPortStats;
  hwPortStats.inUnicastPkts_() = 10001;
  hwPortStats.inMulticastPkts_() = 10002;
  hwPortStats.inBroadcastPkts_() = 10003;
  hwPortStats.outUnicastPkts_() = 20001;
  hwPortStats.outMulticastPkts_() = 20002;
  hwPortStats.outBroadcastPkts_() = 20003;
  hwPortStats.outErrors_() = 42;
  hwPortStats.inIpv4HdrErrors_() = 43;
  hwPortStats.inIpv6HdrErrors_() = 44;
  hwPortStats.queueOutBytes_() = {{2, 1234}, {4, 0}};
  hwPortStats.queueOutDiscardBytes_() = {{2, 0}, {4, 0}};
  hwPortStats.queueOutDiscardPackets_() = {{2, 55}, {4, 0}};
  mockPortStats["eth1/5/1"] = hwPortStats;
  const std::map<std::string, int64_t> counters = {
      {"eth1/5/1.in_bytes.sum.60", 15000},
      {"eth1/5/1.in_bytes.sum.600", 150000},
      {"eth1/5/1.in_bytes.sum.3600", 900000},
      {"eth1/5/1.out_bytes.sum.60", 7500},
      {"eth1/5/1.out_bytes.sum.600", 75000},
      {"eth1/5/1.out_bytes.sum.3600", 450000},
      {"eth1/5/1.in_unicast_pkts.sum.60", 109},
      {"eth1/5/1.in_unicast_pkts.sum.600", 1100},
      {"eth1/5/1.in_unicast_pkts.sum.3600", 6647},
      {"eth1/5/1.in_errors.sum.60", 1},
      {"eth1/5/1.in_errors.sum.600", 2},
      {"eth1/5/1.in_errors.sum.3600", 3},
      {"eth1/5/1.queue2.silver.out_bytes.sum.60", 7500},
      {"eth1/5/1.queue2.silver.out_bytes.sum.600", 75000},
      {"eth1/5/1.queue2.silver.out_bytes.sum.3600", 450000},
      {"eth1/5/1.queue2.silver.out_congestion_discards.sum.60", 120},
      {"eth1/5/1.queue2.silver.out_congestion_discards.sum.600", 600},
      {"eth1/5/1.queue2.silver.out_congestion_discards.sum.3600", 3600},
      {"eth1/5/1.queue4.queue4.out_bytes.sum.60", 1000},
      {"eth1/5/1.queue4.queue4.out_congestion_discards.sum.60", 10},
      {"eth1/5/2.in_bytes.sum.60", 9999},
  };

  CmdShowPortTraits::ObjectArgType queriedPorts(
      std::vector<std::string>{"eth1/5/1"});
  auto model = CmdShowPort().createModel(
      mockPortEntries,
      mockTransceiverEntries,
      queriedPorts,
      mockPortStats,
      mockPortToPeer,
      mockPeerDrainStates,
      mockPeerPortInfo,
      mockDrainedInterfaces,
      counters);

  ASSERT_EQ(model.portEntries()->size(), 1);
  const auto& stats = model.portEntries()->front().hwPortStats().value();
  EXPECT_EQ(stats.inMulticastPkts(), 10002);
  EXPECT_EQ(stats.inBroadcastPkts(), 10003);
  EXPECT_EQ(stats.outUnicastPkts(), 20001);
  EXPECT_EQ(stats.outMulticastPkts(), 20002);
  EXPECT_EQ(stats.outBroadcastPkts(), 20003);
  EXPECT_EQ(stats.outErrorPkts(), 42);
  EXPECT_EQ(stats.inIpv4HeaderErrorPkts(), 43);
  EXPECT_EQ(stats.inIpv6HeaderErrorPkts(), 44);
  EXPECT_EQ(stats.queueOutDiscardPackets()->at(2), 55);

  const auto& windowed = stats.windowedStats().value();
  EXPECT_EQ(windowed.ingressBitsPerSecond()->oneMinute(), 2000);
  EXPECT_EQ(windowed.ingressBitsPerSecond()->tenMinutes(), 2000);
  EXPECT_EQ(windowed.ingressBitsPerSecond()->oneHour(), 2000);
  EXPECT_EQ(windowed.egressBitsPerSecond()->oneMinute(), 1000);
  EXPECT_EQ(windowed.inUnicastPkts()->oneMinute(), 109);
  EXPECT_EQ(windowed.inUnicastPkts()->tenMinutes(), 1100);
  EXPECT_EQ(windowed.inUnicastPkts()->oneHour(), 6647);
  EXPECT_EQ(windowed.inErrorPkts()->oneMinute(), 1);
  EXPECT_EQ(windowed.inErrorPkts()->tenMinutes(), 2);
  EXPECT_EQ(windowed.inErrorPkts()->oneHour(), 3);

  const auto& namedRates = stats.queueOutBitsPerSecond()->at(2);
  EXPECT_EQ(namedRates.oneMinute(), 1000);
  EXPECT_EQ(namedRates.tenMinutes(), 1000);
  EXPECT_EQ(namedRates.oneHour(), 1000);
  const auto& discardRates =
      stats.queueOutCongestionDiscardPacketsPerSecond()->at(2);
  EXPECT_EQ(discardRates.oneMinute(), 2);
  EXPECT_EQ(discardRates.tenMinutes(), 1);
  EXPECT_EQ(discardRates.oneHour(), 1);

  EXPECT_FALSE(stats.queueOutBitsPerSecond()->contains(4));
  EXPECT_FALSE(stats.queueOutCongestionDiscardPacketsPerSecond()->contains(4));
}

TEST_F(CmdShowPortTestFixture, invalidPortName) {
  auto invalidPortEntries = createInvalidPortEntries();

  try {
    CmdShowPort().createModel(
        invalidPortEntries,
        mockTransceiverEntries,
        queriedEntries,
        mockPortStats,
        mockPortToPeer,
        mockPeerDrainStates,
        mockPeerPortInfo,
        mockDrainedInterfaces);
    FAIL();
  } catch (const std::invalid_argument& expected) {
    ASSERT_STREQ(
        "Invalid port name: eth/5/1\n"
        "Port name must match 'moduleNum/port/subport' pattern",
        expected.what());
  }
}

TEST_F(CmdShowPortTestFixture, queryClient) {
  setupMockedAgentServer();
  setupMockedBgpServer();
  EXPECT_CALL(getMockAgent(), getAllPortInfo(_))
      .WillOnce(Invoke([&](auto& entries) { entries = mockPortEntries; }));
  EXPECT_CALL(getMockAgent(), getSwitchIdToSwitchInfo(_))
      .WillOnce(
          Invoke([&](auto& entries) { entries = mockSwitchIdToSwitchInfo; }));
  EXPECT_CALL(getQsfpService(), getTransceiverInfo(_, _))
      .WillOnce(Invoke(
          [&](auto& entries, auto) { entries = mockTransceiverEntries; }));

#ifndef IS_OSS
  EXPECT_CALL(getBgpService(), getRunningConfig(_))
      .WillOnce(Invoke(
          [&](auto& bgpConfigStr) { bgpConfigStr = mockBgpRunningConfig; }));
#endif
  EXPECT_CALL(getMockAgent(), getMultiSwitchRunState(_))
      .WillOnce(
          Invoke([&](auto& entries) { entries = mockMultiSwitchRunState; }));

  auto cmd = CmdShowPort();
  CmdShowPortTraits::ObjectArgType queriedEntries;
  auto model = cmd.queryClient(localhost(), queriedEntries);

  EXPECT_THRIFT_EQ(normalizedModel, model);
}

// CLI reference wiki hooks: a human description and a non-empty sample model.
// Property checks only (no golden text).
TEST_F(CmdShowPortTestFixture, wikiDocHooks) {
  EXPECT_FALSE(CmdShowPortTraits::description().empty());
  EXPECT_FALSE(CmdShowPort::sampleModel().portEntries()->empty());
}

TEST_F(CmdShowPortTestFixture, wikiDocHooksQueue) {
  EXPECT_FALSE(CmdShowPortQueueTraits::description().empty());
  EXPECT_FALSE(CmdShowPortQueue::sampleModel().empty());
}

namespace {
// Sets the global --detail option by parsing it through CLI11, the same path
// the fboss2 binary uses.
void setDetailFlag(bool detail) {
  CLI::App app;
  CmdGlobalOptions::getInstance()->init(app);
  app.parse(std::vector<std::string>{detail ? "--detail" : "--detail=false"});
}

ActiveQueueManagement makeLinearAqm(
    QueueCongestionBehavior behavior,
    int32_t minLength,
    int32_t maxLength,
    int32_t probability) {
  ActiveQueueManagement aqm;
  aqm.behavior() = behavior;
  LinearQueueCongestionDetection linear;
  linear.minimumLength() = minLength;
  linear.maximumLength() = maxLength;
  linear.probability() = probability;
  aqm.detection()->linear() = linear;
  return aqm;
}

PortQueueThrift makeWrrQueue(int32_t id, int32_t weight) {
  PortQueueThrift queue;
  queue.id() = id;
  queue.name() = fmt::format("q{}", id);
  queue.mode() = "WEIGHTED_ROUND_ROBIN";
  queue.weight() = weight;
  queue.reservedBytes() = 0;
  queue.scalingFactor() = "TWO";
  return queue;
}

// Two ports sharing a queue profile where only q3 carries AQM, and one
// port with a queue that has both ECN and WRED entries.
std::map<int32_t, PortInfoThrift> createPortQueueEntries() {
  std::vector<PortQueueThrift> queues = {
      makeWrrQueue(0, 1),
      makeWrrQueue(1, 2),
      makeWrrQueue(2, 4),
      makeWrrQueue(3, 8),
  };
  queues[3].aqms() = {
      makeLinearAqm(QueueCongestionBehavior::ECN, 1000000, 5000000, 100)};

  std::map<int32_t, PortInfoThrift> entries;
  for (const auto& [portId, name] :
       std::vector<std::pair<int32_t, std::string>>{
           {1, "eth1/1/1"}, {5, "eth1/2/1"}}) {
    PortInfoThrift port;
    port.portId() = portId;
    port.name() = name;
    port.portQueues() = queues;
    entries[portId] = port;
  }

  PortInfoThrift mixed;
  mixed.portId() = 9;
  mixed.name() = "eth1/3/1";
  auto both = makeWrrQueue(0, 1);
  both.aqms() = {
      makeLinearAqm(QueueCongestionBehavior::ECN, 100000, 200000, 100),
      makeLinearAqm(QueueCongestionBehavior::EARLY_DROP, 300000, 400000, 50)};
  mixed.portQueues() = {both};
  entries[9] = mixed;
  return entries;
}
} // namespace

TEST_F(CmdShowPortTestFixture, detailedCountersShowBytesAndPackets) {
  HwPortStats hwStats;
  hwStats.inBytes_() = 3900;
  hwStats.inUnicastPkts_() = 7;
  hwStats.inMulticastPkts_() = 2;
  hwStats.inBroadcastPkts_() = 1;
  hwStats.outBytes_() = 1170;
  hwStats.outUnicastPkts_() = 3;
  // Not reported by the hardware: must not be subtracted from the total.
  hwStats.outMulticastPkts_() = -1;
  hwStats.outBroadcastPkts_() = 0;
  hwStats.queueOutBytes_() = {{0, 780}, {1, 390}};
  hwStats.queueOutPackets_() = {{0, 2}, {1, 1}};
  hwStats.outCongestionDiscardPkts_() = 3;
  hwStats.queueOutDiscardBytes_() = {{0, 1170}, {1, 0}};
  hwStats.queueOutDiscardPackets_() = {{0, 3}, {1, 0}};
  mockPortStats["eth1/5/1"] = hwStats;

  CmdShowPortTraits::ObjectArgType portQuery(
      std::vector<std::string>{"eth1/5/1"});
  auto model = CmdShowPort().createModel(
      mockPortEntries,
      mockTransceiverEntries,
      portQuery,
      mockPortStats,
      mockPortToPeer,
      mockPeerDrainStates,
      mockPeerPortInfo,
      mockDrainedInterfaces);
  ASSERT_EQ(model.portEntries()->size(), 1);
  model.portEntries()->front().queueIdToName() = {{0, "q0"}, {1, "q1"}};

  setDetailFlag(true);
  std::stringstream ss;
  CmdShowPort().printOutput(model, ss);
  setDetailFlag(false);

  std::string output = ss.str();
  EXPECT_THAT(
      output,
      HasSubstr(
          "    Ingress (bytes)               \t\t 3900\n"
          "    Egress (bytes)                \t\t 1170\n"
          "\tQueue 0 (q0)            \t\t 780\n"
          "\tQueue 1 (q1)            \t\t 390\n"
          "    Ingress (pkts)                \t\t 10\n"
          "    Egress (pkts)                 \t\t 3\n"
          "\tQueue 0 (q0)            \t\t 2\n"
          "\tQueue 1 (q1)            \t\t 1\n"));
  EXPECT_THAT(
      output,
      HasSubstr(
          "    Out Congestion Discards (pkts)\t\t 3\n"
          "\tQueue 0 (q0)            \t\t 3\n"
          "\tQueue 1 (q1)            \t\t 0\n"
          "    Out Congestion Discards (bytes)\t\t 1170\n"
          "\tQueue 0 (q0)            \t\t 1170\n"
          "\tQueue 1 (q1)            \t\t 0\n"
          "    In Congestion Discards (pkts)"));
}

TEST_F(CmdShowPortTestFixture, detailedCongestionDiscardsSumToTotal) {
  // 4 DWRR queues on an oversubscribed port, 390-byte frames.
  HwPortStats hwStats;
  hwStats.inBytes_() = 150397;
  hwStats.inUnicastPkts_() = 0;
  hwStats.inMulticastPkts_() = 290;
  hwStats.inBroadcastPkts_() = 3;
  hwStats.outBytes_() = 4412101148860;
  hwStats.outUnicastPkts_() = 11313079866;
  hwStats.outMulticastPkts_() = 16;
  hwStats.outBroadcastPkts_() = 0;
  hwStats.outDiscards_() = 8483602354;
  hwStats.outCongestionDiscardPkts_() = 8483602354;
  hwStats.queueOutBytes_() = {
      {0, 354641518530},
      {1, 709141499040},
      {2, 1418141615280},
      {3, 1930176514890},
      {7, 1120}};
  hwStats.queueOutPackets_() = {
      {0, 909337227},
      {1, 1818311536},
      {2, 3636260552},
      {3, 4949170551},
      {7, 16}};
  hwStats.queueOutDiscardBytes_() = {
      {0, 1575534998310}, {1, 1221034982700}, {2, 512034937050}, {3, 0}};
  hwStats.queueOutDiscardPackets_() = {
      {0, 4039833329}, {1, 3130858930}, {2, 1312910095}, {3, 0}};
  mockPortStats["eth1/5/1"] = hwStats;

  CmdShowPortTraits::ObjectArgType portQuery(
      std::vector<std::string>{"eth1/5/1"});
  auto model = CmdShowPort().createModel(
      mockPortEntries,
      mockTransceiverEntries,
      portQuery,
      mockPortStats,
      mockPortToPeer,
      mockPeerDrainStates,
      mockPeerPortInfo,
      mockDrainedInterfaces);
  ASSERT_EQ(model.portEntries()->size(), 1);
  model.portEntries()->front().queueIdToName() = {
      {0, "q0"}, {1, "q1"}, {2, "q2"}, {3, "q3"}};

  int64_t discardSum = 0;
  for (const auto& [queueId, pkts] :
       *model.portEntries()->front().hwPortStats()->queueOutDiscardPackets()) {
    discardSum += pkts;
  }
  EXPECT_EQ(discardSum, 8483602354);

  setDetailFlag(true);
  std::stringstream ss;
  CmdShowPort().printOutput(model, ss);
  setDetailFlag(false);

  EXPECT_THAT(
      ss.str(),
      HasSubstr(
          "    Ingress (bytes)               \t\t 150397\n"
          "    Egress (bytes)                \t\t 4412101148860\n"
          "\tQueue 0 (q0)            \t\t 354641518530\n"
          "\tQueue 1 (q1)            \t\t 709141499040\n"
          "\tQueue 2 (q2)            \t\t 1418141615280\n"
          "\tQueue 3 (q3)            \t\t 1930176514890\n"
          "\tQueue 7                 \t\t 1120\n"
          "    Ingress (pkts)                \t\t 293\n"
          "    Egress (pkts)                 \t\t 11313079882\n"
          "\tQueue 0 (q0)            \t\t 909337227\n"
          "\tQueue 1 (q1)            \t\t 1818311536\n"
          "\tQueue 2 (q2)            \t\t 3636260552\n"
          "\tQueue 3 (q3)            \t\t 4949170551\n"
          "\tQueue 7                 \t\t 16\n"));
  EXPECT_THAT(
      ss.str(),
      HasSubstr(
          "    Out Congestion Discards (pkts)\t\t 8483602354\n"
          "\tQueue 0 (q0)            \t\t 4039833329\n"
          "\tQueue 1 (q1)            \t\t 3130858930\n"
          "\tQueue 2 (q2)            \t\t 1312910095\n"
          "\tQueue 3 (q3)            \t\t 0\n"
          "    Out Congestion Discards (bytes)\t\t 3308604918060\n"
          "\tQueue 0 (q0)            \t\t 1575534998310\n"
          "\tQueue 1 (q1)            \t\t 1221034982700\n"
          "\tQueue 2 (q2)            \t\t 512034937050\n"
          "\tQueue 3 (q3)            \t\t 0\n"
          "    In Congestion Discards (pkts)"));
}

TEST_F(CmdShowPortTestFixture, detailedCountersUnreportedAndUnnamedQueues) {
  // The byte totals are left at STAT_UNINITIALIZED, as when the hardware
  // doesn't report them.
  HwPortStats hwStats;
  hwStats.queueOutBytes_() = {{0, 0}, {4, 0}, {5, 70}};
  hwStats.queueOutPackets_() = {{0, 0}, {4, 0}, {5, 1}};
  mockPortStats["eth1/5/1"] = hwStats;

  CmdShowPortTraits::ObjectArgType portQuery(
      std::vector<std::string>{"eth1/5/1"});
  auto model = CmdShowPort().createModel(
      mockPortEntries,
      mockTransceiverEntries,
      portQuery,
      mockPortStats,
      mockPortToPeer,
      mockPeerDrainStates,
      mockPeerPortInfo,
      mockDrainedInterfaces);
  ASSERT_EQ(model.portEntries()->size(), 1);
  model.portEntries()->front().queueIdToName() = {{0, "q0"}};

  setDetailFlag(true);
  std::stringstream ss;
  CmdShowPort().printOutput(model, ss);
  setDetailFlag(false);

  // A named queue is listed even when idle. An unnamed queue is listed only
  // once it has counted something, so queue 4 is absent.
  EXPECT_THAT(
      ss.str(),
      HasSubstr(
          "    Ingress (bytes)               \t\t n/a\n"
          "    Egress (bytes)                \t\t n/a\n"
          "\tQueue 0 (q0)            \t\t 0\n"
          "\tQueue 5                 \t\t 70\n"
          "    Ingress (pkts)                \t\t 0\n"
          "    Egress (pkts)                 \t\t 0\n"
          "\tQueue 0 (q0)            \t\t 0\n"
          "\tQueue 5                 \t\t 1\n"));
  EXPECT_THAT(ss.str(), Not(HasSubstr("Queue 4")));
  // No queue reports discard bytes: the total is n/a, not 0.
  EXPECT_THAT(
      ss.str(),
      HasSubstr(
          "    Out Congestion Discards (pkts)\t\t n/a\n"
          "    Out Congestion Discards (bytes)\t\t n/a\n"));
}

TEST_F(CmdShowPortTestFixture, queueQueryClientFiltersPorts) {
  setupMockedAgentServer();
  auto entries = createPortQueueEntries();
  EXPECT_CALL(getMockAgent(), getAllPortInfo(_))
      .WillOnce(Invoke([&](auto& out) { out = entries; }));

  utils::PortList queried(std::vector<std::string>{"eth1/2/1"});
  auto result = CmdShowPortQueue().queryClient(localhost(), queried);

  ASSERT_EQ(result.size(), 1);
  ASSERT_EQ(result.count(5), 1);
  const auto& queues = *result.at(5).portQueues();
  ASSERT_EQ(queues.size(), 4);
  EXPECT_FALSE(queues[0].aqms().has_value());
  ASSERT_TRUE(queues[3].aqms().has_value());
  EXPECT_EQ(*queues[3].aqms(), *entries.at(5).portQueues()[3].aqms());
}

TEST_F(CmdShowPortTestFixture, queueQueryClientReturnsAllPortsWhenUnfiltered) {
  setupMockedAgentServer();
  auto entries = createPortQueueEntries();
  EXPECT_CALL(getMockAgent(), getAllPortInfo(_))
      .WillOnce(Invoke([&](auto& out) { out = entries; }));

  utils::PortList queried(std::vector<std::string>{});
  auto result = CmdShowPortQueue().queryClient(localhost(), queried);

  EXPECT_EQ(result, entries);
}

namespace {
std::vector<std::string> splitLines(const std::string& output) {
  std::vector<std::string> lines;
  std::istringstream stream(output);
  for (std::string line; std::getline(stream, line);) {
    lines.push_back(line);
  }
  return lines;
}

// Cells of one table row, so tests do not depend on column widths.
std::vector<std::string> cells(const std::string& line) {
  std::istringstream stream(line);
  return {
      std::istream_iterator<std::string>(stream),
      std::istream_iterator<std::string>()};
}

std::vector<std::vector<std::string>> rows(const std::string& output) {
  std::vector<std::vector<std::string>> result;
  for (const auto& line : splitLines(output)) {
    result.push_back(cells(line));
  }
  return result;
}
} // namespace

namespace {
PortInfoThrift makeFabricPort(
    int32_t portId,
    const std::string& name,
    PortOperState operState,
    PortActiveState activeState) {
  PortInfoThrift port;
  port.portId() = portId;
  port.name() = name;
  port.adminState() = PortAdminState::ENABLED;
  port.operState() = operState;
  port.activeState() = activeState;
  port.speedMbps() = 800000;
  return port;
}

FabricEndpoint makeAttachedEndpoint(const std::string& peerPort) {
  FabricEndpoint endpoint;
  endpoint.isAttached() = true;
  endpoint.switchName() = "::1";
  endpoint.portName() = peerPort;
  return endpoint;
}

cli::PortEntry makeFabricPortEntry(
    int32_t id,
    const std::string& name,
    const std::string& linkState,
    const std::string& activeState) {
  cli::PortEntry entry;
  entry.id() = id;
  entry.name() = name;
  entry.adminState() = "Enabled";
  entry.linkState() = linkState;
  entry.activeState() = activeState;
  entry.speed() = "800G";
  entry.pause() = "";
  entry.isDrained() = "No";
  entry.activeErrors() = "--";
  entry.coreId() = "--";
  entry.virtualDeviceId() = "--";
  entry.userMetaData() = "--";
  entry.ingressAclTable() = "--";
  return entry;
}

// The peer at ::1 is served by the same mock agent, so fab1/1/1 and fab1/1/2
// are cabled to each other. fab1/1/2 is drained; fab1/1/3 is not attached.
std::map<int32_t, PortInfoThrift> createVoqFabricPorts() {
  auto port1 =
      makeFabricPort(1, "fab1/1/1", PortOperState::UP, PortActiveState::ACTIVE);
  auto port2 = makeFabricPort(
      2, "fab1/1/2", PortOperState::UP, PortActiveState::INACTIVE);
  port2.isDrained() = true;
  port2.cableLengthMeters() = 3;
  auto port3 = makeFabricPort(
      3, "fab1/1/3", PortOperState::DOWN, PortActiveState::INACTIVE);
  return {{1, port1}, {2, port2}, {3, port3}};
}

std::map<std::string, FabricEndpoint> createVoqFabricEndpoints() {
  FabricEndpoint detached;
  detached.expectedSwitchName() = "fdsw002";
  return {
      {"fab1/1/1", makeAttachedEndpoint("fab1/1/2")},
      {"fab1/1/2", makeAttachedEndpoint("fab1/1/1")},
      {"fab1/1/3", detached},
  };
}

// fab1/1/1 is active while its peer port is drained, so it is flagged, and it
// shows its peer port's cable length because it has none of its own.
cli::ShowPortModel createVoqFabricPortModel() {
  auto entry1 = makeFabricPortEntry(1, "fab1/1/1", "Up", "Active");
  entry1.activeStateMismatch() = true;
  entry1.peerSwitchDrained() = "No";
  entry1.peerPortDrainedOrDown() = "Yes";
  entry1.cableLengthMeters() = "3";
  auto entry2 = makeFabricPortEntry(2, "fab1/1/2", "Up", "Inactive");
  entry2.isDrained() = "Yes";
  entry2.peerSwitchDrained() = "No";
  entry2.peerPortDrainedOrDown() = "No";
  entry2.cableLengthMeters() = "3";
  auto entry3 = makeFabricPortEntry(3, "fab1/1/3", "Down", "Inactive");
  entry3.peerSwitchDrained() = "--";
  entry3.peerPortDrainedOrDown() = "--";
  entry3.cableLengthMeters() = "--";
  cli::ShowPortModel model;
  model.portEntries() = {entry1, entry2, entry3};
  return model;
}
} // namespace

TEST_F(CmdShowPortTestFixture, queryClientOnVoqSwitchReportsPeerState) {
  setupMockedAgentServer();
  setupMockedHwAgentServer();
  setupMockedBgpServer();
  const auto ports = createVoqFabricPorts();
  // Once for this switch and once for the peer.
  EXPECT_CALL(getMockAgent(), getAllPortInfo(_))
      .Times(2)
      .WillRepeatedly([&](auto& entries) { entries = ports; });
  EXPECT_CALL(getMockAgent(), getSwitchIdToSwitchInfo(_))
      .WillOnce([](auto& entries) {
        cfg::SwitchInfo switchInfo;
        switchInfo.switchType() = cfg::SwitchType::VOQ;
        entries = {{0, switchInfo}};
      });
  EXPECT_CALL(getMockAgent(), getMultiSwitchRunState(_))
      .WillOnce([&](auto& runState) { runState = mockMultiSwitchRunState; });
  EXPECT_CALL(getMockHwAgent(), getHwFabricConnectivity(_))
      .WillOnce([](auto& entries) { entries = createVoqFabricEndpoints(); });
  EXPECT_CALL(getMockAgent(), getActualSwitchDrainState(_))
      .WillOnce([](auto& entries) {
        entries = {{0, cfg::SwitchDrainState::UNDRAINED}};
      });
  EXPECT_CALL(getQsfpService(), getTransceiverInfo(_, _));
#ifndef IS_OSS
  EXPECT_CALL(getBgpService(), getRunningConfig(_));
#endif

  auto model = CmdShowPort().queryClient(localhost(), queriedEntries);

  EXPECT_THRIFT_EQ(createVoqFabricPortModel(), model);
}

TEST_F(CmdShowPortTestFixture, printOutputFlagsActiveStateMismatch) {
  setDetailFlag(false);
  std::stringstream ss;
  CmdShowPort().printOutput(createVoqFabricPortModel(), ss);

  // Empty cells (transceiver, profile, logical port) drop out of the rows.
  auto table = rows(ss.str());
  EXPECT_THAT(
      table,
      Contains(
          std::vector<std::string>{
              "1",
              "fab1/1/1",
              "Enabled",
              "Up",
              "Active",
              "(Mismatch)",
              "0",
              "800G",
              "No",
              "No",
              "Yes",
              "--",
              "--",
              "--",
              "3",
              "--",
              "--"}));
  EXPECT_THAT(
      table,
      Contains(
          std::vector<std::string>{
              "2",
              "fab1/1/2",
              "Enabled",
              "Up",
              "Inactive",
              "0",
              "800G",
              "Yes",
              "No",
              "No",
              "--",
              "--",
              "--",
              "3",
              "--",
              "--"}));
  EXPECT_THAT(
      table,
      Contains(
          std::vector<std::string>{
              "3",
              "fab1/1/3",
              "Enabled",
              "Down",
              "Inactive",
              "0",
              "800G",
              "No",
              "--",
              "--",
              "--",
              "--",
              "--",
              "--",
              "--",
              "--"}));
}

TEST_F(CmdShowPortTestFixture, queueOutputOmitsAqmWithoutDetail) {
  setDetailFlag(false);
  std::stringstream ss;
  CmdShowPortQueue().printOutput(createPortQueueEntries(), ss);

  std::string output = ss.str();
  auto table = rows(output);
  EXPECT_THAT(table, Contains(ElementsAre("eth1/1/1")));
  EXPECT_THAT(
      table,
      Contains(ElementsAre(
          "ID", "Name", "Mode", "Weight", "ReservedBytes", "ScalingFactor")));
  EXPECT_THAT(
      table,
      Contains(
          ElementsAre("3", "q3", "WEIGHTED_ROUND_ROBIN", "8", "0", "TWO")));
  EXPECT_THAT(output, Not(HasSubstr("AQM")));
  EXPECT_THAT(output, Not(HasSubstr("ECN")));
}

TEST_F(CmdShowPortTestFixture, queueDetailShowsAqmColumns) {
  setDetailFlag(true);
  std::stringstream ss;
  CmdShowPortQueue().printOutput(createPortQueueEntries(), ss);
  setDetailFlag(false);

  std::string output = ss.str();
  auto lines = splitLines(output);
  auto table = rows(output);
  EXPECT_THAT(
      table,
      Contains(ElementsAre(
          "ID",
          "Name",
          "Mode",
          "Weight",
          "ReservedBytes",
          "ScalingFactor",
          "AQM",
          "MinLength",
          "MaxLength",
          "Probability")));
  // Queues without AQM say so explicitly, so an operator can tell a
  // missing ECN config apart from one that applied.
  for (const auto& [id, weight] :
       std::vector<std::pair<std::string, std::string>>{
           {"0", "1"}, {"1", "2"}, {"2", "4"}}) {
    EXPECT_THAT(
        table,
        Contains(ElementsAre(
            id,
            "q" + id,
            "WEIGHTED_ROUND_ROBIN",
            weight,
            "0",
            "TWO",
            "none",
            "-",
            "-",
            "-")));
  }
  EXPECT_THAT(
      table,
      Contains(ElementsAre(
          "3",
          "q3",
          "WEIGHTED_ROUND_ROBIN",
          "8",
          "0",
          "TWO",
          "ECN",
          "1000000",
          "5000000",
          "100%")));

  // A queue carrying both ECN and WRED puts the second entry on a
  // continuation row with the queue columns left blank.
  auto earlyDrop = std::find_if(lines.begin(), lines.end(), [](auto& line) {
    return line.find("EARLY_DROP") != std::string::npos;
  });
  ASSERT_NE(earlyDrop, lines.end());
  ASSERT_NE(earlyDrop, lines.begin());
  const auto& ecnLine = *(earlyDrop - 1);
  const auto& earlyDropLine = *earlyDrop;
  EXPECT_THAT(
      cells(ecnLine),
      ElementsAre(
          "0",
          "q0",
          "WEIGHTED_ROUND_ROBIN",
          "1",
          "0",
          "TWO",
          "ECN",
          "100000",
          "200000",
          "100%"));
  EXPECT_THAT(
      cells(earlyDropLine),
      ElementsAre("EARLY_DROP", "300000", "400000", "50%"));
  EXPECT_EQ(earlyDropLine.find("EARLY_DROP"), ecnLine.find("ECN"));
  // The same profile is printed under both ports that use it.
  EXPECT_EQ(
      std::count(output.begin(), output.end(), '%'),
      4 /* 2 ports x q3 ECN + eth1/3/1 ECN + EARLY_DROP */);
}

TEST_F(CmdShowPortTestFixture, queueDetailHandlesUnknownDetection) {
  auto entries = createPortQueueEntries();
  ActiveQueueManagement noDetection;
  noDetection.behavior() = QueueCongestionBehavior::EARLY_DROP;
  entries.at(9).portQueues()[0].aqms() = {noDetection};

  setDetailFlag(true);
  std::stringstream ss;
  CmdShowPortQueue().printOutput(entries, ss);
  setDetailFlag(false);

  EXPECT_THAT(
      rows(ss.str()),
      Contains(ElementsAre(
          "0",
          "q0",
          "WEIGHTED_ROUND_ROBIN",
          "1",
          "0",
          "TWO",
          "EARLY_DROP",
          "unknown",
          "unknown",
          "unknown")));
}

TEST_F(CmdShowPortTestFixture, queueSampleModelCarriesAqm) {
  auto model = CmdShowPortQueue::sampleModel();
  bool sawAqm = false;
  for (const auto& [portId, port] : model) {
    for (const auto& queue : *port.portQueues()) {
      sawAqm |= queue.aqms().has_value() && !queue.aqms()->empty();
    }
  }
  EXPECT_TRUE(sawAqm);
}

namespace {
// eth1/1/1 runs PFC, LLR and CBFC with one named and one unnamed queue;
// eth1/2/1 runs pause and has no transceiver.
std::map<int32_t, PortInfoThrift> createDetailPorts() {
  PortInfoThrift pfcPort;
  pfcPort.portId() = 1;
  pfcPort.name() = "eth1/1/1";
  pfcPort.adminState() = PortAdminState::ENABLED;
  pfcPort.operState() = PortOperState::UP;
  pfcPort.speedMbps() = 400000;
  pfcPort.profileID() = "PROFILE_400G_4_PAM4_RS544X2N_OPTICAL";
  pfcPort.hwLogicalPortId() = 28;
  TransceiverIdxThrift tcvr;
  tcvr.transceiverId() = 0;
  pfcPort.transceiverIdx() = tcvr;
  PfcConfig pfc;
  pfc.tx() = true;
  pfc.rx() = true;
  pfcPort.pfc() = pfc;
  pfcPort.llrTxStatus() = LlrTxStatus::ADVANCE;
  pfcPort.llrRxStatus() = LlrRxStatus::SEND_ACKS;
  CbfcInfo cbfc;
  cbfc.configName() = "cbfc";
  cbfc.virtualChannels() = {2};
  pfcPort.cbfc() = cbfc;
  PortQueueThrift silver;
  silver.id() = 2;
  silver.name() = "silver";
  PortQueueThrift unnamed;
  unnamed.id() = 4;
  pfcPort.portQueues() = {silver, unnamed};

  PortInfoThrift pausePort;
  pausePort.portId() = 2;
  pausePort.name() = "eth1/2/1";
  pausePort.adminState() = PortAdminState::ENABLED;
  pausePort.operState() = PortOperState::DOWN;
  pausePort.speedMbps() = 100000;
  pausePort.txPause() = true;
  pausePort.rxPause() = true;
  return {{1, pfcPort}, {2, pausePort}};
}

// eth1/2/1 leaves every counter but pause uninitialized.
std::map<std::string, HwPortStats> createDetailPortStats() {
  HwPortStats pfcStats;
  pfcStats.inBytes_() = 1000;
  pfcStats.outBytes_() = 2000;
  pfcStats.inUnicastPkts_() = 10;
  pfcStats.inMulticastPkts_() = 11;
  pfcStats.inBroadcastPkts_() = 12;
  pfcStats.outUnicastPkts_() = 20;
  pfcStats.outMulticastPkts_() = 21;
  pfcStats.outBroadcastPkts_() = 22;
  pfcStats.inErrors_() = 1;
  pfcStats.inIpv4HdrErrors_() = 2;
  pfcStats.inIpv6HdrErrors_() = 3;
  pfcStats.inDiscards_() = 4;
  pfcStats.outErrors_() = 5;
  pfcStats.outDiscards_() = 6;
  pfcStats.outCongestionDiscardPkts_() = 7;
  pfcStats.queueOutBytes_() = {{2, 1500}, {4, 0}};
  pfcStats.queueOutDiscardPackets_() = {{2, 8}, {4, 0}};
  pfcStats.outPfcCtrl_() = 31;
  pfcStats.inPfcCtrl_() = 30;
  pfcStats.outPfc_() = {{3, 31}};
  pfcStats.inPfc_() = {{3, 30}};
  pfcStats.cbfcCfUpdateTx_() = 40;
  pfcStats.cbfcCfUpdateRx_() = 41;
  pfcStats.cbfcCcUpdateTx_() = 42;

  HwPortStats pauseStats;
  pauseStats.outPause_() = 51;
  pauseStats.inPause_() = 50;
  return {{"eth1/1/1", pfcStats}, {"eth1/2/1", pauseStats}};
}

// Window sums; byte counters are shown as bits per second.
std::map<std::string, int64_t> createDetailCounters() {
  return {
      {"eth1/1/1.in_bytes.sum.60", 15000},
      {"eth1/1/1.in_bytes.sum.600", 150000},
      {"eth1/1/1.in_bytes.sum.3600", 900000},
      {"eth1/1/1.out_bytes.sum.60", 750000000000},
      {"eth1/1/1.out_bytes.sum.3600", 450000000},
      {"eth1/1/1.queue2.silver.out_bytes.sum.60", 7500},
      {"eth1/1/1.in_unicast_pkts.sum.60", 109},
      {"eth1/1/1.in_unicast_pkts.sum.600", 1100},
      {"eth1/1/1.queue2.silver.out_congestion_discards.sum.60", 120},
      {"eth1/1/1.queue2.silver.out_congestion_discards.sum.600", 600},
      {"eth1/2/1.in_pause_frames.sum.60", 5},
  };
}

std::vector<std::string> printDetail(const cli::PortEntry& entry) {
  cli::ShowPortModel model;
  model.portEntries() = {entry};
  std::stringstream ss;
  CmdShowPort().printOutput(model, ss);
  return splitLines(ss.str());
}
} // namespace

TEST_F(CmdShowPortTestFixture, queryClientWithDetail) {
  // Set directly: parsing CLI options would also switch the SSL policy to
  // encrypted, which the plaintext mock servers reject.
  CmdGlobalOptions::getInstance()->setDetailed(true);
  SCOPE_EXIT {
    CmdGlobalOptions::getInstance()->setDetailed(false);
  };
  setupMockedAgentServer();
  setupMockedBgpServer();
  EXPECT_CALL(getMockAgent(), getAllPortInfo(_)).WillOnce([](auto& entries) {
    entries = createDetailPorts();
  });
  EXPECT_CALL(getMockAgent(), getHwPortStats(_)).WillOnce([](auto& entries) {
    entries = createDetailPortStats();
  });
  EXPECT_CALL(getMockAgent(), getMultiSwitchRunState(_))
      .WillOnce([&](auto& runState) { runState = mockMultiSwitchRunState; });
  EXPECT_CALL(getMockAgent(), async_eb_getRegexCounters(_, _))
      .WillOnce([](auto callback, Unused) {
        callback->result(createDetailCounters());
      });
  EXPECT_CALL(getMockAgent(), getSwitchIdToSwitchInfo(_))
      .WillOnce([](auto& entries) {
        cfg::SwitchInfo switchInfo;
        switchInfo.switchType() = cfg::SwitchType::NPU;
        entries = {{0, switchInfo}};
      });
  EXPECT_CALL(getQsfpService(), getTransceiverInfo(_, _))
      .WillOnce([&](auto& entries, auto) { entries = mockTransceiverEntries; });
#ifndef IS_OSS
  EXPECT_CALL(getBgpService(), getRunningConfig(_));
#endif

  auto model = CmdShowPort().queryClient(localhost(), queriedEntries);

  ASSERT_EQ(model.portEntries()->size(), 2);
  const std::vector<std::string> expectedPfcPort{
      "",
      "Name:           \t\t eth1/1/1",
      "ID:             \t\t 1",
      "Admin State:    \t\t Enabled",
      "Active Errors:  \t\t --",
      "Speed:          \t\t 400G",
      "LinkState:      \t\t Up",
      "TcvrID:         \t\t 0",
      "Transceiver:    \t\t Present",
      "ProfileID:      \t\t PROFILE_400G_4_PAM4_RS544X2N_OPTICAL",
      "HwLogicalPortId:\t\t 28",
      "Core ID:             \t\t --",
      "Virtual device ID:    \t\t --",
      "PFC:            \t\t TX RX ",
      "LLR TX status:  \t\t ADVANCE",
      "LLR RX status:  \t\t SEND_ACKS",
      "CBFC:           \t\t cbfc, VC 2",
      "User metadata:  \t\t --",
      "Ingress ACL table:\t\t --",
      "Unicast queues: \t\t 2",
      "    Cumulative hardware counters",
      "    Ingress (bytes)               \t\t 1000",
      "    Egress (bytes)                \t\t 2000",
      "\tQueue 2 (silver)        \t\t 1500",
      "    Received Unicast (pkts)       \t\t 10",
      "    Received Multicast (pkts)     \t\t 11",
      "    Received Broadcast (pkts)     \t\t 12",
      "    Sent Unicast (pkts)           \t\t 20",
      "    Sent Multicast (pkts)         \t\t 21",
      "    Sent Broadcast (pkts)         \t\t 22",
      "    In Errors (pkts)              \t\t 1",
      "    In IPv4 Header Errors (pkts)  \t\t 2",
      "    In IPv6 Header Errors (pkts)  \t\t 3",
      "    In Discards (pkts)            \t\t 4",
      "    Out Errors (pkts)             \t\t 5",
      "    Out Discards (pkts)           \t\t 6",
      "    Out Congestion Discards (pkts)\t\t 7",
      "\tQueue 2 (silver)        \t\t 8",
      "    In Congestion Discards (pkts)\t\t n/a",
      "    PFC Output (pkts)             \t\t 31",
      "\tPriority 3                 \t\t 31",
      "    PFC Input (pkts)              \t\t 30",
      "\tPriority 3                 \t\t 30",
      "    CBFC CF Update Output         \t\t 40",
      "    CBFC CF Update Input          \t\t 41",
      "    CBFC CC Update Output         \t\t 42",
      "    Windowed FB303 counters",
      "\tTime interval                               1 minute      10 minutes          1 hour",
      "\tIngress                                    2.00 Kbps       2.00 Kbps       2.00 Kbps",
      "\tEgress                                   100.00 Gbps              --       1.00 Mbps",
      "\t    Queue 2 (silver)                       1.00 Kbps              --              --",
      "\tReceived Unicast (pkts)                          109            1100              --",
      "\t    Queue 2 (silver)                        2.00 pps        1.00 pps              --",
  };
  EXPECT_THAT(
      printDetail(model.portEntries()->at(0)),
      ElementsAreArray(expectedPfcPort));
  EXPECT_THAT(
      printDetail(model.portEntries()->at(1)),
      IsSupersetOf(
          {"Name:           \t\t eth1/2/1",
           "LinkState:      \t\t Down",
           "Transceiver:    \t\t ",
           "Pause:          \t\t TX RX",
           "    Ingress (bytes)               \t\t n/a",
           "    In Congestion Discards (pkts)\t\t n/a",
           "    Pause Output (pkts)           \t\t 51",
           "    Pause Input (pkts)            \t\t 50",
           "\tPause Input (pkts)                                 5              --              --"}));
}

TEST_F(CmdShowPortTestFixture, createModelRejectsUnknownPort) {
  EXPECT_THAT(
      [&] {
        CmdShowPort().createModel(
            mockPortEntries,
            mockTransceiverEntries,
            utils::PortList({"eth1/5/1", "discards"}),
            mockPortStats,
            mockPortToPeer,
            mockPeerDrainStates,
            mockPeerPortInfo,
            mockDrainedInterfaces);
      },
      ThrowsMessage<std::invalid_argument>(StrEq("Unknown port(s): discards")));
}

TEST_F(CmdShowPortTestFixture, createModelFiltersKnownPorts) {
  auto model = CmdShowPort().createModel(
      mockPortEntries,
      mockTransceiverEntries,
      utils::PortList({"eth1/5/2"}),
      mockPortStats,
      mockPortToPeer,
      mockPeerDrainStates,
      mockPeerPortInfo,
      mockDrainedInterfaces);

  ASSERT_EQ(model.portEntries()->size(), 1);
  EXPECT_EQ(*model.portEntries()->front().name(), "eth1/5/2");
}

TEST_F(CmdShowPortTestFixture, queueQueryClientRejectsUnknownPort) {
  setupMockedAgentServer();
  EXPECT_CALL(getMockAgent(), getAllPortInfo(_)).WillOnce([&](auto& entries) {
    entries = mockPortEntries;
  });

  EXPECT_THAT(
      [&] {
        CmdShowPortQueue().queryClient(
            localhost(), utils::PortList({"discards"}));
      },
      ThrowsMessage<std::invalid_argument>(StrEq("Unknown port(s): discards")));
}

} // namespace facebook::fboss
