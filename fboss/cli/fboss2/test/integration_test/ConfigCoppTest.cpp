// (c) Meta Platforms, Inc. and affiliates. Confidential and proprietary.

/**
 * End-to-end tests for `fboss2-dev config copp ...` commands.
 *
 * Covers the two families that mutate control-plane policing state:
 *
 *   - queue <id> [name <string> | rate-limit <kbps|pps> <max> | <attr>
 *     <value> ...] — hitless edits to entries in sw.cpuQueues[]; generic
 *     attributes (scheduling, weight, reserved-bytes, ...) flow through
 *     utils::applyPortQueueConfig.
 *   - reason <reason-name> queue <id> [order <n>] — hitless upsert into
 *     sw.cpuTrafficPolicy.rxReasonToQueueOrderedList[], positioned at <n>
 *     when given.
 *
 * For each attribute the test:
 *   1. Reads the current state from the agent's running config
 *   2. Applies the CLI change
 *   3. Commits the session (HITLESS — no agent restart)
 *   4. Verifies the running config reflects the new value
 *   5. Restores the original value (to leave the DUT unchanged)
 *
 * Requirements:
 *   - FBOSS agent is running with a valid configuration that already contains
 *     cpuQueues and cpuTrafficPolicy entries (true on every platform that
 *     supports the CPU port, which is every fboss DUT we ship).
 *   - The reason tests only touch rx reasons the running config already maps.
 *     ASICs with NO_RX_REASON_TRAP (e.g. Qumran4D) punt ARP, NDP, BGP, ... with
 *     CPU ACLs and map only a couple of rx reasons such as TTL_1, and their
 *     SAI refuses to create a host-interface trap for a new protocol reason.
 */

#include <fmt/format.h>
#include <folly/ScopeGuard.h>
#include <folly/json/dynamic.h>
#include <folly/json/json.h>
#include <folly/logging/xlog.h>
#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <optional>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#include <thrift/lib/cpp/util/EnumUtils.h>
#include "fboss/agent/gen-cpp2/switch_config_types.h"
#include "fboss/agent/if/gen-cpp2/FbossCtrlAsyncClient.h"
#include "fboss/cli/fboss2/test/integration_test/CoppTestUtils.h"
#include "fboss/cli/fboss2/test/integration_test/Fboss2IntegrationTest.h"
#include "fboss/cli/fboss2/utils/CmdClientUtilsCommon.h"
#include "fboss/cli/fboss2/utils/HostInfo.h"

using namespace facebook::fboss;
using ::testing::HasSubstr;

class ConfigCoppTest : public Fboss2IntegrationTest {
 protected:
  folly::dynamic getRunningConfig() const {
    HostInfo hostInfo("localhost");
    auto client =
        utils::createClient<apache::thrift::Client<FbossCtrl>>(hostInfo);
    std::string configStr;
    client->sync_getRunningConfig(configStr);
    return folly::parseJson(configStr);
  }

  // Find the cpuQueues entry with the given id, or return a null dynamic.
  folly::dynamic findQueue(int id) const {
    auto config = getRunningConfig();
    const auto& sw = config["sw"];
    if (!sw.count("cpuQueues") || !sw["cpuQueues"].isArray()) {
      throw std::runtime_error("Running config missing 'sw.cpuQueues' array");
    }
    for (const auto& q : sw["cpuQueues"]) {
      if (q.count("id") && q["id"].asInt() == id) {
        return q;
      }
    }
    return {nullptr};
  }

  // Return the first cpu queue id that exists in the running config.
  int getFirstExistingQueueId() const {
    auto config = getRunningConfig();
    const auto& queues = config["sw"]["cpuQueues"];
    if (!queues.isArray() || queues.empty()) {
      throw std::runtime_error("Running config has no cpuQueues entries");
    }
    return queues[0]["id"].asInt();
  }

  // The running config serializes thrift enums as integers, while the CLI
  // takes their names -- so read one back as the enum and let enumNameSafe
  // produce the token to feed the command.
  static cfg::QueueScheduling schedulingOf(const folly::dynamic& queue) {
    return static_cast<cfg::QueueScheduling>(queue["scheduling"].asInt());
  }

