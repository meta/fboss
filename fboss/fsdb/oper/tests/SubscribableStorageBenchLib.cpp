// Copyright (c) Meta Platforms, Inc. and affiliates.

#include "fboss/fsdb/oper/tests/SubscribableStorageBenchLib.h"

#include <chrono>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <tuple>
#include <utility>

#include <fmt/format.h>
#include <folly/coro/AsyncScope.h>
#include <folly/coro/BlockingWait.h>
#include <folly/coro/Task.h>
#include <folly/executors/CPUThreadPoolExecutor.h>

#include "fboss/fsdb/if/gen-cpp2/fsdb_common_types.h"
#include "fboss/fsdb/oper/ExtendedPathBuilder.h"
#include "fboss/fsdb/oper/SubscriptionCommon.h"
#include "fboss/fsdb/oper/SubscriptionPathStore.h"
#include "fboss/fsdb/oper/tests/SubscribableStorageBenchHelper.h"
#include "fboss/fsdb/oper/tests/TestHelpers.h"
#include "fboss/fsdb/tests/gen-cpp2-thriftpath/thriftpath_test.h" // @manual=//fboss/fsdb/tests:thriftpath_test_thrift-cpp2-thriftpath
#include "fboss/thrift_cow/storage/tests/TestDataFactory.h"

DEFINE_int32(
    bm_subbench_memory_iters,
    3,
    "Memory measurement iterations for subscribable storage memory benchmarks.");

namespace {
constexpr auto kNumIncrementalUpdates = 10;
} // namespace

