// (c) Facebook, Inc. and its affiliates. Confidential and proprietary.

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <CLI/App.hpp>
#include <fboss/agent/if/gen-cpp2/ctrl_types.h>
#include <fboss/cli/fboss2/CmdGlobalOptions.h>
#include <fboss/cli/fboss2/utils/FilterOp.h>
#include <folly/IPAddress.h>
#include <thrift/lib/cpp2/reflection/testing.h>
#include <cstdint>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>
#include "fboss/agent/AddressUtil.h"
#include "fboss/cli/fboss2/commands/show/arp/CmdShowArp.h"
#include "fboss/cli/fboss2/commands/show/port/CmdShowPort.h"
#include "fboss/cli/fboss2/test/CmdHandlerTestBase.h"

using namespace ::testing;
namespace facebook::fboss {

/*
 * Set up port test data
 */
cli::ShowPortModel createTestPortModel() {
  cli::ShowPortModel model;

  cli::PortEntry entry1, entry2, entry3, entry4, entry5, entry6;
  entry1.id() = 1;
  entry1.hwLogicalPortId() = 1;
  entry1.name() = "eth1/5/1";
  entry1.adminState() = "Enabled";
  entry1.linkState() = "Down";
  entry1.speed() = "100G";
  entry1.profileId() = "PROFILE_100G_4_NRZ_CL91_COPPER";
  entry1.tcvrID() = 0;
  entry1.tcvrPresent() = "Present";

  entry2.id() = 2;
  entry2.hwLogicalPortId() = 2;
  entry2.name() = "eth1/5/2";
  entry2.adminState() = "Disabled";
  entry2.linkState() = "Down";
  entry2.speed() = "25G";
  entry2.profileId() = "PROFILE_25G_1_NRZ_CL74_COPPER";
  entry2.tcvrID() = 1;
  entry2.tcvrPresent() = "Present";

  entry3.id() = 3;
  entry3.hwLogicalPortId() = 3;
  entry3.name() = "eth1/5/3";
  entry3.adminState() = "Enabled";
  entry3.linkState() = "Up";
  entry3.speed() = "100G";
  entry3.profileId() = "PROFILE_100G_4_NRZ_CL91_COPPER";
  entry3.tcvrID() = 2;
  entry3.tcvrPresent() = "Absent";

  entry4.id() = 8;
  entry4.hwLogicalPortId() = 8;
  entry4.name() = "fab402/9/1";
  entry4.adminState() = "Enabled";
  entry4.linkState() = "Up";
  entry4.speed() = "100G";
  entry4.profileId() = "PROFILE_100G_4_NRZ_NOFEC_COPPER";
  entry4.tcvrID() = 3;
  entry4.tcvrPresent() = "Absent";

  entry5.id() = 7;
  entry5.hwLogicalPortId() = 7;
  entry5.name() = "eth1/10/2";
  entry5.adminState() = "Enabled";
  entry5.linkState() = "Up";
  entry5.speed() = "100G";
  entry5.profileId() = "PROFILE_100G_4_NRZ_CL91_OPTICAL";
  entry5.tcvrID() = 4;
  entry5.tcvrPresent() = "Present";

  entry6.id() = 9;
  entry6.hwLogicalPortId() = 9;
  entry6.name() = "eth1/4/1";
  entry6.adminState() = "Enabled";
  entry6.linkState() = "Up";
  entry6.speed() = "100G";
  entry6.profileId() = "PROFILE_100G_4_NRZ_CL91_OPTICAL";
  entry6.tcvrID() = 5;
  entry6.tcvrPresent() = "Present";

  model.portEntries() = {entry1, entry2, entry3, entry4, entry5, entry6};
  return model;
}

auto createSumAggregate() {
  CmdGlobalOptions::AggregateOption parsedAggregate;
  parsedAggregate.aggOp = CmdGlobalOptions().getAggregateOp("SUM");
  parsedAggregate.columnName = "tcvrID";
  parsedAggregate.acrossHosts = false;
  return parsedAggregate;
}

auto createMinAggregate() {
  CmdGlobalOptions::AggregateOption parsedAggregate;
  parsedAggregate.aggOp = CmdGlobalOptions().getAggregateOp("MIN");
  parsedAggregate.columnName = "hwLogicalPortId";
  parsedAggregate.acrossHosts = false;
  return parsedAggregate;
}

auto createMaxAggregate() {
  CmdGlobalOptions::AggregateOption parsedAggregate;
  parsedAggregate.aggOp = CmdGlobalOptions().getAggregateOp("MAX");
  parsedAggregate.columnName = "id";
  parsedAggregate.acrossHosts = false;
  return parsedAggregate;
}

auto createCountAggregate() {
  CmdGlobalOptions::AggregateOption parsedAggregate;
  parsedAggregate.aggOp = CmdGlobalOptions().getAggregateOp("COUNT");
  // no port_name column exists in the port thrift.
  parsedAggregate.columnName = "name";
  parsedAggregate.acrossHosts = false;
  return parsedAggregate;
}

auto createAvgAggregate() {
  CmdGlobalOptions::AggregateOption parsedAggregate;
  parsedAggregate.aggOp = CmdGlobalOptions().getAggregateOp("AVG");
  parsedAggregate.columnName = "tcvrID";
  parsedAggregate.acrossHosts = false;
  return parsedAggregate;
}

auto createFilterInput() {
  CmdGlobalOptions::FilterTerm filterTerm = {
      "linkState", std::make_shared<FilterOpEq>(), "Up"};
  CmdGlobalOptions::IntersectionList intersectList = {filterTerm};
  CmdGlobalOptions::UnionList unionList = {intersectList};
  return unionList;
}

class AggregateFixture : public CmdHandlerTestBase {
 public:
  cli::ShowPortModel model;
  ValidAggMapType validAggMap;