  // Look up the rxReason mapping for a numeric reason id in the running
  // config. Returns std::nullopt if not present.
  std::optional<int> findReasonQueueId(int rxReason) const {
    auto config = getRunningConfig();
    const auto& sw = config["sw"];
    if (!sw.count("cpuTrafficPolicy")) {
      return std::nullopt;
    }
    const auto& policy = sw["cpuTrafficPolicy"];
    if (!policy.count("rxReasonToQueueOrderedList")) {
      return std::nullopt;
    }
    for (const auto& entry : policy["rxReasonToQueueOrderedList"]) {
      if (entry["rxReason"].asInt() == rxReason) {
        return static_cast<int>(entry["queueId"].asInt());
      }
    }
    return std::nullopt;
  }

  struct ReasonMapping {
    int rxReason;
    int queueId;
  };

  // The running config's rxReasonToQueueOrderedList, in order.
  std::vector<ReasonMapping> reasonMappings() const {
    std::vector<ReasonMapping> mappings;
    auto config = getRunningConfig();
    const auto& sw = config["sw"];
    if (!sw.count("cpuTrafficPolicy") ||
        !sw["cpuTrafficPolicy"].count("rxReasonToQueueOrderedList")) {
      return mappings;
    }
    for (const auto& entry :
         sw["cpuTrafficPolicy"]["rxReasonToQueueOrderedList"]) {
      mappings.push_back(
          {static_cast<int>(entry["rxReason"].asInt()),
           static_cast<int>(entry["queueId"].asInt())});
    }
    return mappings;
  }

  // Position of rxReason in rxReasonToQueueOrderedList, if mapped.
  std::optional<size_t> findReasonIndex(int rxReason) const {
    auto mappings = reasonMappings();
    for (size_t i = 0; i < mappings.size(); ++i) {
      if (mappings[i].rxReason == rxReason) {
        return i;
      }
    }
    return std::nullopt;
  }

  // The thrift enum name (e.g. "TTL_1"), which `config copp reason` accepts.
  static std::string reasonName(int rxReason) {
    return apache::thrift::util::enumNameSafe(
        static_cast<cfg::PacketRxReason>(rxReason));
  }

  // The SAI schedulers currently programmed, one 'show hw-object SCHEDULER'
  // line each. The JSON output maps each host to that hw agent's text dump.
  std::set<std::string> saiSchedulers() {
    std::set<std::string> lines;
    auto dump = runCliJson({"show", "hw-object", "SCHEDULER"});
    for (const auto& [host, text] : dump.items()) {
      std::istringstream out(text.asString());
      std::string line;
      while (std::getline(out, line)) {
        if (line.find("SchedulerSaiId(") != std::string::npos) {
          lines.insert(line);
        }
      }
    }
    return lines;
  }

