// (c) Meta Platforms, Inc. and affiliates. Confidential and proprietary.

#include <cstdio>

#include <folly/Benchmark.h>
#include <folly/init/Init.h>
#include <folly/logging/LogLevel.h>
#include <folly/logging/LoggerDB.h>
#include <glog/logging.h>

#include <fboss/fsdb/benchmarks/SubscribableStorageMemoryBenchLib.h>
#include <fboss/thrift_cow/storage/tests/CowStorageBenchHelper.h>
#include <fboss/thrift_cow/storage/tests/TestDataFactory.h>

DEFINE_string(
    bm_role,
    "MaxScale",
    "Device role whose agent-stats scale to build. One of the roles in "
    "FsdbStatsDataFactory::getRoleScale: Minimal, MaxScale, RTSW, FTSW, STSW, "
    "RSW, FSW, SSW, XSW, MA, FA, RDSW, FDSW, SDSW, EDSW, RGSW.");

DEFINE_int32(
    bm_subscribers,
    5,
    "Total subscribers, spread round-robin over the occupied buckets. Held "
    "constant across the bucket-count cases so their deltas isolate the cost "
    "of a bucket; vary it to measure the cost of a subscription instead.");

namespace facebook::fboss::fsdb::test {

namespace {

test_data::RoleSelector roleFromFlag() {
  auto role = test_data::statsRoleFromString(FLAGS_bm_role);
  CHECK(role.has_value()) << "unknown --bm_role: " << FLAGS_bm_role;
  return *role;
}

} // namespace

BENCHMARK_COUNTERS_NAME_PARAM(
    fsdb_stats_storage,
    counters,
    tick_disabled,
    false,
    0,
    roleFromFlag(),
    FLAGS_bm_subscribers);

BENCHMARK_COUNTERS_NAME_PARAM(
    fsdb_stats_storage,
    counters,
    default_only,
    true,
    0,
    roleFromFlag(),
    FLAGS_bm_subscribers);

BENCHMARK_COUNTERS_NAME_PARAM(
    fsdb_stats_storage,
    counters,
    default_plus_1fast,
    true,
    1,
    roleFromFlag(),
    FLAGS_bm_subscribers);

BENCHMARK_COUNTERS_NAME_PARAM(
    fsdb_stats_storage,
    counters,
    default_plus_2fast,
    true,
    2,
    roleFromFlag(),
    FLAGS_bm_subscribers);

BENCHMARK_COUNTERS_NAME_PARAM(
    fsdb_stats_storage,
    counters,
    default_plus_3fast,
    true,
    3,
    roleFromFlag(),
    FLAGS_bm_subscribers);

BENCHMARK_COUNTERS_NAME_PARAM(
    fsdb_stats_storage,
    counters,
    default_plus_4fast,
    true,
    4,
    roleFromFlag(),
    FLAGS_bm_subscribers);

BENCHMARK_COUNTERS_NAME_PARAM(
    fsdb_serve_peak,
    counters,
    tick_disabled,
    false,
    0,
    roleFromFlag(),
    FLAGS_bm_subscribers);

BENCHMARK_COUNTERS_NAME_PARAM(
    fsdb_serve_peak,
    counters,
    default_only,
    true,
    0,
    roleFromFlag(),
    FLAGS_bm_subscribers);

BENCHMARK_COUNTERS_NAME_PARAM(
    fsdb_serve_peak,
    counters,
    default_plus_1fast,
    true,
    1,
    roleFromFlag(),
    FLAGS_bm_subscribers);

BENCHMARK_COUNTERS_NAME_PARAM(
    fsdb_serve_peak,
    counters,
    default_plus_4fast,
    true,
    4,
    roleFromFlag(),
    FLAGS_bm_subscribers);

} // namespace facebook::fboss::fsdb::test

int main(int argc, char* argv[]) {
  folly::Init init(&argc, &argv);
  // Suppress serve/stats log spew so the benchmark table stays readable.
  google::SetStderrLogging(google::GLOG_ERROR);
  folly::LoggerDB::get().setLevel(".", folly::LogLevel::ERR);

  if (FLAGS_bm_subscribers <= 0 || FLAGS_bm_memory_iters <= 0) {
    std::fprintf(
        stderr, "--bm_subscribers and --bm_memory_iters must be positive\n");
    return 1;
  }

  folly::runBenchmarks();
  return 0;
}
