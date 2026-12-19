// Copyright (c) Meta Platforms, Inc. and affiliates.

#include <algorithm>
#include <cstdint>
#include <initializer_list>
#include <limits>
#include <map>
#include <utility>
#include <variant>

#include <folly/json/dynamic.h>
#include <folly/json/json.h>
#include <gtest/gtest.h>

#include "fboss/fsdb/benchmarks/FsdbInternalBenchMetrics.h"

namespace facebook::fboss::fsdb::test {

namespace {

folly::detail::BenchmarkResult makeResult(
    const std::string& name,
    folly::UserCounters counters) {
  return folly::detail::BenchmarkResult{"file", name, 1.0, std::move(counters)};
}

bool anyErrorMentions(
    const InternalBenchMetrics& out,
    const std::string& needle) {
  for (const auto& err : out.errors) {
    if (err.find(needle) != std::string::npos) {
      return true;
    }
  }
  return false;
}

} // namespace

class FsdbInternalBenchMetricsTest : public ::testing::Test {
 protected:
  void SetUp() override {
    clearInternalBenchMetricsForTest();
  }
};

TEST_F(FsdbInternalBenchMetricsTest, allKeysPresent) {
  registerInternalBenchMetrics("A", {"k1", "k2"});
  auto out = collectInternalBenchMetrics(
      {makeResult(
          "A",
          {{"k1", folly::UserMetric(int64_t(1))},
           {"k2", folly::UserMetric(2.5)}})},
      "",
      "");
  EXPECT_TRUE(out.errors.empty());
  EXPECT_EQ(
      out.metrics,
      (folly::dynamic(folly::dynamic::object("k1", 1)("k2", 2.5))));
}

TEST_F(FsdbInternalBenchMetricsTest, missingKey) {
  registerInternalBenchMetrics("A", {"k1", "k2"});
  auto out = collectInternalBenchMetrics(
      {makeResult("A", {{"k1", folly::UserMetric(int64_t(1))}})}, "", "");
  ASSERT_EQ(out.errors.size(), 1);
  EXPECT_TRUE(anyErrorMentions(out, "A"));
  EXPECT_TRUE(anyErrorMentions(out, "k2"));
}

TEST_F(FsdbInternalBenchMetricsTest, nonFiniteValue) {
  registerInternalBenchMetrics("A", {"k1"});
  for (double bad :
       {std::numeric_limits<double>::quiet_NaN(),
        std::numeric_limits<double>::infinity()}) {
    auto out = collectInternalBenchMetrics(
        {makeResult("A", {{"k1", folly::UserMetric(bad)}})}, "", "");
    ASSERT_EQ(out.errors.size(), 1);
    EXPECT_TRUE(anyErrorMentions(out, "A"));
    EXPECT_TRUE(anyErrorMentions(out, "k1"));
    EXPECT_FALSE(out.metrics.count("k1"));
  }
}

TEST_F(FsdbInternalBenchMetricsTest, int64AndDouble) {
  registerInternalBenchMetrics("A", {"k1", "k2"});
  auto out = collectInternalBenchMetrics(
      {makeResult(
          "A",
          {{"k1", folly::UserMetric(int64_t(5))},
           {"k2", folly::UserMetric(0.5)}})},
      "",
      "");
  EXPECT_TRUE(out.errors.empty());
  EXPECT_TRUE(out.metrics["k1"].isInt());
  EXPECT_EQ(out.metrics["k1"].asInt(), 5);
  EXPECT_TRUE(out.metrics["k2"].isDouble());
  EXPECT_EQ(out.metrics["k2"].asDouble(), 0.5);
}

TEST_F(FsdbInternalBenchMetricsTest, duplicateKeyInOneBenchmark) {
  registerInternalBenchMetrics("A", {"k1", "k1"});
  auto out = collectInternalBenchMetrics(
      {makeResult("A", {{"k1", folly::UserMetric(int64_t(1))}})}, "", "");
  ASSERT_EQ(out.errors.size(), 1);
  EXPECT_TRUE(anyErrorMentions(out, "k1"));
}

TEST_F(FsdbInternalBenchMetricsTest, duplicateKeyReportedWhenSeveralRan) {
  registerInternalBenchMetrics("A", {"k1", "k1"});
  registerInternalBenchMetrics("B", {"k2"});
  testing::internal::CaptureStderr();
  auto out = collectInternalBenchMetrics(
      {makeResult("A", {{"k1", folly::UserMetric(int64_t(1))}}),
       makeResult("B", {{"k2", folly::UserMetric(int64_t(2))}})},
      "",
      "");
  testing::internal::GetCapturedStderr();
  EXPECT_TRUE(out.metrics.empty());
  ASSERT_EQ(out.errors.size(), 1);
  EXPECT_TRUE(anyErrorMentions(out, "k1"));
}

TEST_F(FsdbInternalBenchMetricsTest, severalRanSharedKeyNotExported) {
  registerInternalBenchMetrics("A", {"k1"});
  registerInternalBenchMetrics("B", {"k1"});
  testing::internal::CaptureStderr();
  auto out = collectInternalBenchMetrics(
      {makeResult("A", {{"k1", folly::UserMetric(int64_t(1))}}),
       makeResult("B", {{"k1", folly::UserMetric(int64_t(2))}})},
      "",
      "");
  auto err = testing::internal::GetCapturedStderr();
  EXPECT_TRUE(out.errors.empty());
  EXPECT_TRUE(out.metrics.empty());
  EXPECT_NE(err.find("note: 2 internal benchmarks ran"), std::string::npos);
}

TEST_F(FsdbInternalBenchMetricsTest, severalRanStillChecked) {
  registerInternalBenchMetrics("A", {"k1"});
  registerInternalBenchMetrics("B", {"k2", "k3"});
  testing::internal::CaptureStderr();
  auto out = collectInternalBenchMetrics(
      {makeResult("A", {{"k1", folly::UserMetric(int64_t(1))}}),
       makeResult(
           "B",
           {{"k2",
             folly::UserMetric(std::numeric_limits<double>::infinity())}})},
      "",
      "");
  testing::internal::GetCapturedStderr();
  EXPECT_TRUE(out.metrics.empty());
  ASSERT_EQ(out.errors.size(), 2);
  EXPECT_TRUE(anyErrorMentions(out, "k2"));
  EXPECT_TRUE(anyErrorMentions(out, "k3"));
}

TEST_F(FsdbInternalBenchMetricsTest, oneRanOfSeveralSelectedIsExported) {
  registerInternalBenchMetrics("A", {"k1"});
  registerInternalBenchMetrics("B", {"k1"});
  testing::internal::CaptureStderr();
  auto out = collectInternalBenchMetrics(
      {makeResult("A", {{"k1", folly::UserMetric(int64_t(1))}})}, "", "file");
  auto err = testing::internal::GetCapturedStderr();
  EXPECT_TRUE(out.errors.empty());
  EXPECT_EQ(out.metrics, (folly::dynamic(folly::dynamic::object("k1", 1))));
  EXPECT_EQ(err.find("note:"), std::string::npos);
}

TEST_F(FsdbInternalBenchMetricsTest, selectedButNoResult) {
  registerInternalBenchMetrics("A", {"k1"});
  auto out = collectInternalBenchMetrics({}, "A$", "");
  ASSERT_EQ(out.errors.size(), 1);
  EXPECT_TRUE(anyErrorMentions(out, "A"));
}

TEST_F(FsdbInternalBenchMetricsTest, unselectedNotRequired) {
  registerInternalBenchMetrics("A", {"k1"});
  registerInternalBenchMetrics("B", {"k2"});
  auto out = collectInternalBenchMetrics(
      {makeResult("A", {{"k1", folly::UserMetric(int64_t(1))}})}, "A$", "");
  EXPECT_TRUE(out.errors.empty());
  EXPECT_EQ(out.metrics, (folly::dynamic(folly::dynamic::object("k1", 1))));
}

TEST_F(FsdbInternalBenchMetricsTest, nonManifestIgnored) {
  auto out = collectInternalBenchMetrics(
      {makeResult("C", {{"x", folly::UserMetric(int64_t(1))}})}, "", "");
  EXPECT_TRUE(out.errors.empty());
  EXPECT_TRUE(out.metrics.empty());
}

TEST_F(FsdbInternalBenchMetricsTest, zeroSamplesIsMissing) {
  registerInternalBenchMetrics("A", {"max_allocated_KB"});
  auto out = collectInternalBenchMetrics({makeResult("A", {})}, "", "");
  ASSERT_EQ(out.errors.size(), 1);
  EXPECT_TRUE(anyErrorMentions(out, "max_allocated_KB"));
}

TEST_F(FsdbInternalBenchMetricsTest, invalidRegexIsError) {
  registerInternalBenchMetrics("A", {"k1"});
  auto out = collectInternalBenchMetrics({}, "(", "");
  EXPECT_EQ(out.errors.size(), 1);
  EXPECT_TRUE(out.metrics.empty());
}

TEST_F(FsdbInternalBenchMetricsTest, caseInsensitiveSelection) {
  registerInternalBenchMetrics("FsdbInternalA", {"k1"});
  auto out = collectInternalBenchMetrics(
      {makeResult("FsdbInternalA", {{"k1", folly::UserMetric(int64_t(1))}})},
      "(?i)fsdbinternala$",
      "");
  EXPECT_TRUE(out.errors.empty());
  EXPECT_EQ(out.metrics, (folly::dynamic(folly::dynamic::object("k1", 1))));

  out = collectInternalBenchMetrics({}, "(?i)fsdbinternala$", "");
  EXPECT_EQ(out.errors.size(), 1);

  out = collectInternalBenchMetrics({}, "fsdbinternala$", "");
  EXPECT_TRUE(out.errors.empty());
}

TEST_F(FsdbInternalBenchMetricsTest, fileRegexOnlyRequiresPresentResults) {
  registerInternalBenchMetrics("A", {"k1"});
  registerInternalBenchMetrics("B", {"k2"});
  auto out = collectInternalBenchMetrics(
      {makeResult("A", {{"k1", folly::UserMetric(int64_t(1))}})}, "", "file");
  EXPECT_TRUE(out.errors.empty());
  EXPECT_EQ(out.metrics, (folly::dynamic(folly::dynamic::object("k1", 1))));

  out = collectInternalBenchMetrics({makeResult("A", {})}, "", "file");
  ASSERT_EQ(out.errors.size(), 1);
  EXPECT_TRUE(anyErrorMentions(out, "k1"));
}

TEST_F(FsdbInternalBenchMetricsTest, fileRegexWarnsForEachMissingResult) {
  registerInternalBenchMetrics("A", {"k1"});
  registerInternalBenchMetrics("B", {"k2"});
  registerInternalBenchMetrics("C", {"k3"});
  testing::internal::CaptureStderr();
  auto out = collectInternalBenchMetrics(
      {makeResult("A", {{"k1", folly::UserMetric(int64_t(1))}})},
      "^[AB]$",
      "file");
  auto err = testing::internal::GetCapturedStderr();
  EXPECT_TRUE(out.errors.empty());
  EXPECT_EQ(err.find("benchmark A "), std::string::npos);
  EXPECT_NE(err.find("benchmark B "), std::string::npos);
  EXPECT_EQ(err.find("benchmark C "), std::string::npos);
  EXPECT_EQ(std::count(err.begin(), err.end(), '\n'), 1);
}

TEST_F(FsdbInternalBenchMetricsTest, duplicateResultIsError) {
  registerInternalBenchMetrics("A", {"k1"});
  auto out = collectInternalBenchMetrics(
      {makeResult("A", {{"k1", folly::UserMetric(int64_t(1))}}),
       makeResult(
           "A",
           {{"k1",
             folly::UserMetric(std::numeric_limits<double>::infinity())}})},
      "",
      "");
  ASSERT_EQ(out.errors.size(), 1);
  EXPECT_TRUE(anyErrorMentions(out, "benchmark A "));
  EXPECT_TRUE(out.metrics.empty());
}

TEST_F(FsdbInternalBenchMetricsTest, registeredManifestReflectsRegistrations) {
  EXPECT_TRUE(registeredInternalBenchMetrics().empty());
  registerInternalBenchMetrics("A", {"k1", "k2"});
  registerInternalBenchMetrics("B", {});
  registerInternalBenchMetrics("A", {"k3"});
  EXPECT_EQ(
      registeredInternalBenchMetrics(),
      (std::map<std::string, std::vector<std::string>>{
          {"A", {"k3"}}, {"B", {}}}));
}

TEST(FsdbInternalBenchParseTest, roundTripKeepsCounterTypes) {
  std::vector<folly::detail::BenchmarkResult> results{
      folly::detail::BenchmarkResult{
          "f.cpp",
          "A",
          12.5,
          {{"i", folly::UserMetric(int64_t(7))},
           {"whole", folly::UserMetric(3.0)},
           {"d", folly::UserMetric(0.25, folly::UserMetric::Type::TIME)},
           {"big", folly::UserMetric(int64_t(1) << 60)},
           {"huge", folly::UserMetric(1e20)}}},
      folly::detail::BenchmarkResult{"f.cpp", "B", 1.0, {}}};
  folly::dynamic dyn;
  folly::benchmarkResultsToDynamic(results, dyn);

  auto parsed = parseBenchResultsVerboseJson(folly::toPrettyJson(dyn));
  EXPECT_TRUE(parsed.errors.empty());
  ASSERT_EQ(parsed.results.size(), 2);
  EXPECT_EQ(parsed.results[0].file, "f.cpp");
  EXPECT_EQ(parsed.results[0].name, "A");
  EXPECT_EQ(parsed.results[0].timeInNs, 12.5);
  const auto& counters = parsed.results[0].counters;
  ASSERT_EQ(counters.size(), 5);
  EXPECT_EQ(counters.at("i"), folly::UserMetric(int64_t(7)));
  // folly writes an integral double without a fraction, so it reads back as
  // an int64 of the same value.
  EXPECT_EQ(counters.at("whole"), folly::UserMetric(int64_t(3)));
  EXPECT_EQ(
      counters.at("d"), folly::UserMetric(0.25, folly::UserMetric::Type::TIME));
  EXPECT_TRUE(std::holds_alternative<double>(counters.at("d").value));
  EXPECT_DOUBLE_EQ(
      std::visit(
          [](auto v) { return static_cast<double>(v); },
          counters.at("huge").value),
      1e20);
  EXPECT_EQ(counters.at("big"), folly::UserMetric(int64_t(1) << 60));
  EXPECT_EQ(parsed.results[1].name, "B");
  EXPECT_TRUE(parsed.results[1].counters.empty());
}

TEST(FsdbInternalBenchParseTest, emptyArray) {
  auto parsed = parseBenchResultsVerboseJson("[]");
  EXPECT_TRUE(parsed.errors.empty());
  EXPECT_TRUE(parsed.results.empty());
}

TEST(FsdbInternalBenchParseTest, malformedInputIsErrorNotThrow) {
  for (const char* bad :
       {"",
        "not json",
        "{}",
        "[1]",
        "[[\"f\", \"A\"]]",
        "[[\"f\", \"A\", 1.0, 5]]",
        "[[\"f\", \"A\", 1.0, {\"k\": {\"type\": 0}}]]",
        "[[\"f\", \"A\", 1.0, {\"k\": {\"value\": \"x\", \"type\": 0}}]]"}) {
    ParsedBenchResults parsed;
    EXPECT_NO_THROW(parsed = parseBenchResultsVerboseJson(bad)) << bad;
    EXPECT_FALSE(parsed.errors.empty()) << bad;
  }
}

} // namespace facebook::fboss::fsdb::test