  // Shared body of the rate-limit minimum tests. On a CPU queue that already
  // has a rate, sets 'rate-limit <unit> <min> <max>' with a non-zero minimum
  // (the CLI defaults it to 0), then checks the minimum in the running config
  // and in the queue's SAI scheduler, and restores the queue's original rate.
  //
  // SaiSchedulerManager programs the minimum as the scheduler's
  // MinBandwidthRate: as-is with a packet meter (MeterType 0) for pps, and
  // converted from kbps to bytes per second (x1000/8) with a byte meter
  // (MeterType 1) for kbps.
  void checkCpuQueueRateMinimum(const std::string& unit) {
    const bool pps = unit == "pps";
    const std::string field = pps ? "pktsPerSec" : "kbitsPerSec";
    const std::string otherField = pps ? "kbitsPerSec" : "pktsPerSec";

    // A queue that already carries a rate, so it can be put back exactly.
    int queueId = -1;
    folly::dynamic originalRate = nullptr;
    auto config = getRunningConfig();
    for (const auto& q : config["sw"]["cpuQueues"]) {
      if (q.count("portQueueRate")) {
        queueId = static_cast<int>(q["id"].asInt());
        originalRate = q["portQueueRate"];
        break;
      }
    }
    if (queueId < 0) {
      GTEST_SKIP() << "No CPU queue has a rate-limit to restore afterwards";
    }
    const std::string originalUnit =
        originalRate.count("pktsPerSec") ? "pps" : "kbps";
    const auto& original =
        originalRate[originalUnit == "pps" ? "pktsPerSec" : "kbitsPerSec"];
    // Distinctive values, so the scheduler they produce is not one that
    // already exists.
    const int minimum = pps ? 123 : 456;
    const int maximum = pps ? 1123 : 1456;
    const int saiMin = pps ? minimum : minimum * 1000 / 8;
    const int saiMax = pps ? maximum : maximum * 1000 / 8;
    const std::string saiAttrs = fmt::format(
        "MeterType: {}, MinBandwidthRate: {}, MaxBandwidthRate: {})",
        pps ? 0 : 1,
        saiMin,
        saiMax);

    auto setRate = [&](const std::string& u, int64_t mn, int64_t mx) {
      return runCli(
          {"config",
           "copp",
           "queue",
           std::to_string(queueId),
           "rate-limit",
           u,
           std::to_string(mn),
           std::to_string(mx)});
    };
    // Puts the queue's original rate back. Armed as a guard so a failed
    // check still leaves the DUT as found; runs explicitly in Step 3.
    auto restore = [&]() {
      auto r = setRate(
          originalUnit,
          original["minimum"].asInt(),
          original["maximum"].asInt());
      if (r.exitCode != 0) {
        ADD_FAILURE() << "restore failed: " << r.stderr;
        return;
      }
      commitConfig();
    };
    auto restoreGuard = folly::makeGuard(restore);

    const auto schedulersBefore = saiSchedulers();
    for (const auto& line : schedulersBefore) {
      ASSERT_EQ(line.find(saiAttrs), std::string::npos)
          << "a scheduler with the test's rates already exists: " << line;
    }

    XLOG(INFO) << "[Step 1] queue " << queueId << " rate-limit " << unit << " "
               << minimum << " " << maximum;
    auto result = setRate(unit, minimum, maximum);
    ASSERT_EQ(result.exitCode, 0)
        << "stdout=" << result.stdout << " stderr=" << result.stderr;
    commitConfig();

    XLOG(INFO) << "[Step 2] Verifying the minimum in config and SAI...";
    auto queue = findQueue(queueId);
    ASSERT_FALSE(queue.isNull());
    ASSERT_TRUE(queue.count("portQueueRate"));
    const auto& rate = queue["portQueueRate"];
    ASSERT_TRUE(rate.count(field)) << field << " missing from portQueueRate";
    EXPECT_EQ(rate[field]["minimum"].asInt(), minimum);
    EXPECT_EQ(rate[field]["maximum"].asInt(), maximum);
    EXPECT_FALSE(rate.count(otherField))
        << otherField << " left set next to " << field;

    std::vector<std::string> matching;
    for (const auto& line : saiSchedulers()) {
      if (line.find(saiAttrs) != std::string::npos) {
        matching.push_back(line);
      }
    }
    ASSERT_EQ(matching.size(), 1)
        << "expected one SAI scheduler with '" << saiAttrs << "'";
    XLOG(INFO) << "SAI scheduler: " << matching[0];

    XLOG(INFO) << "[Step 3] Restoring rate-limit " << originalUnit << " "
               << original["minimum"].asInt() << " "
               << original["maximum"].asInt();
    restoreGuard.dismiss();
    restore();
    EXPECT_EQ(findQueue(queueId)["portQueueRate"], originalRate)
        << "queue rate not restored";
    for (const auto& line : saiSchedulers()) {
      EXPECT_EQ(line.find(saiAttrs), std::string::npos)
          << "test scheduler left after restore: " << line;
    }
  }
};

