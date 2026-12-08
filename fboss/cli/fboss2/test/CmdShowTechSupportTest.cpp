// (c) Meta Platforms, Inc. and affiliates. Confidential and proprietary.

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <map>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "fboss/agent/AddressUtil.h"
#include "fboss/cli/fboss2/commands/show/facebook/techsupport/CmdShowTechSupport.h"
#include "fboss/cli/fboss2/commands/show/facebook/techsupport/gen-cpp2/model_types.h"

using namespace ::testing;

namespace facebook::fboss {

FabricReachabilityStats createReachabilityStats() {
  FabricReachabilityStats stats;
  stats.mismatchCount() = 0;
  stats.missingCount() = 0;
  return stats;
}

CmdShowTechSupport::RetType createTechSupportModel(
    const std::optional<std::string>& agentBootType,
    const std::map<int16_t, std::string>& hwAgentBootType,
    const std::map<int16_t, std::string>& hwAgentRevision = {},
    bool netosNative = true) {
  CmdShowTechSupport cmd;
  ServiceInfo agentInfo;
  agentInfo.version = "agent-revision";

  std::map<int16_t, bool> hwAgentStatus;
  std::map<int16_t, ServiceInfo> hwAgentInfo;
  for (const auto& hwAgentBootTypeEntry : hwAgentBootType) {
    hwAgentStatus[hwAgentBootTypeEntry.first] = true;
    hwAgentInfo[hwAgentBootTypeEntry.first].bundle = "hw-agent-version";
    hwAgentInfo[hwAgentBootTypeEntry.first].version = agentInfo.version;
  }
  for (const auto& [switchIndex, revision] : hwAgentRevision) {
    hwAgentInfo[switchIndex].version = revision;
  }

  return cmd.createModel(
      {},
      agentInfo,
      {},
      {},
      {},
      {},
      {},
      std::nullopt,
      std::nullopt,
      {},
      {},
      createReachabilityStats(),
      {},
      {},
      {},
      {},
      {},
      {},
      hwAgentStatus,
      hwAgentInfo,
      agentBootType,
      hwAgentBootType,
      netosNative);
}

std::string captureTechSupportOutput(CmdShowTechSupport::RetType model) {
  CmdShowTechSupport cmd;
  testing::internal::CaptureStdout();
  cmd.printOutput(model);
  return testing::internal::GetCapturedStdout();
}

std::vector<std::string> getLinesContaining(
    const std::string& output,
    const std::string& needle) {
  std::vector<std::string> lines;
  std::stringstream stream(output);
  std::string line;
  while (std::getline(stream, line)) {
    if (line.find(needle) != std::string::npos) {
      lines.push_back(line);
    }
  }
  return lines;
}

MySidEntry makeMySidEntry(const std::string& prefix) {
  MySidEntry entry;
  entry.mySid() = network::toIPPrefix(folly::IPAddress::createNetwork(prefix));
  return entry;
}

std::string getLineContaining(
    const std::string& output,
    const std::string& needle) {
  const auto lines = getLinesContaining(output, needle);
  return lines.empty() ? "" : lines.front();
}

TEST(CmdShowTechSupportTest, createModelSetsAgentBootType) {
  auto model = createTechSupportModel("WARM_BOOT", {});

  EXPECT_EQ(model.agentBootType().value(), "WARM_BOOT");
  EXPECT_TRUE(model.hwAgentBootType()->empty());
}

TEST(CmdShowTechSupportTest, printOutputAlignsBootTypesInServiceTable) {
  auto model = createTechSupportModel(
      "WARM_BOOT",
      {
          {0, "COLD_BOOT"},
          {1, "WARM_BOOT"},
      });

  const auto output = captureTechSupportOutput(std::move(model));
  const auto header = getLineContaining(output, "Boot Type");
  const auto agent = getLineContaining(output, "Agent");
  const auto hwAgent0 = getLineContaining(output, "Hw-Agent 0");
  const auto hwAgent1 = getLineContaining(output, "Hw-Agent 1");

  ASSERT_NE(header, "");
  ASSERT_NE(agent, "");
  ASSERT_NE(hwAgent0, "");
  ASSERT_NE(hwAgent1, "");

  const auto bootTypeColumn = header.find("Boot Type");
  EXPECT_EQ(agent.find("WARM_BOOT"), bootTypeColumn);
  EXPECT_EQ(hwAgent0.find("COLD_BOOT"), bootTypeColumn);
  EXPECT_EQ(hwAgent1.find("WARM_BOOT"), bootTypeColumn);
}

TEST(CmdShowTechSupportTest, createModelSetsHwAgentVersionAndRevision) {
  auto model = createTechSupportModel(
      "WARM_BOOT", {{0, "WARM_BOOT"}, {1, "WARM_BOOT"}}, {{1, "old-revision"}});

  const std::map<int16_t, std::string> expectedVersion{
      {0, "hw-agent-version"}, {1, "hw-agent-version"}};
  const std::map<int16_t, std::string> expectedRevision{
      {0, "agent-revision"}, {1, "old-revision"}};
  EXPECT_EQ(*model.hwAgentVersion(), expectedVersion);
  EXPECT_EQ(*model.hwAgentRevision(), expectedRevision);
}

TEST(CmdShowTechSupportTest, printOutputWarnsOnlyForMismatchedHwAgent) {
  auto model = createTechSupportModel(
      "WARM_BOOT", {{0, "WARM_BOOT"}, {1, "WARM_BOOT"}}, {{1, "old-revision"}});

  const std::vector<std::string> expected{
      "Warning: Version mismatch between sw-agent and hw-agent 1 (build revision agent-revision vs old-revision)."};
  EXPECT_EQ(
      getLinesContaining(captureTechSupportOutput(std::move(model)), "Warning"),
      expected);
}

TEST(CmdShowTechSupportTest, printOutputSkipsWarningWhenRevisionUnknown) {
  auto model =
      createTechSupportModel("WARM_BOOT", {{0, "WARM_BOOT"}}, {{0, ""}});

  EXPECT_TRUE(
      getLinesContaining(captureTechSupportOutput(std::move(model)), "Warning")
          .empty());
}

TEST(
    CmdShowTechSupportTest,
    createModelOmitsHwAgentRevisionWhenNotNetosNative) {
  auto model =
      createTechSupportModel("WARM_BOOT", {{0, "WARM_BOOT"}}, {}, false);

  const std::map<int16_t, std::string> expectedVersion{{0, "hw-agent-version"}};
  EXPECT_EQ(*model.hwAgentVersion(), expectedVersion);
  EXPECT_FALSE(model.hwAgentRevision().has_value());
}

TEST(CmdShowTechSupportTest, printOutputKeepsLegacyWarningWhenNotNetosNative) {
  auto model = createTechSupportModel(
      "WARM_BOOT",
      {{0, "WARM_BOOT"}, {1, "WARM_BOOT"}},
      {{1, "old-revision"}},
      false);
  model.agentBundle() = "sw-agent-bundle";

  const std::vector<std::string> expected(
      2, "Warning: Version mismatch between sw-agent and hw-agent.");
  EXPECT_EQ(
      getLinesContaining(captureTechSupportOutput(std::move(model)), "Warning"),
      expected);
}

TEST(CmdShowTechSupportTest, createRbbPlaneLocatorCheckGroupsMySidsByBlock) {
  CmdShowTechSupport cmd;
  const std::vector<MySidEntry> dualLocatorEntries{
      makeMySidEntry("fdad:200:10d3::/48"),
      makeMySidEntry("fdad:200:7fff::/48"),
      makeMySidEntry("fdad:ffff:10d3::/48"),
      makeMySidEntry("fdad:ffff:7fff::/48"),
  };

  const auto check = cmd.createRbbPlaneLocatorCheck(
      "rbb-plane-0003-001",
      "rb001-01.mca1",
      {{"rb001-01.mca1", dualLocatorEntries}, {"rb001-01.nha6", std::nullopt}});

  const std::map<std::string, std::vector<std::string>> expectedLocators{
      {"rb001-01.mca1", {"fdad:200::/32", "fdad:ffff::/32"}}};
  EXPECT_EQ(*check.deviceToLocators(), expectedLocators);
  EXPECT_EQ(
      *check.unreachableDevices(), std::vector<std::string>{"rb001-01.nha6"});
}

TEST(
    CmdShowTechSupportTest,
    printRbbPlaneLocatorCheckConsistentDualPlaneSortedBySite) {
  CmdShowTechSupport cmd;
  const std::vector<MySidEntry> dualLocatorEntries{
      makeMySidEntry("fdad:200:10d3::/48"),
      makeMySidEntry("fdad:ffff:10d3::/48"),
  };
  auto model = createTechSupportModel("WARM_BOOT", {});
  model.rbbPlaneLocatorCheck() = cmd.createRbbPlaneLocatorCheck(
      "rbb-plane-0003-001",
      "rb001-01.mca1",
      {{"rb001-01.mca1", dualLocatorEntries},
       {"rb001-01.nha6", dualLocatorEntries},
       {"rb001-02.mca1", dualLocatorEntries}});

  const auto output = captureTechSupportOutput(std::move(model));

  const auto rows = getLinesContaining(output, "MATCH");
  ASSERT_EQ(rows.size(), 3);
  EXPECT_THAT(rows[0], HasSubstr("rb001-01.mca1"));
  EXPECT_THAT(rows[1], HasSubstr("rb001-02.mca1"));
  EXPECT_THAT(rows[2], HasSubstr("rb001-01.nha6"));
  EXPECT_THAT(output, Not(HasSubstr("MISMATCH")));
  EXPECT_THAT(output, Not(HasSubstr("LEGACY")));
  EXPECT_THAT(
      output,
      HasSubstr(
          "SRv6 locators consistent across rbb-plane-0003-001 (3 devices)"));
}

TEST(CmdShowTechSupportTest, printRbbPlaneLocatorCheckFlagsLaggingDevices) {
  CmdShowTechSupport cmd;
  auto model = createTechSupportModel("WARM_BOOT", {});
  model.rbbPlaneLocatorCheck() = cmd.createRbbPlaneLocatorCheck(
      "rbb-plane-0003-002",
      "rb002-01.mca1",
      {{"rb002-01.mca1",
        std::vector<MySidEntry>{makeMySidEntry("fdad:201:10d3::/48")}},
       {"rb002-02.mca1",
        std::vector<MySidEntry>{makeMySidEntry("fdad:201:10d5::/48")}},
       {"rb002-03.mca1",
        std::vector<MySidEntry>{makeMySidEntry("fdad:ffff:10d3::/48")}},
       {"rb002-04.mca1",
        std::vector<MySidEntry>{makeMySidEntry("fdad:202:10d3::/48")}},
       {"rb002-01.nha6", std::nullopt}});

  const auto output = captureTechSupportOutput(std::move(model));

  EXPECT_THAT(
      getLineContaining(output, "rb002-02.mca1"),
      AllOf(HasSubstr("MATCH"), Not(HasSubstr("MISMATCH"))));
  EXPECT_THAT(getLineContaining(output, "rb002-03.mca1"), HasSubstr("LEGACY"));
  EXPECT_THAT(
      getLineContaining(output, "rb002-04.mca1"), HasSubstr("MISMATCH"));
  EXPECT_THAT(
      getLineContaining(output, "rb002-01.nha6"), HasSubstr("UNREACHABLE"));
  EXPECT_THAT(
      output,
      HasSubstr(
          "Warning: SRv6 locator check failed for rbb-plane-0003-002: 3 of 5 devices"));
}

TEST(
    CmdShowTechSupportTest,
    printRbbPlaneLocatorCheckReportsMissingLocalLocators) {
  CmdShowTechSupport cmd;
  auto model = createTechSupportModel("WARM_BOOT", {});
  model.rbbPlaneLocatorCheck() = cmd.createRbbPlaneLocatorCheck(
      "rbb-plane-0003-002",
      "rb002-01.mca1",
      {{"rb002-01.mca1", std::nullopt},
       {"rb002-02.mca1",
        std::vector<MySidEntry>{makeMySidEntry("fdad:201:10d5::/48")}}});

  const auto output = captureTechSupportOutput(std::move(model));

  EXPECT_THAT(
      output,
      HasSubstr(
          "RB plane SRv6 locator check failed: no SRv6 locators from local device rb002-01.mca1"));
  EXPECT_THAT(output, Not(HasSubstr("MISMATCH")));
}

} // namespace facebook::fboss
