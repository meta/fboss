// (c) Facebook, Inc. and its affiliates. Confidential and proprietary.

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <folly/IPAddressV4.h>
#include <stdexcept>
#include <string>
#include <vector>

#include "fboss/agent/AddressUtil.h"
#include "fboss/agent/if/gen-cpp2/ctrl_types.h"

#include <thrift/lib/cpp2/reflection/testing.h>
#include "fboss/cli/fboss2/commands/show/interface/errors/CmdShowInterfaceErrors.h"
#include "fboss/cli/fboss2/commands/show/interface/errors/gen-cpp2/model_types.h"
#include "fboss/cli/fboss2/test/CmdHandlerTestBase.h"

using namespace ::testing;

namespace facebook::fboss {

/*
 * Set up test data
 */
std::map<int32_t, PortInfoThrift> createInterfaceErrorsEntries() {
  std::map<int32_t, PortInfoThrift> portMap;

  PortInfoThrift portEntry1;
  portEntry1.portId() = 1;
  portEntry1.name() = "eth1/1/1";

  PortCounters inputCounter;
  PortCounters outputCounter;
  PortErrors inputErrors;
  PortErrors outputErrors;
  inputErrors.errors() = 0;
  inputErrors.discards() = 0;
  outputErrors.errors() = 0;
  outputErrors.discards() = 0;

  inputCounter.errors() = inputErrors;
  outputCounter.errors() = outputErrors;

  portEntry1.input() = inputCounter;
  portEntry1.output() = outputCounter;

  PortInfoThrift portEntry2;
  portEntry2.portId() = 2;
  portEntry2.name() = "eth2/1/1";

  PortCounters inputCounter2;
  PortCounters outputCounter2;
  PortErrors inputErrors2;
  PortErrors outputErrors2;
  inputErrors2.errors() = 100;
  inputErrors2.discards() = 0;
  outputErrors2.errors() = 100;
  outputErrors2.discards() = 0;

  inputCounter2.errors() = inputErrors2;
  outputCounter2.errors() = outputErrors2;

  portEntry2.input() = inputCounter2;
  portEntry2.output() = outputCounter2;

  PortInfoThrift portEntry3;
  portEntry3.portId() = 3;
  portEntry3.name() = "eth3/1/1";

  PortCounters inputCounter3;
  PortCounters outputCounter3;
  PortErrors inputErrors3;
  PortErrors outputErrors3;
  inputErrors3.errors() = 0;
  inputErrors3.discards() = 100;
  outputErrors3.errors() = 0;
  outputErrors3.discards() = 100;

  inputCounter3.errors() = inputErrors3;
  outputCounter3.errors() = outputErrors3;

  portEntry3.input() = inputCounter3;
  portEntry3.output() = outputCounter3;

  portMap[folly::copy(portEntry1.portId().value())] = portEntry1;
  portMap[folly::copy(portEntry2.portId().value())] = portEntry2;
  portMap[folly::copy(portEntry3.portId().value())] = portEntry3;

  return portMap;
}

// eth1/1/1 and eth3/1/1 report ACL drops; eth2/1/1 runs on an ASIC that
// does not, so its HwPortStats leaves inAclDiscards_ unset.
std::map<std::string, HwPortStats> createInterfaceErrorsHwPortStats() {
  HwPortStats eth1Stats;
  eth1Stats.inAclDiscards_() = 0;
  HwPortStats eth2Stats;
  HwPortStats eth3Stats;
  eth3Stats.inAclDiscards_() = 40;
  return {
      {"eth1/1/1", eth1Stats},
      {"eth2/1/1", eth2Stats},
      {"eth3/1/1", eth3Stats}};
}

// fb303 rates for eth1/1/1 and eth3/1/1; eth2/1/1 has none.
std::map<std::string, int64_t> createInterfaceErrorsDiscardRates() {
  return {
      {"eth1/1/1.in_discards.rate.60", 0},
      {"eth1/1/1.in_acl_discards.rate.60", 0},
      {"eth3/1/1.in_discards.rate.60", 25},
      {"eth3/1/1.in_acl_discards.rate.60", 5}};
}

class CmdShowInterfaceErrorsTestFixture : public CmdHandlerTestBase {
 public:
  std::map<int32_t, facebook::fboss::PortInfoThrift> portEntries;
  std::map<std::string, HwPortStats> hwPortStats;
  std::map<std::string, int64_t> discardRates;
  std::vector<std::string> queriedEntries;
  void SetUp() override {
    CmdHandlerTestBase::SetUp();
    portEntries = createInterfaceErrorsEntries();
    hwPortStats = createInterfaceErrorsHwPortStats();
    discardRates = createInterfaceErrorsDiscardRates();
  }