// queue <id>: when the id already exists in the running config, the
// command must be a no-op. We exercise the code path and verify the queue is
// still present (and unchanged) after commit.
TEST_F(ConfigCoppTest, CpuQueueEnsureExistsIsNoOp) {
  int id = getFirstExistingQueueId();
  XLOG(INFO) << "queue " << id << " (ensure-exists no-op)";

  auto before = findQueue(id);
  ASSERT_FALSE(before.isNull());
  std::string originalName = before.count("name") && before["name"].isString()
      ? before["name"].asString()
      : "";

  auto result = runCli({"config", "copp", "queue", std::to_string(id)});
  ASSERT_EQ(result.exitCode, 0)
      << "stdout=" << result.stdout << " stderr=" << result.stderr;
  EXPECT_THAT(result.stdout, HasSubstr(std::to_string(id)));
  commitConfig();

  auto after = findQueue(id);
  ASSERT_FALSE(after.isNull());
  std::string afterName = after.count("name") && after["name"].isString()
      ? after["name"].asString()
      : "";
  EXPECT_EQ(afterName, originalName);
}

TEST_F(ConfigCoppTest, CpuQueueSetName) {
  int id = getFirstExistingQueueId();
  auto before = findQueue(id);
  ASSERT_FALSE(before.isNull());
  std::string originalName = before.count("name") && before["name"].isString()
      ? before["name"].asString()
      : "";
  const std::string newName = "cpuQueue-test-nos6185";
  ASSERT_NE(originalName, newName);

  XLOG(INFO) << "queue " << id << " name " << newName;
  auto result =
      runCli({"config", "copp", "queue", std::to_string(id), "name", newName});
  ASSERT_EQ(result.exitCode, 0)
      << "stdout=" << result.stdout << " stderr=" << result.stderr;
  EXPECT_THAT(result.stdout, HasSubstr(newName));
  commitConfig();

  auto after = findQueue(id);
  ASSERT_FALSE(after.isNull());
  ASSERT_TRUE(after["name"].isString());
  EXPECT_EQ(after["name"].asString(), newName);

  XLOG(INFO) << "Restoring name to '" << originalName << "'";
  if (!originalName.empty()) {
    result = runCli(
        {"config", "copp", "queue", std::to_string(id), "name", originalName});
    ASSERT_EQ(result.exitCode, 0) << result.stderr;
    commitConfig();
    EXPECT_EQ(findQueue(id)["name"].asString(), originalName);
  }
}

// Sets the two-token <unit> <max> form in the unit the queue's rate already
// uses, so the test follows the platform's config (pps on ASICs with
// SCHEDULER_PPS, kbps elsewhere) instead of forcing pps everywhere.
TEST_F(ConfigCoppTest, CpuQueueSetRateLimit) {
  // The CLI has no unset, so only a queue that already has a rate can be put
  // back exactly.
  int targetId = -1;
  folly::dynamic originalRate = nullptr;
  auto config = getRunningConfig();
  for (const auto& q : config["sw"]["cpuQueues"]) {
    if (q.count("portQueueRate")) {
      targetId = static_cast<int>(q["id"].asInt());
      originalRate = q["portQueueRate"];
      break;
    }
  }
  if (targetId < 0) {
    GTEST_SKIP() << "No CPU queue has a rate-limit to restore afterwards";
  }
  const bool pps = originalRate.count("pktsPerSec") > 0;
  const std::string unit = pps ? "pps" : "kbps";
  const std::string field = pps ? "pktsPerSec" : "kbitsPerSec";
  const std::string otherField = pps ? "kbitsPerSec" : "pktsPerSec";
  const int originalMin = originalRate[field].getDefault("minimum", 0).asInt();
  const int originalMax = originalRate[field]["maximum"].asInt();
  XLOG(INFO) << "Using queue id=" << targetId << ", original rate-limit "
             << unit << " " << originalMin << " " << originalMax;

  const int newMax = originalMax == 1234 ? 1235 : 1234;
  XLOG(INFO) << "queue " << targetId << " rate-limit " << unit << " " << newMax;
  auto result = runCli(
      {"config",
       "copp",
       "queue",
       std::to_string(targetId),
       "rate-limit",
       unit,
       std::to_string(newMax)});
  ASSERT_EQ(result.exitCode, 0)
      << "stdout=" << result.stdout << " stderr=" << result.stderr;
  commitConfig();

  auto after = findQueue(targetId);
  ASSERT_FALSE(after.isNull());
  ASSERT_TRUE(after.count("portQueueRate"));
  ASSERT_TRUE(after["portQueueRate"].count(field));
  EXPECT_FALSE(after["portQueueRate"].count(otherField));
  EXPECT_EQ(after["portQueueRate"][field]["maximum"].asInt(), newMax);

  XLOG(INFO) << "Restoring rate-limit " << unit << " " << originalMin << " "
             << originalMax;
  result = runCli(
      {"config",
       "copp",
       "queue",
       std::to_string(targetId),
       "rate-limit",
       unit,
       std::to_string(originalMin),
       std::to_string(originalMax)});
  ASSERT_EQ(result.exitCode, 0) << result.stderr;
  commitConfig();
  EXPECT_EQ(findQueue(targetId)["portQueueRate"], originalRate)
      << "queue rate not restored";
}