  void SetUp() override {
    CmdHandlerTestBase::SetUp();
    model = createTestPortModel();
    validAggMap = CmdShowPort().getValidAggs();
  }
};

TEST_F(AggregateFixture, sumAggregation) {
  const auto& parsedSumAgg = createSumAggregate();
  const auto& aggResult =
      performAggregation<CmdShowPort>(model, parsedSumAgg, validAggMap);
  EXPECT_EQ(aggResult, 15);
}

TEST_F(AggregateFixture, aggWithFilter) {
  const auto& validFilterMap = CmdShowPort().getValidFilters();
  const auto& filterInput = createFilterInput();
  const auto& filteredResult =
      filterOutput<CmdShowPort>(model, filterInput, validFilterMap);
  const auto& parsedCountAgg = createCountAggregate();
  const auto& aggResult = performAggregation<CmdShowPort>(
      filteredResult, parsedCountAgg, validAggMap);
  EXPECT_EQ(aggResult, 4);
}

TEST_F(AggregateFixture, minAggregation) {
  const auto& parsedSumAgg = createMinAggregate();
  const auto& aggResult =
      performAggregation<CmdShowPort>(model, parsedSumAgg, validAggMap);
  EXPECT_EQ(aggResult, 1);
}
TEST_F(AggregateFixture, MaxAggregation) {
  const auto& parsedSumAgg = createMaxAggregate();
  const auto& aggResult =
      performAggregation<CmdShowPort>(model, parsedSumAgg, validAggMap);
  EXPECT_EQ(aggResult, 9);
}

TEST_F(AggregateFixture, countAggregation) {
  const auto& parsedSumAgg = createCountAggregate();
  const auto& aggResult =
      performAggregation<CmdShowPort>(model, parsedSumAgg, validAggMap);
  EXPECT_EQ(aggResult, 6);
}

TEST_F(AggregateFixture, avgAggregation) {
  // tcvrID is 0 through 5 on the six ports.
  const auto& aggResult =
      performAggregation<CmdShowPort>(model, createAvgAggregate(), validAggMap);
  EXPECT_DOUBLE_EQ(aggResult, 2.5);
}

TEST_F(AggregateFixture, avgAggregationDoesNotOverflowColumnType) {
  cli::PortEntry entry;
  entry.tcvrID() = std::numeric_limits<int32_t>::max();
  cli::ShowPortModel largeModel;
  largeModel.portEntries() = {entry, entry};
  const auto& aggResult = performAggregation<CmdShowPort>(
      largeModel, createAvgAggregate(), validAggMap);
  EXPECT_DOUBLE_EQ(aggResult, std::numeric_limits<int32_t>::max());
}

TEST_F(AggregateFixture, avgAggregationOfNoRows) {
  const auto& aggResult = performAggregation<CmdShowPort>(
      cli::ShowPortModel(), createAvgAggregate(), validAggMap);
  EXPECT_DOUBLE_EQ(aggResult, 0);
}

std::vector<ArpEntryThrift> createArpEntriesWithTtls(
    const std::vector<int32_t>& ttls) {
  std::vector<ArpEntryThrift> entries;
  for (const auto ttl : ttls) {
    ArpEntryThrift entry;
    entry.ip() = network::toBinaryAddress(folly::IPAddress("10.0.0.1"));
    entry.ttl() = ttl;
    entries.push_back(entry);
  }
  return entries;
}

// Runs `show arp` with --aggregate-hosts against two hosts, `::1` and `0::1`.
// They are distinct host names that both reach the mock agent, so each host's
// ARP table is whichever response the mock gives to its query.
class CrossHostAggregationTest : public CmdHandlerTestBase {
 public:
  void SetUp() override {
    CmdHandlerTestBase::SetUp();
    previousOptions_ = CmdGlobalOptions::exchangeInvocationOverride(options_);
    setupMockedAgentServer();
  }