  void expectPortQueries() {
    EXPECT_CALL(getMockAgent(), getAllPortInfo(_))
        .WillOnce(
            [&](auto& countersEntries) { countersEntries = portEntries; });
    EXPECT_CALL(getMockAgent(), getHwPortStats(_)).WillOnce([&](auto& stats) {
      stats = hwPortStats;
    });
  }
};

TEST_F(CmdShowInterfaceErrorsTestFixture, queryClient) {
  setupMockedAgentServer();
  expectPortQueries();
  EXPECT_CALL(getMockAgent(), getMultiSwitchRunState(_))
      .WillOnce([](auto& runState) { runState.multiSwitchEnabled() = false; });
  EXPECT_CALL(getMockAgent(), async_eb_getSelectedCounters(_, _))
      .WillOnce([&](auto callback, auto keys) {
        EXPECT_THAT(
            *keys,
            ElementsAre(
                "eth1/1/1.in_discards.rate.60",
                "eth1/1/1.in_acl_discards.rate.60",
                "eth2/1/1.in_discards.rate.60",
                "eth2/1/1.in_acl_discards.rate.60",
                "eth3/1/1.in_discards.rate.60",
                "eth3/1/1.in_acl_discards.rate.60"));
        callback->result(discardRates);
      });

  auto cmd = CmdShowInterfaceErrors();
  auto result = cmd.queryClient(localhost(), queriedEntries);
  auto model =
      cmd.createModel(portEntries, hwPortStats, discardRates, queriedEntries);

  EXPECT_THRIFT_EQ(model, result);
}

TEST_F(CmdShowInterfaceErrorsTestFixture, queryClientReadsOnlyQueriedRates) {
  setupMockedAgentServer();
  expectPortQueries();
  EXPECT_CALL(getMockAgent(), getMultiSwitchRunState(_))
      .WillOnce([](auto& runState) { runState.multiSwitchEnabled() = false; });
  EXPECT_CALL(getMockAgent(), async_eb_getSelectedCounters(_, _))
      .WillOnce([&](auto callback, auto keys) {
        EXPECT_THAT(
            *keys,
            ElementsAre(
                "eth3/1/1.in_discards.rate.60",
                "eth3/1/1.in_acl_discards.rate.60"));
        callback->result(discardRates);
      });

  auto model = CmdShowInterfaceErrors().queryClient(localhost(), {"eth3/1/1"});

  cli::InputDiscardRates expectedRates;
  expectedRates.discards() = 25;
  expectedRates.aclDiscards() = 5;
  expectedRates.otherDiscards() = 20;

  ASSERT_EQ(model.error_counters()->size(), 1);
  const auto& counter = model.error_counters()->front();
  ASSERT_TRUE(counter.inputDiscardRates().has_value());
  EXPECT_EQ(*counter.inputDiscardRates(), expectedRates);
}

TEST_F(CmdShowInterfaceErrorsTestFixture, queryClientWithoutRates) {
  setupMockedAgentServer();
  expectPortQueries();
  EXPECT_CALL(getMockAgent(), getMultiSwitchRunState(_))
      .WillOnce(
          Throw(std::runtime_error("multi-switch run state unavailable")));

  auto cmd = CmdShowInterfaceErrors();
  auto result = cmd.queryClient(localhost(), queriedEntries);
  auto model = cmd.createModel(portEntries, hwPortStats, {}, queriedEntries);

  EXPECT_THRIFT_EQ(model, result);
}

TEST_F(CmdShowInterfaceErrorsTestFixture, createModel) {
  auto cmd = CmdShowInterfaceErrors();
  auto model =
      cmd.createModel(portEntries, hwPortStats, discardRates, queriedEntries);
  auto errorCounters = model.error_counters().value();

  EXPECT_EQ(errorCounters.size(), 3);

  EXPECT_EQ(errorCounters[0].interfaceName().value(), "eth1/1/1");
  EXPECT_EQ(errorCounters[0].inputErrors().value(), 0);
  EXPECT_EQ(errorCounters[0].inputDiscards().value(), 0);
  EXPECT_EQ(errorCounters[0].outputErrors().value(), 0);
  EXPECT_EQ(errorCounters[0].outputDiscards().value(), 0);

  EXPECT_EQ(errorCounters[1].interfaceName().value(), "eth2/1/1");
  EXPECT_EQ(errorCounters[1].inputErrors().value(), 100);
  EXPECT_EQ(errorCounters[1].inputDiscards().value(), 0);
  EXPECT_EQ(errorCounters[1].outputErrors().value(), 100);
  EXPECT_EQ(errorCounters[1].outputDiscards().value(), 0);

  EXPECT_EQ(errorCounters[2].interfaceName().value(), "eth3/1/1");
  EXPECT_EQ(errorCounters[2].inputErrors().value(), 0);
  EXPECT_EQ(errorCounters[2].inputDiscards().value(), 100);
  EXPECT_EQ(errorCounters[2].outputErrors().value(), 0);
  EXPECT_EQ(errorCounters[2].outputDiscards().value(), 100);
}

TEST_F(CmdShowInterfaceErrorsTestFixture, createModelSplitsInputDiscards) {
  auto model = CmdShowInterfaceErrors().createModel(
      portEntries, hwPortStats, discardRates, queriedEntries);
  const auto& eth3 = model.error_counters()->at(2);
  cli::InputDiscardSplit expectedSplit;
  expectedSplit.aclDiscards() = 40;
  expectedSplit.otherDiscards() = 60;
  cli::InputDiscardRates expectedRates;
  expectedRates.discards() = 25;
  expectedRates.aclDiscards() = 5;
  expectedRates.otherDiscards() = 20;

  EXPECT_EQ(*eth3.interfaceName(), "eth3/1/1");
  ASSERT_TRUE(eth3.inputDiscardSplit().has_value());
  EXPECT_EQ(*eth3.inputDiscardSplit(), expectedSplit);
  ASSERT_TRUE(eth3.inputDiscardRates().has_value());
  EXPECT_EQ(*eth3.inputDiscardRates(), expectedRates);
}

TEST_F(CmdShowInterfaceErrorsTestFixture, createModelWithoutAclCounter) {
  auto model = CmdShowInterfaceErrors().createModel(
      portEntries, hwPortStats, discardRates, queriedEntries);
  const auto& eth2 = model.error_counters()->at(1);

  EXPECT_EQ(*eth2.interfaceName(), "eth2/1/1");
  EXPECT_FALSE(eth2.inputDiscardSplit().has_value());
  EXPECT_FALSE(eth2.inputDiscardRates().has_value());
}

TEST_F(CmdShowInterfaceErrorsTestFixture, createModelKeepsTotalRateWithoutAcl) {
  discardRates["eth2/1/1.in_discards.rate.60"] = 7;

  auto model = CmdShowInterfaceErrors().createModel(
      portEntries, hwPortStats, discardRates, queriedEntries);
  const auto& eth2 = model.error_counters()->at(1);
  cli::InputDiscardRates expectedRates;
  expectedRates.discards() = 7;

  ASSERT_TRUE(eth2.inputDiscardRates().has_value());
  EXPECT_EQ(*eth2.inputDiscardRates(), expectedRates);
}

TEST_F(CmdShowInterfaceErrorsTestFixture, createModelClampsOtherDiscards) {
  // An ACL drop counter that outlived the last reset of in_discards.
  hwPortStats["eth3/1/1"].inAclDiscards_() = 150;
  discardRates["eth3/1/1.in_acl_discards.rate.60"] = 30;

  auto model = CmdShowInterfaceErrors().createModel(
      portEntries, hwPortStats, discardRates, queriedEntries);
  const auto& eth3 = model.error_counters()->at(2);

  EXPECT_EQ(*eth3.inputDiscardSplit()->otherDiscards(), 0);
  EXPECT_EQ(*eth3.inputDiscardRates()->otherDiscards(), 0);
}

TEST_F(CmdShowInterfaceErrorsTestFixture, printOutput) {
  auto cmd = CmdShowInterfaceErrors();
  auto model =
      cmd.createModel(portEntries, hwPortStats, discardRates, queriedEntries);

  std::stringstream ss;
  cmd.printOutput(model, ss);

  std::string output = ss.str();
  std::string expectOutput =
      " Interface Name  Input Errors  Input Discards  ACL Discards  Other Discards  ACL Discards/s  Other Discards/s  Output Errors  Output Discards \n"
      "--------------------------------------------------------------------------------------------------------------------------------------------------------\n"
      " eth1/1/1        0             0               0             0               0               0                 0              0               \n"
      " eth2/1/1        100           0               --            --              --              --                100            0               \n"
      " eth3/1/1        0             100             40            60              5               20                0              100             \n\n";
  EXPECT_EQ(output, expectOutput);
}

// CLI reference wiki hooks: a human description and a non-empty sample model.
// Property checks only (no golden text).
TEST_F(CmdShowInterfaceErrorsTestFixture, wikiDocHooks) {
  EXPECT_FALSE(CmdShowInterfaceErrorsTraits::description().empty());
  EXPECT_FALSE(CmdShowInterfaceErrors::sampleModel().error_counters()->empty());
}

TEST_F(CmdShowInterfaceErrorsTestFixture, createModelRejectsUnknownPort) {
  EXPECT_THAT(
      [&] {
        CmdShowInterfaceErrors().createModel(
            portEntries, hwPortStats, discardRates, {"discards"});
      },
      ThrowsMessage<std::invalid_argument>(StrEq("Unknown port(s): discards")));
}

TEST_F(CmdShowInterfaceErrorsTestFixture, createModelFiltersKnownPorts) {
  auto model = CmdShowInterfaceErrors().createModel(
      portEntries, hwPortStats, discardRates, {"eth3/1/1"});

  ASSERT_EQ(model.error_counters()->size(), 1);
  EXPECT_EQ(*model.error_counters()->front().interfaceName(), "eth3/1/1");
}

} // namespace facebook::fboss
