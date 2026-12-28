// Copyright (c) Meta Platforms, Inc. and affiliates.
// All rights reserved.
//
// This source code is licensed under the BSD-style license found in the
// LICENSE file in the root directory of this source tree. An additional grant
// of patent rights can be found in the PATENTS file in the same directory.

#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <thrift/lib/cpp2/util/ScopedServerInterfaceThread.h>

#include <cstdint>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "fboss/agent/if/gen-cpp2/common_types.h"
#include "fboss/agent/if/gen-cpp2/ctrl_types.h"
#include "fboss/cli/fboss2/CmdGlobalOptions.h"
#include "fboss/cli/fboss2/commands/clear/CmdClearInterfaceCounters.h"
#include "fboss/cli/fboss2/commands/clear/interface/counters/phy/CmdClearInterfaceCountersPhy.h"
#include "fboss/cli/fboss2/test/CmdHandlerTestBase.h"
#include "fboss/cli/fboss2/test/MockClients.h"

using namespace ::testing;

namespace facebook::fboss {

namespace {

using PortIds = std::unique_ptr<std::vector<int32_t>>;

class MockClearAgent : public MockFbossCtrlAgent {
 public:
  MOCK_METHOD(void, clearPortStats, (PortIds), (override));
  MOCK_METHOD(void, clearAllPortStats, (), (override));
};

class MockClearHwAgent : public MockFbossHwCtrlAgent {
 public:
  MOCK_METHOD(void, clearInterfacePhyCounters, (PortIds), (override));
};

std::map<int32_t, PortInfoThrift> makePorts(
    const std::map<int32_t, std::string>& names) {
  std::map<int32_t, PortInfoThrift> ports;
  for (const auto& [portId, name] : names) {
    PortInfoThrift port;
    port.portId() = portId;
    port.name() = name;
    ports.emplace(portId, std::move(port));
  }
  return ports;
}

template <typename Handler>
std::unique_ptr<apache::thrift::ScopedServerInterfaceThread> startServer(
    std::shared_ptr<Handler> handler) {
  return std::make_unique<apache::thrift::ScopedServerInterfaceThread>(
      std::move(handler),
      "::1",
      0,
      CmdHandlerTestBase::createFastMockServerConfig());
}

} // namespace

class CmdClearInterfaceCountersTestFixture : public CmdHandlerTestBase {
 public:
  void SetUp() override {
    CmdHandlerTestBase::SetUp();
    agentServer_ = startServer(agent_);
    CmdGlobalOptions::getInstance()->setAgentThriftPort(
        agentServer_->getAddress().getPort());
  }

  void TearDown() override {
    hwAgentServers_.clear();
    agentServer_.reset();
    CmdHandlerTestBase::TearDown();
  }

 protected:
  // eth1/2/1 sorts after eth1/1/1 by name but has the lower port ID.
  void servePorts() {
    EXPECT_CALL(*agent_, getAllPortInfo(_)).WillOnce([](auto& entries) {
      entries = makePorts({{1, "eth1/2/1"}, {2, "eth1/1/1"}});
    });
  }

  void serveHwSwitchCount(int numHwSwitches) {
    std::map<int32_t, SwitchRunState> hwRunStates;
    for (int i = 0; i < numHwSwitches; ++i) {
      hwRunStates[i] = SwitchRunState::CONFIGURED;
    }
    EXPECT_CALL(*agent_, getMultiSwitchRunState(_))
        .WillOnce([hwRunStates](MultiSwitchRunState& runState) {
          runState.multiSwitchEnabled() = true;
          runState.hwIndexToRunState() = hwRunStates;
        });
  }

  MockClearHwAgent& addHwAgent(int switchIndex) {
    auto hwAgent = std::make_shared<StrictMock<MockClearHwAgent>>();
    hwAgentServers_.push_back(startServer(hwAgent));
    CmdGlobalOptions::getInstance()->setHwAgentThriftPort(
        switchIndex, hwAgentServers_.back()->getAddress().getPort());
    return *hwAgent;
  }

