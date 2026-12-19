// Copyright (c) Meta Platforms, Inc. and affiliates.

#include "fboss/thrift_cow/storage/tests/CowStorageFsdbBenchLib.h"

#include "fboss/thrift_cow/storage/tests/CowStorageBenchHelper.h"

namespace facebook::fboss::thrift_cow::test {

void fsdb_state_storage(
    folly::UserCounters& counters,
    unsigned iters,
    test_data::RoleSelector selector,
    bool enableHybridStorage) {
  auto factory = test_data::FsdbStateDataFactory(selector);
  bm_storage_metrics_helper<test_data::FsdbStateDataFactory::RootT>(
      factory, counters, iters, selector, enableHybridStorage);
}

void fsdb_stats_storage(
    folly::UserCounters& counters,
    unsigned iters,
    test_data::RoleSelector selector,
    bool enableHybridStorage) {
  auto factory = test_data::FsdbStatsDataFactory(selector);
  bm_storage_metrics_helper<test_data::FsdbStatsDataFactory::RootT>(
      factory, counters, iters, selector, enableHybridStorage);
}

void canonicalRib_storage(
    folly::UserCounters& counters,
    unsigned iters,
    int numPods,
    int numPrefixesPerPod,
    bool enableHybridStorage) {
  auto scale = test_data::BgpRibMapDataGenerator::makeGtswScale(
      /*isFPF=*/true, numPods, numPrefixesPerPod);
  auto factory =
      test_data::BgpRibMapDataGenerator(test_data::RoleSelector::GTSW, scale);
  bm_storage_metrics_helper<test_data::BgpRibMapDataGenerator::RootT>(
      factory,
      counters,
      iters,
      test_data::RoleSelector::GTSW,
      enableHybridStorage);
}

} // namespace facebook::fboss::thrift_cow::test
