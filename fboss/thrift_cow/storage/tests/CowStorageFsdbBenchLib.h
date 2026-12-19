// Copyright (c) Meta Platforms, Inc. and affiliates.

#pragma once

#include <folly/Benchmark.h>

#include "fboss/thrift_cow/storage/tests/TestDataFactory.h"

namespace facebook::fboss::thrift_cow::test {

void fsdb_state_storage(
    folly::UserCounters& counters,
    unsigned iters,
    test_data::RoleSelector selector,
    bool enableHybridStorage);

void fsdb_stats_storage(
    folly::UserCounters& counters,
    unsigned iters,
    test_data::RoleSelector selector,
    bool enableHybridStorage);

// FPF canonicalRib storage benchmark: exercises the compact, best-path-only
// bgpData.canonicalRib() payload sized from numPods x numPrefixesPerPod
// (matching the DNE inject_bgp_prefixes shape) instead of ribMap.
void canonicalRib_storage(
    folly::UserCounters& counters,
    unsigned iters,
    int numPods,
    int numPrefixesPerPod,
    bool enableHybridStorage);

} // namespace facebook::fboss::thrift_cow::test
