// Copyright (c) Meta Platforms, Inc. and affiliates.

#pragma once

#include <cstdint>

#include <folly/Benchmark.h>
#include <gflags/gflags.h>

#include "fboss/fsdb/tests/gen-cpp2/thriftpath_test_types.h"

DECLARE_int32(bm_subbench_memory_iters);

namespace facebook::fboss::fsdb::test {

void bm_serve_update_state(
    uint32_t /* unused */,
    uint32_t numPatchSubs,
    uint32_t numPathSubs,
    uint32_t numDeltaSubs);

// FPF canonicalRib pub/sub memory: measures fanout of the compact,
// best-path-only bgpData.canonicalRib() payload (numPods x numPrefixesPerPod
// entries) that HostReachTracker subscribes to, instead of ribMap.
void bm_canonicalrib_pubsub_mem(
    folly::UserCounters& counters,
    unsigned /* iters */,
    int numPods,
    int numPrefixesPerPod,
    int num_subscribers);

TestStruct makeWideMapStruct(int numKeys);

// Serve benchmark for a single wildcard PATCH extended subscription over a wide
// map. Reports numPathStores and resolved-subscription counts so the eager
// (flag OFF) vs dynamic (flag ON) variants can be compared directly: dynamic
// resolution should keep both counts flat regardless of the number of matching
// keys.
void bm_serve_wildcard_patch(
    folly::UserCounters& counters,
    unsigned iters,
    int numKeys,
    bool dynamicEnabled);

} // namespace facebook::fboss::fsdb::test