  std::shared_ptr<StrictMock<MockClearAgent>> agent_{
      std::make_shared<StrictMock<MockClearAgent>>()};

 private:
  std::unique_ptr<apache::thrift::ScopedServerInterfaceThread> agentServer_;
  std::vector<std::unique_ptr<apache::thrift::ScopedServerInterfaceThread>>
      hwAgentServers_;
};

TEST_F(CmdClearInterfaceCountersTestFixture, noInterfacesClearsAllPorts) {
  EXPECT_CALL(*agent_, clearAllPortStats());

  EXPECT_EQ(
      CmdClearInterfaceCounters().queryClient(localhost(), {}),
      "Counters cleared.");
}

TEST_F(CmdClearInterfaceCountersTestFixture, namedInterfacesClearTheirPorts) {
  servePorts();
  EXPECT_CALL(*agent_, clearPortStats(Pointee(ElementsAre(2, 1))));

  EXPECT_EQ(
      CmdClearInterfaceCounters().queryClient(
          localhost(), {"eth1/1/1", "eth1/2/1"}),
      "Counters cleared.");
}

TEST_F(CmdClearInterfaceCountersTestFixture, unknownInterfaceClearsNothing) {
  servePorts();

  try {
    CmdClearInterfaceCounters().queryClient(localhost(), {"eth1/1/1", "bogus"});
    FAIL() << "expected std::runtime_error";
  } catch (const std::runtime_error& ex) {
    EXPECT_STREQ(
        ex.what(), "bogus is not a valid interface name on this device");
  }
}

TEST_F(CmdClearInterfaceCountersTestFixture, phyNoInterfacesClearsEveryPort) {
  servePorts();
  serveHwSwitchCount(2);
  EXPECT_CALL(
      addHwAgent(0), clearInterfacePhyCounters(Pointee(ElementsAre(1, 2))));
  EXPECT_CALL(
      addHwAgent(1), clearInterfacePhyCounters(Pointee(ElementsAre(1, 2))));

  EXPECT_EQ(
      CmdClearInterfaceCountersPhy().queryClient(localhost(), {}),
      "Counters cleared.");
}

TEST_F(
    CmdClearInterfaceCountersTestFixture,
    phyNamedInterfacesClearTheirPorts) {
  servePorts();
  serveHwSwitchCount(1);
  EXPECT_CALL(
      addHwAgent(0), clearInterfacePhyCounters(Pointee(ElementsAre(2))));

  EXPECT_EQ(
      CmdClearInterfaceCountersPhy().queryClient(localhost(), {"eth1/1/1"}),
      "Counters cleared.");
}

TEST_F(CmdClearInterfaceCountersTestFixture, phyUnknownInterfaceClearsNothing) {
  servePorts();
  addHwAgent(0);

  EXPECT_THROW(
      CmdClearInterfaceCountersPhy().queryClient(localhost(), {"bogus"}),
      std::runtime_error);
}

TEST_F(CmdClearInterfaceCountersTestFixture, phyNoPortsSkipsHwAgents) {
  EXPECT_CALL(*agent_, getAllPortInfo(_)).WillOnce([](auto& entries) {
    entries.clear();
  });
  addHwAgent(0);

  EXPECT_EQ(
      CmdClearInterfaceCountersPhy().queryClient(localhost(), {}),
      "Counters cleared.");
}

TEST(CmdClearInterfaceCountersTest, printOutputWritesMessage) {
  testing::internal::CaptureStdout();
  CmdClearInterfaceCounters().printOutput("Counters cleared.");
  CmdClearInterfaceCountersPhy().printOutput("Counters cleared.");

  EXPECT_EQ(
      testing::internal::GetCapturedStdout(),
      "Counters cleared.\nCounters cleared.\n");
}

} // namespace facebook::fboss