namespace facebook::fboss::fsdb::test {

void bm_serve_update_state(
    uint32_t /* unused */,
    uint32_t numPatchSubs,
    uint32_t numPathSubs,
    uint32_t numDeltaSubs) {
  folly::BenchmarkSuspender suspender;

  test_data::TestDataFactory dataGen(test_data::RoleSelector::MaxScale);
  StorageBenchmarkHelper<> helper(
      dataGen,
      StorageBenchmarkHelper<>::Params().setNumUpdates(kNumIncrementalUpdates));
  helper.startStorage();

  folly::coro::AsyncScope asyncScope;
  auto numThreads = numPatchSubs + numPathSubs + numDeltaSubs;
  int nExpectedValues = kNumIncrementalUpdates + 1;
  auto executor = std::make_unique<folly::CPUThreadPoolExecutor>(numThreads);

  folly::Baton<> updateReceived;

  std::optional<std::function<void()>> updateReceivedCb = [&]() {
    updateReceived.post();
  };

  std::map<int, SubscriptionIdentifier> subIds;
  int nSubs = 0;

  for (int i = 0; i < numPatchSubs; i++) {
    subIds.emplace(nSubs, SubscriberId(fmt::format("patch_sub_{}", i)));
    asyncScope.add(co_withExecutor(
        executor.get(),
        helper.addPatchSubscription(
            std::move(subIds.at(nSubs)), nExpectedValues, updateReceivedCb)));
    nSubs++;
    updateReceivedCb = std::nullopt;
  }

  for (int i = 0; i < numPathSubs; i++) {
    subIds.emplace(nSubs, SubscriberId(fmt::format("path_sub_{}", i)));
    asyncScope.add(co_withExecutor(
        executor.get(),
        helper.addPathSubscription(
            std::move(subIds.at(nSubs)), nExpectedValues, updateReceivedCb)));
    nSubs++;
    updateReceivedCb = std::nullopt;
  }

  for (int i = 0; i < numDeltaSubs; i++) {
    subIds.emplace(nSubs, SubscriberId(fmt::format("delta_sub_{}", i)));
    asyncScope.add(co_withExecutor(
        executor.get(),
        helper.addDeltaSubscription(
            std::move(subIds.at(nSubs)), nExpectedValues, updateReceivedCb)));
    nSubs++;
    updateReceivedCb = std::nullopt;
  }

  // wait for initial sync to complete
  updateReceived.wait();
  updateReceived.reset();

  suspender.dismiss();

  for (int version = 1; version <= kNumIncrementalUpdates; version++) {
    helper.setStorageData(version);
    updateReceived.wait();
    updateReceived.reset();
  }

  folly::coro::blockingWait(asyncScope.joinAsync());

  suspender.rehire();
}

void bm_canonicalrib_pubsub_mem(
    folly::UserCounters& counters,
    unsigned /* iters */,
    int numPods,
    int numPrefixesPerPod,
    int num_subscribers) {
  auto scale = test_data::BgpRibMapDataGenerator::makeGtswScale(
      /*isFPF=*/true, numPods, numPrefixesPerPod);
  test_data::BgpRibMapDataGenerator gen(test_data::RoleSelector::GTSW, scale);
  auto subscribeFunc = [&](auto& storage, SubscriptionIdentifier&& subId) {
    auto extPath = ext_path_builder::raw("bgp")
                       .raw("canonicalRib")
                       .raw("rib_entries")
                       .any()
                       .raw("best_path")
                       .get();
    return storage.subscribe_patch_extended(
        std::move(subId), {{0, std::move(extPath)}});
  };
  StorageBenchmarkHelper<test_data::BgpRibMapDataGenerator::RootT>::
      reportPubSubMemStats(
          counters,
          gen,
          num_subscribers,
          FLAGS_bm_subbench_memory_iters,
          subscribeFunc);
}

TestStruct makeWideMapStruct(int numKeys) {
  auto s = initializeTestStruct();
  for (int i = 0; i < numKeys; ++i) {
    s.mapOfStringToI32()[fmt::format("key{}", i)] = i;
  }
  return s;
}

namespace {
using SynchronousServeCowStorage = SynchronousServeStorage<TestStruct>;
} // namespace

void bm_serve_wildcard_patch(
    folly::UserCounters& counters,
    unsigned iters,
    int numKeys,
    bool dynamicEnabled) {
  folly::BenchmarkSuspender suspender;
  gflags::FlagSaver flagSaver;
  FLAGS_dynamicWildcardPatchResolution = dynamicEnabled;

  auto storage = SynchronousServeCowStorage(
      makeWideMapStruct(numKeys), detail::makeBenchStorageParams());

  auto path = ext_path_builder::raw("mapOfStringToI32").regex("key.*").get();
  auto reader = storage.subscribe_patch_extended(
      SubscriptionIdentifier(SubscriberId("wildcard_patch_bench")),
      {{0, path}});
  // Initial sync cycle covering all matching keys, drained but not measured.
  storage.serveOnce();
  auto generator = std::move(reader.generator_);
  folly::coro::blockingWait(generator.next());

  // Time only the serve cycle. The mutation and the drain stay outside the
  // measured region; the drain must happen every iteration or the subscription
  // queue fills and the subscription is pruned mid-benchmark.
  thriftpath::RootThriftPath<TestStruct> root;
  std::chrono::nanoseconds serveTime{0};
  for (unsigned i = 0; i < iters; ++i) {
    storage.set(root.mapOfStringToI32()["key0"], numKeys + i + 1);
    const auto start = std::chrono::steady_clock::now();
    suspender.dismiss();
    storage.serveOnce();
    suspender.rehire();
    serveTime += std::chrono::steady_clock::now() - start;
    folly::coro::blockingWait(generator.next());
  }

  counters["serve_ns_per_iter"] = folly::UserMetric(
      static_cast<double>(serveTime.count()) / static_cast<double>(iters));
  counters["numPathStores"] =
      folly::UserMetric(static_cast<double>(storage.numPathStores()));
  counters["numResolvedSubs"] =
      folly::UserMetric(static_cast<double>(storage.numSubscriptions()));
}

} // namespace facebook::fboss::fsdb::test