  void TearDown() override {
    CmdHandlerTestBase::TearDown();
    CmdGlobalOptions::exchangeInvocationOverride(previousOptions_);
  }

  struct RunResult {
    std::string out;
    bool failed{false};
  };

  RunResult runShowArp(const std::string& aggregate) {
    CLI::App app;
    options_->init(app);
    app.parse(
        "--host ::1 0::1 --ssl-policy plaintext --log-usage none "
        "--aggregate-hosts true --aggregate " +
            aggregate,
        false);

    RunResult result;
    testing::internal::CaptureStdout();
    try {
      CmdShowArp().run();
    } catch (const std::runtime_error&) {
      result.failed = true;
    }
    result.out = testing::internal::GetCapturedStdout();
    return result;
  }

  void expectArpTables(
      const std::vector<int32_t>& firstHostTtls,
      const std::vector<int32_t>& secondHostTtls) {
    EXPECT_CALL(getMockAgent(), getArpTable(_))
        .WillOnce(SetArgReferee<0>(createArpEntriesWithTtls(firstHostTtls)))
        .WillOnce(SetArgReferee<0>(createArpEntriesWithTtls(secondHostTtls)));
    EXPECT_CALL(getMockAgent(), getAllPortInfo(_)).Times(2);
    EXPECT_CALL(getMockAgent(), getDsfNodes(_)).Times(2);
  }

 private:
  std::shared_ptr<CmdGlobalOptions> options_ =
      std::make_shared<CmdGlobalOptions>();
  std::shared_ptr<CmdGlobalOptions> previousOptions_;
};

TEST_F(CrossHostAggregationTest, avgIsOverAllRowsOfAllHosts) {
  // 160 / 4 rows. The two hosts' own averages are 20 and 100.
  expectArpTables({10, 20, 30}, {100});
  const auto result = runShowArp("AVG(ttl)");
  EXPECT_FALSE(result.failed);
  EXPECT_EQ(result.out, "Result of aggregating across all hosts: 40\n");
}

TEST_F(CrossHostAggregationTest, sumMinMaxCountAcrossHosts) {
  const std::vector<std::pair<std::string, std::string>> cases = {
      {"SUM(ttl)", "160"},
      {"MIN(ttl)", "10"},
      {"MAX(ttl)", "100"},
      {"COUNT(ttl)", "4"},
  };
  for (const auto& [aggregate, expected] : cases) {
    SCOPED_TRACE(aggregate);
    expectArpTables({10, 20, 30}, {100});
    const auto result = runShowArp(aggregate);
    EXPECT_FALSE(result.failed);
    EXPECT_EQ(
        result.out,
        "Result of aggregating across all hosts: " + expected + "\n");
    Mock::VerifyAndClearExpectations(&getMockAgent());
  }
}

TEST_F(CrossHostAggregationTest, failedHostIsLeftOut) {
  EXPECT_CALL(getMockAgent(), getArpTable(_))
      .WillOnce(SetArgReferee<0>(createArpEntriesWithTtls({10, 20, 30})))
      .WillOnce(Throw(std::runtime_error("agent down")));
  EXPECT_CALL(getMockAgent(), getAllPortInfo(_)).Times(1);
  EXPECT_CALL(getMockAgent(), getDsfNodes(_)).Times(1);
  const auto result = runShowArp("SUM(ttl)");
  EXPECT_TRUE(result.failed);
  EXPECT_EQ(result.out, "Result of aggregating across all hosts: 60\n");
}

TEST_F(CrossHostAggregationTest, noResultWhenEveryHostFails) {
  EXPECT_CALL(getMockAgent(), getArpTable(_))
      .Times(2)
      .WillRepeatedly(Throw(std::runtime_error("agent down")));
  const auto result = runShowArp("SUM(ttl)");
  EXPECT_TRUE(result.failed);
  EXPECT_EQ(result.out, "");
}

} // namespace facebook::fboss
