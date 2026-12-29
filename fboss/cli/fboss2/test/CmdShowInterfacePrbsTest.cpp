// (c) Meta Platforms, Inc. and affiliates. Confidential and proprietary.

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include "fboss/cli/fboss2/commands/show/interface/prbs/capabilities/CmdShowInterfacePrbsCapabilities.h"
#include "fboss/cli/fboss2/commands/show/interface/prbs/state/CmdShowInterfacePrbsState.h"
#include "fboss/cli/fboss2/commands/show/interface/prbs/stats/CmdShowInterfacePrbsStats.h"
#include "fboss/cli/fboss2/test/CmdHandlerTestBase.h"

using ::testing::_;
using ::testing::HasSubstr;
using ::testing::Throw;

namespace facebook::fboss {

namespace {

using InterfaceComponent = std::pair<std::string, phy::PortComponent>;

PortInfoThrift makePort(int32_t id, const std::string& name) {
  PortInfoThrift port;
  port.portId() = id;
  port.name() = name;
  return port;
}

prbs::InterfacePrbsState makePrbsState() {
  prbs::InterfacePrbsState state;
  state.polynomial() = prbs::PrbsPolynomial::PRBS31;
  state.generatorEnabled() = true;
  state.checkerEnabled() = true;
  return state;
}

phy::PrbsStats makePrbsStats() {
  phy::PrbsLaneStats lane;
  lane.laneId() = 0;
  lane.locked() = true;
  phy::PrbsStats stats;
  stats.laneStats() = {lane};
  return stats;
}

template <typename Model>
std::vector<InterfaceComponent> interfaceComponents(const Model& model) {
  std::vector<InterfaceComponent> rows;
  for (const auto& intfEntry : *model.interfaceEntries()) {
    for (const auto& entry : *intfEntry.componentEntries()) {
      rows.emplace_back(*entry.interfaceName(), *entry.component());
    }
  }
  return rows;
}

} // namespace

class CmdShowInterfacePrbsTestFixture : public CmdHandlerTestBase {
 public:
  void SetUp() override {
    CmdHandlerTestBase::SetUp();
    setupMockedAgentServer();
    setupMockedHwAgentServer();
    MultiSwitchRunState runState;
    runState.hwIndexToRunState()->insert({0, SwitchRunState::CONFIGURED});
    EXPECT_CALL(getMockAgent(), getMultiSwitchRunState(_))
        .WillRepeatedly([runState](auto& out) { out = runState; });
    // The agent lists a recycle port that has no PRBS: the ASIC and
    // qsfp_service report only eth1/1/1.
    EXPECT_CALL(getMockAgent(), getAllPortInfo(_))
        .WillRepeatedly([](auto& out) {
          out = {{1, makePort(1, "eth1/1/1")}, {2, makePort(2, "rcy1/1/1")}};
        });
    EXPECT_CALL(getMockHwAgent(), getAllInterfacePrbsStates(_, _))
        .WillRepeatedly(
            [](auto& out, auto) { out = {{"eth1/1/1", makePrbsState()}}; });
    EXPECT_CALL(getQsfpService(), getAllInterfacePrbsStates(_, _))
        .WillRepeatedly(
            [](auto& out, auto) { out = {{"eth1/1/1", makePrbsState()}}; });
    EXPECT_CALL(getMockHwAgent(), getAllInterfacePrbsStats(_, _))
        .WillRepeatedly(
            [](auto& out, auto) { out = {{"eth1/1/1", makePrbsStats()}}; });
    EXPECT_CALL(getQsfpService(), getAllInterfacePrbsStats(_, _))
        .WillRepeatedly(
            [](auto& out, auto) { out = {{"eth1/1/1", makePrbsStats()}}; });
  }
};

TEST_F(CmdShowInterfacePrbsTestFixture, stateForAllPortsSkipsPortsWithoutPrbs) {
  auto model = CmdShowInterfacePrbsState().queryClient(localhost(), {}, {});

  const std::vector<InterfaceComponent> expected{
      {"eth1/1/1", phy::PortComponent::ASIC},
      {"eth1/1/1", phy::PortComponent::GB_SYSTEM},
      {"eth1/1/1", phy::PortComponent::GB_LINE},
      {"eth1/1/1", phy::PortComponent::TRANSCEIVER_SYSTEM},
      {"eth1/1/1", phy::PortComponent::TRANSCEIVER_LINE},
  };
  EXPECT_EQ(interfaceComponents(model), expected);
}

TEST_F(CmdShowInterfacePrbsTestFixture, stateForAllPortsOfOneComponent) {
  auto model =
      CmdShowInterfacePrbsState().queryClient(localhost(), {}, {"asic"});

  const std::vector<InterfaceComponent> expected{
      {"eth1/1/1", phy::PortComponent::ASIC}};
  EXPECT_EQ(interfaceComponents(model), expected);
}

TEST_F(CmdShowInterfacePrbsTestFixture, stateForNamedPortWithoutPrbsFails) {
  try {
    CmdShowInterfacePrbsState().queryClient(localhost(), {"rcy1/1/1"}, {});
    FAIL() << "show interface rcy1/1/1 prbs state did not fail";
  } catch (const std::runtime_error& ex) {
    EXPECT_THAT(
        ex.what(), HasSubstr("Could not find interface in PRBS states"));
  }
}

TEST_F(CmdShowInterfacePrbsTestFixture, stateReportsServiceErrors) {
  EXPECT_CALL(getQsfpService(), getAllInterfacePrbsStates(_, _))
      .WillRepeatedly(Throw(thrift::FbossBaseError("qsfp_service not ready")));

  EXPECT_THROW(
      CmdShowInterfacePrbsState().queryClient(localhost(), {}, {}),
      thrift::FbossBaseError);
}

TEST_F(CmdShowInterfacePrbsTestFixture, statsForAllPortsSkipsPortsWithoutPrbs) {
  auto model =
      CmdShowInterfacePrbsStats().queryClient(localhost(), {}, {"asic"});

  const std::vector<InterfaceComponent> expected{
      {"eth1/1/1", phy::PortComponent::ASIC}};
  EXPECT_EQ(interfaceComponents(model), expected);
}

TEST_F(CmdShowInterfacePrbsTestFixture, statsForNamedPortWithoutPrbsFails) {
  try {
    CmdShowInterfacePrbsStats().queryClient(
        localhost(), {"rcy1/1/1"}, {"asic"});
    FAIL() << "show interface rcy1/1/1 prbs stats did not fail";
  } catch (const std::runtime_error& ex) {
    EXPECT_THAT(ex.what(), HasSubstr("Could not find interface in PRBS stats"));
  }
}

TEST_F(CmdShowInterfacePrbsTestFixture, statsReportsServiceErrors) {
  EXPECT_CALL(getMockHwAgent(), getAllInterfacePrbsStats(_, _))
      .WillRepeatedly(Throw(thrift::FbossBaseError("ASIC not configured")));

  EXPECT_THROW(
      CmdShowInterfacePrbsStats().queryClient(localhost(), {}, {"asic"}),
      thrift::FbossBaseError);
}

TEST_F(CmdShowInterfacePrbsTestFixture, wikiDocHooksCapabilities) {
  EXPECT_FALSE(CmdShowInterfacePrbsCapabilitiesTraits::description().empty());
  EXPECT_FALSE(
      CmdShowInterfacePrbsCapabilities::sampleModel()
          .interfaceEntries()
          ->empty());
}

TEST_F(CmdShowInterfacePrbsTestFixture, wikiDocHooksState) {
  EXPECT_FALSE(CmdShowInterfacePrbsStateTraits::description().empty());
  EXPECT_FALSE(
      CmdShowInterfacePrbsState::sampleModel().interfaceEntries()->empty());
}

} // namespace facebook::fboss
