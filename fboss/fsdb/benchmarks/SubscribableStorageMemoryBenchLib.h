// Copyright (c) Meta Platforms, Inc. and affiliates.

#pragma once

#include <cstddef>

#include <folly/Benchmark.h>

#include <fboss/thrift_cow/storage/tests/TestDataFactory.h>

namespace facebook::fboss::fsdb::test {

// Memory footprint of a stats storage built for `role` with `numSubscribers`
// subscribers spread over the buckets of the scenario. Samples
// `FLAGS_bm_memory_iters` times.
void fsdb_stats_storage(
    folly::UserCounters& counters,
    unsigned /* iters */,
    bool enableTick,
    size_t fastBuckets,
    test_data::RoleSelector role,
    int numSubscribers);

// Peak allocation while serving every occupied bucket of the same scenario.
void fsdb_serve_peak(
    folly::UserCounters& counters,
    unsigned /* iters */,
    bool enableTick,
    size_t fastBuckets,
    test_data::RoleSelector role,
    int numSubscribers);

} // namespace facebook::fboss::fsdb::test