// rate-limit <unit> <min> <max>: the minimum (Range.minimum) reaches the
// queue's SAI scheduler as MinBandwidthRate. pps and kbps take different
// paths in the agent (packet meter as-is vs byte meter in bytes per second),
// so each unit has its own test.
TEST_F(ConfigCoppTest, CpuQueueRateLimitMinimumPps) {
  checkCpuQueueRateMinimum("pps");
}

TEST_F(ConfigCoppTest, CpuQueueRateLimitMinimumKbps) {
  checkCpuQueueRateMinimum("kbps");
}

// Reason -> queue mapping: update an existing entry. The test moves the first
// reason the running config already maps, never a hardcoded one: CoPP
// policies differ per ASIC (Qumran4D maps no ARP reason, see the header), and
// adding a reason the SAI cannot trap would crash the hw agent.
TEST_F(ConfigCoppTest, ReasonToQueueUpdate) {
  auto mappings = reasonMappings();
  ASSERT_FALSE(mappings.empty())
      << "Running config has an empty rxReasonToQueueOrderedList";
  const int rxReason = mappings[0].rxReason;
  const int originalQueueId = mappings[0].queueId;
  const auto name = reasonName(rxReason);

  // Move it to another CPU queue the config already has.
  std::optional<int> newQueueId;
  const auto config = getRunningConfig();
  for (const auto& q : config["sw"]["cpuQueues"]) {
    if (q["id"].asInt() != originalQueueId) {
      newQueueId = static_cast<int>(q["id"].asInt());
      break;
    }
  }
  ASSERT_TRUE(newQueueId.has_value())
      << "Running config has a single CPU queue, nowhere to move " << name;

  XLOG(INFO) << "reason " << name << " queue " << *newQueueId << " (was "
             << originalQueueId << ")";
  auto result = runCli(
      {"config", "copp", "reason", name, "queue", std::to_string(*newQueueId)});
  ASSERT_EQ(result.exitCode, 0)
      << "stdout=" << result.stdout << " stderr=" << result.stderr;
  EXPECT_THAT(result.stdout, HasSubstr(name));
  commitConfig();

  EXPECT_EQ(findReasonQueueId(rxReason), newQueueId);

  XLOG(INFO) << "Restoring " << name << " -> queue " << originalQueueId;
  result = runCli(
      {"config",
       "copp",
       "reason",
       name,
       "queue",
       std::to_string(originalQueueId)});
  ASSERT_EQ(result.exitCode, 0) << result.stderr;
  commitConfig();
  EXPECT_EQ(findReasonQueueId(rxReason), originalQueueId);
}

