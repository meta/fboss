// Copyright (c) Meta Platforms, Inc. and affiliates.

#include "fboss/fsdb/benchmarks/FsdbInternalBench.h"

#include <algorithm>
#include <utility>

#include <folly/Benchmark.h>
#include <folly/Preprocessor.h>
#include <folly/logging/LogConfig.h>
#include <folly/logging/LoggerDB.h>
#include <glog/logging.h>

#include "fboss/fsdb/benchmarks/FsdbInternalBenchMetrics.h"
#include "fboss/fsdb/benchmarks/SubscribableStorageMemoryBenchLib.h"
#include "fboss/fsdb/oper/tests/SubscribableStorageBenchLib.h"
#include "fboss/thrift_cow/storage/tests/CowStorageFsdbBenchLib.h"
#include "fboss/thrift_cow/storage/tests/TestDataFactory.h"

namespace facebook::fboss::fsdb::test {

namespace {

std::vector<std::string>& mutableInternalBenchNames() {
  static std::vector<std::string> names;
  return names;
}

void addInternalBench(std::string name, std::vector<std::string> gatedKeys) {
  registerInternalBenchMetrics(name, std::move(gatedKeys));
  mutableInternalBenchNames().push_back(std::move(name));
}

} // namespace

const std::vector<std::string>& internalBenchNames() {
  return mutableInternalBenchNames();
}

const std::vector<std::string>& selectedServerBenchNames() {
  static const std::vector<std::string> names{
      "FsdbSubscribeVoqStats",
      "FsdbSubscribeSysPortsAndRIFs",
      "FsdbUpdateSysPortsAndRIFs"};
  return names;
}

namespace {

[[maybe_unused]] const bool kSelectedServerBenchesAdded = [] {
  for (const auto& name : selectedServerBenchNames()) {
    addInternalBench(name, {});
  }
  return true;
}();

} // namespace

InternalBenchLogGuard::InternalBenchLogGuard()
    : savedStderrThreshold_(FLAGS_stderrthreshold) {
  auto& db = folly::LoggerDB::get();
  // Categories left out of getConfig() inherit their level, so lowering the
  // listed ones (root included) covers every category.
  const auto current = db.getConfig();
  for (const auto& [name, config] : current.getCategoryConfigs()) {
    savedLevels_.push_back({name, config.level, config.inheritParentLevel});
    db.setLevel(
        name,
        std::max(config.level, folly::LogLevel::ERR),
        config.inheritParentLevel);
  }
  google::SetStderrLogging(google::GLOG_ERROR);
}

InternalBenchLogGuard::~InternalBenchLogGuard() {
  auto& db = folly::LoggerDB::get();
  for (const auto& saved : savedLevels_) {
    db.setLevel(saved.category, saved.level, saved.inheritParentLevel);
  }
  google::SetStderrLogging(savedStderrThreshold_);
}

// Registers internal benchmark `name` with folly and the metric manifest. The
// variadic arguments are its gated counter keys; none for a time-only
// benchmark. The body that follows runs under InternalBenchLogGuard with
// `counters` and `iters` in scope.
#define FSDB_INTERNAL_BENCHMARK(name, ...)                               \
  static void FB_CONCATENATE(name, Body)(                                \
      folly::UserCounters & counters, unsigned iters);                   \
  [[maybe_unused]] static const bool FB_CONCATENATE(name, Registered) =  \
      (addInternalBench(FOLLY_PP_STRINGIZE(name), {__VA_ARGS__}), true); \
  BENCHMARK_COUNTERS(name, counters, iters) {                            \
    InternalBenchLogGuard logGuard;                                      \
    FB_CONCATENATE(name, Body)(counters, iters);                         \
  }                                                                      \
  static void FB_CONCATENATE(name, Body)(                                \
      [[maybe_unused]] folly::UserCounters & counters,                   \
      [[maybe_unused]] unsigned iters)

using test_data::RoleSelector;
using thrift_cow::test::fsdb_state_storage;
using thrift_cow::test::fsdb_stats_storage;

FSDB_INTERNAL_BENCHMARK(FsdbInternalStateStorageRsw, "max_allocated_KB") {
  fsdb_state_storage(counters, iters, RoleSelector::RSW, false);
}

FSDB_INTERNAL_BENCHMARK(FsdbInternalStateStorageRdsw, "max_allocated_KB") {
  fsdb_state_storage(counters, iters, RoleSelector::RDSW, false);
}

FSDB_INTERNAL_BENCHMARK(FsdbInternalStatsStorageRsw, "max_allocated_KB") {
  fsdb_stats_storage(counters, iters, RoleSelector::RSW, false);
}

FSDB_INTERNAL_BENCHMARK(FsdbInternalStatsStorageRdsw, "max_allocated_KB") {
  fsdb_stats_storage(counters, iters, RoleSelector::RDSW, false);
}

FSDB_INTERNAL_BENCHMARK(
    FsdbInternalCanonicalRibStorageFpf144x240,
    "max_allocated_KB") {
  thrift_cow::test::canonicalRib_storage(counters, iters, 144, 240, false);
}

FSDB_INTERNAL_BENCHMARK(
    FsdbInternalCanonicalRibPubSubFpf144x240S1,
    "max_allocated_KB",
    "max_peak_KB") {
  bm_canonicalrib_pubsub_mem(counters, iters, 144, 240, 1);
}

FSDB_INTERNAL_BENCHMARK(
    FsdbInternalCanonicalRibPubSubDuplo64x252S72,
    "max_allocated_KB",
    "max_peak_KB") {
  bm_canonicalrib_pubsub_mem(counters, iters, 64, 252, 72);
}

FSDB_INTERNAL_BENCHMARK(
    FsdbInternalServePeakRdswDefaultOnly,
    "serve_peak_KB",
    "retained_KB") {
  fsdb_serve_peak(counters, iters, true, 0, RoleSelector::RDSW, 5);
}

FSDB_INTERNAL_BENCHMARK(FsdbInternalServeUpdateStatePatch) {
  bm_serve_update_state(iters, 1, 0, 0);
}

FSDB_INTERNAL_BENCHMARK(
    FsdbInternalServeWildcardPatch5000Dynamic,
    "serve_ns_per_iter") {
  bm_serve_wildcard_patch(counters, iters, 5000, true);
}

} // namespace facebook::fboss::fsdb::test