// The CLI has no way to unset a weight, so the test works on a scratch queue
// it creates and then deletes instead of a live CPU queue: it creates the
// queue as WRR with a weight, switches it to SP, then deletes it, which leaves
// cpuQueues exactly as it found them.
TEST_F(ConfigCoppTest, CpuQueueSetSchedulingAndWeight) {
  constexpr auto kWrr = cfg::QueueScheduling::WEIGHTED_ROUND_ROBIN;
  constexpr auto kSp = cfg::QueueScheduling::STRICT_PRIORITY;
  constexpr int kWeight = 7;

  const auto config = getRunningConfig();
  const auto originalQueues = config["sw"]["cpuQueues"];
  const auto unusedId = findUnusedCpuQueueId(config);
  ASSERT_TRUE(unusedId.has_value())
      << "No unused cpu queue id in [0, 9] for a scratch queue";
  const int id = *unusedId;
  const auto streamType = scratchCpuQueueStreamType(config);

  XLOG(INFO) << "Creating scratch queue " << id << " stream-type " << streamType
             << " scheduling " << apache::thrift::util::enumNameSafe(kWrr)
             << " weight " << kWeight;
  // All edits ride in one invocation -- the command applies attribute pairs
  // left to right.
  auto result = runCli(
      {"config",
       "copp",
       "queue",
       std::to_string(id),
       "stream-type",
       streamType,
       "scheduling",
       apache::thrift::util::enumNameSafe(kWrr),
       "weight",
       std::to_string(kWeight)});
  ASSERT_EQ(result.exitCode, 0)
      << "stdout=" << result.stdout << " stderr=" << result.stderr;
  commitConfig();

  auto after = findQueue(id);
  ASSERT_FALSE(after.isNull());
  EXPECT_EQ(schedulingOf(after), kWrr);
  ASSERT_TRUE(after.count("weight"));
  EXPECT_EQ(after["weight"].asInt(), kWeight);

  XLOG(INFO) << "queue " << id << " scheduling "
             << apache::thrift::util::enumNameSafe(kSp);
  result = runCli(
      {"config",
       "copp",
       "queue",
       std::to_string(id),
       "scheduling",
       apache::thrift::util::enumNameSafe(kSp)});
  ASSERT_EQ(result.exitCode, 0) << result.stderr;
  commitConfig();

  after = findQueue(id);
  ASSERT_FALSE(after.isNull());
  EXPECT_EQ(schedulingOf(after), kSp);

  XLOG(INFO) << "Deleting scratch queue " << id;
  result = runCli({"delete", "copp", "queue", std::to_string(id)});
  ASSERT_EQ(result.exitCode, 0) << result.stderr;
  commitConfig();
  EXPECT_TRUE(findQueue(id).isNull());
  EXPECT_EQ(getRunningConfig()["sw"]["cpuQueues"], originalQueues)
      << "cpuQueues not restored";
}

// reason ... order <n>: move the last reason the running config maps to the
// front of rxReasonToQueueOrderedList and restore its original position. The
// list is position-sensitive, so the test asserts on the index, not just
// membership. Like ReasonToQueueUpdate, it only touches an existing mapping.
TEST_F(ConfigCoppTest, ReasonOrderMove) {
  auto mappings = reasonMappings();
  ASSERT_GE(mappings.size(), 2)
      << "Need at least two rx reasons mapped to test reordering";
  const size_t originalIndex = mappings.size() - 1;
  const int rxReason = mappings[originalIndex].rxReason;
  const auto queueId = std::to_string(mappings[originalIndex].queueId);
  const auto name = reasonName(rxReason);

  XLOG(INFO) << "reason " << name << " queue " << queueId
             << " order 0 (was index " << originalIndex << ")";
  auto result = runCli(
      {"config", "copp", "reason", name, "queue", queueId, "order", "0"});
  ASSERT_EQ(result.exitCode, 0)
      << "stdout=" << result.stdout << " stderr=" << result.stderr;
  commitConfig();
  EXPECT_EQ(findReasonIndex(rxReason), std::make_optional<size_t>(0));

  XLOG(INFO) << "Restoring " << name << " to index " << originalIndex;
  result = runCli(
      {"config",
       "copp",
       "reason",
       name,
       "queue",
       queueId,
       "order",
       std::to_string(originalIndex)});
  ASSERT_EQ(result.exitCode, 0) << result.stderr;
  commitConfig();
  EXPECT_EQ(findReasonIndex(rxReason), std::make_optional(originalIndex));
}
