// (c) Meta Platforms, Inc. and affiliates. Confidential and proprietary.

#include <folly/Benchmark.h>
#include <gflags/gflags.h>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include <folly/logging/xlog.h>
#include <folly/synchronization/Latch.h>
#include "fboss/agent/gen-cpp2/switch_state_types.h"
#include "fboss/fsdb/benchmarks/FsdbBenchmarkTestHelper.h"
#include "fboss/fsdb/benchmarks/FsdbInternalBench.h"
#include "fboss/fsdb/benchmarks/StateGenerator.h"
#include "fboss/fsdb/client/FsdbPatchSubscriber.h"
#include "fboss/fsdb/if/gen-cpp2/fsdb_oper_types.h"

DEFINE_int32(n_switchIDs, 1, "number of NPUs in a device");
// 43 sys ports per device. So to achieve 30k scale, we need ~700 devices
// https://fburl.com/gdoc/o8oq59ab
DEFINE_int32(n_cluster_size, 700, "number of Devices in a cluster");
DEFINE_int32(n_system_ports, 43, "number of System Ports per device");
DEFINE_int32(n_sysports_to_add, 10, "number of System Ports to add per update");
DEFINE_int32(
    n_neighbor_tables,
    10,
    "number of Neighbor Tables to update per device");

namespace facebook::fboss::fsdb::test {

using switchStateUpdateFn = std::function<void(state::SwitchState*, int32_t)>;

BENCHMARK(FsdbPublishSysPortsAndRIFs) {
  folly::BenchmarkSuspender suspender;

  // setup FsdbTestServer
  FsdbBenchmarkTestHelper helper;
  helper.setup();

  // start publisher and publish initial empty stats
  helper.startPublisher(false /* stats*/);

  auto state = std::make_shared<state::SwitchState>();
  helper.publishStatePatch(*state, 1);

  StateGenerator::fillSwitchState(
      state.get(), FLAGS_n_switchIDs, FLAGS_n_system_ports);

  helper.waitForPublisherConnected();

  // benchmark time taken for publisher to be able to publish 1 state update
  suspender.dismiss();

  helper.publishStatePatch(*state, 2);

  // wait for server to process all the updates
  while (true) {
    auto md = helper.getPublisherRootMetadata(false);
    if (md->operMetadata.lastConfirmedAt().value() == 2) {
      break;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }

  suspender.rehire();

  helper.TearDown();
}

BENCHMARK(FsdbSubscribeSysPortsAndRIFs) {
  InternalBenchLogGuard logGuard;
  const int numPeerDevices =
      FLAGS_n_cluster_size - 1; // publish to cluster size - 1 devices
  constexpr int64_t kMeasuredStamp = 2;
  folly::Latch updateReceived(numPeerDevices);
  std::vector<std::atomic_bool> updateCounted(numPeerDevices);

  folly::BenchmarkSuspender suspender;

  // setup FsdbTestServer
  FsdbBenchmarkTestHelper helper;
  helper.setup(numPeerDevices);

  // start publisher and publish initial empty stats
  helper.startPublisher(false /* stats*/);

  auto state = std::make_shared<state::SwitchState>();
  helper.publishStatePatch(*state, 1);
  if (!helper.tryWaitForPublisherConnected(kBenchWaitTimeout)) {
    XLOG(FATAL) << "FsdbSubscribeSysPortsAndRIFs: timed out waiting for the "
                << "publisher to connect";
  }

  StateGenerator::fillSwitchState(
      state.get(), FLAGS_n_switchIDs, FLAGS_n_system_ports);

  std::vector<std::thread> threads;
  // Spawn numPeerDevices subscribers
  for (int i = 0; i < numPeerDevices; i++) {
    threads.emplace_back([&, i] {
      fsdb::FsdbPatchSubscriber::FsdbOperPatchUpdateCb subscriptionCb =
          [&, i](SubscriberChunk&& patch) {
            for (const auto& [key, patches] : *patch.patchGroups()) {
              if (patches[0].metadata()->lastConfirmedAt().value() ==
                      kMeasuredStamp &&
                  !updateCounted[i].exchange(true)) {
                updateReceived.count_down();
              }
            }
          };
      helper.addStatePatchSubscription(subscriptionCb, i);
    });
  }

  // The empty stamp-1 state yields no initial-sync chunk, so wait for the
  // server to register every subscriber instead.
  auto numRegistered = [&helper]() {
    size_t count = 0;
    for (const auto& [key, subs] :
         helper.testServer().getActiveSubscriptions()) {
      count += subs.size();
    }
    return count;
  };
  const auto deadline = std::chrono::steady_clock::now() + kBenchWaitTimeout;
  while (numRegistered() < static_cast<size_t>(numPeerDevices)) {
    if (std::chrono::steady_clock::now() > deadline) {
      XLOG(FATAL) << "FsdbSubscribeSysPortsAndRIFs: timed out waiting for "
                  << "the server to register every subscriber";
    }
    // The test server has no registration callback to wait on.
    // NOLINTNEXTLINE(facebook-hte-BadCall-sleep_for)
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
  }

  // benchmark test: publish state and wait for N subscribers to receive it
  suspender.dismiss();

  helper.publishStatePatch(*state, kMeasuredStamp);

  if (!updateReceived.try_wait_for(kBenchWaitTimeout)) {
    XLOG(FATAL) << "FsdbSubscribeSysPortsAndRIFs: timed out waiting for "
                << "subscribers to receive the update";
  }
  suspender.rehire();

  for (auto& thread : threads) {
    thread.join();
  }
  for (int i = 0; i < numPeerDevices; i++) {
    helper.removeSubscription(false, i);
  }
  helper.TearDown();
}

void subscriberUpdateHelper(
    std::string_view benchName,
    const switchStateUpdateFn& updateFn,
    int32_t numUpdates) {
  const int numPeerDevices =
      FLAGS_n_cluster_size - 1; // publish to cluster size - 1 devices
  folly::Latch subscriptionComplete(numPeerDevices);
  folly::Latch updateReceived(numPeerDevices);
  std::vector<std::atomic_bool> syncCounted(numPeerDevices);
  std::vector<std::atomic_bool> updateCounted(numPeerDevices);

  folly::BenchmarkSuspender suspender;

  // setup FsdbTestServer
  FsdbBenchmarkTestHelper helper;
  helper.setup(numPeerDevices);

  // start publisher and publish initial empty stats
  helper.startPublisher(false /* stats*/);

  auto state = std::make_shared<state::SwitchState>();
  helper.publishStatePatch(*state, 1);
  if (!helper.tryWaitForPublisherConnected(kBenchWaitTimeout)) {
    XLOG(FATAL) << benchName << ": timed out waiting for the publisher to "
                << "connect";
  }

  std::vector<std::thread> threads;
  // Spawn numPeerDevices subscribers
  for (int i = 0; i < numPeerDevices; i++) {
    threads.emplace_back([&, i] {
      fsdb::FsdbPatchSubscriber::FsdbOperPatchUpdateCb subscriptionCb =
          [&, i](SubscriberChunk&& patch) {
            for (const auto& [key, patches] : *patch.patchGroups()) {
              auto timestampVal =
                  patches[0].metadata()->lastConfirmedAt().value();
              if (timestampVal == 3) {
                if (!updateCounted[i].exchange(true)) {
                  updateReceived.count_down();
                }
              } else if (timestampVal == 2) {
                if (!syncCounted[i].exchange(true)) {
                  subscriptionComplete.count_down();
                }
              }
            }
          };
      helper.addStatePatchSubscription(subscriptionCb, i);
    });
  }

  StateGenerator::fillSwitchState(
      state.get(), FLAGS_n_switchIDs, FLAGS_n_system_ports);
  helper.publishStatePatch(*state, 2);
  // wait for all subscribers to be connected and received initial sync
  if (!subscriptionComplete.try_wait_for(kBenchWaitTimeout)) {
    XLOG(FATAL) << benchName << ": timed out waiting for subscribers to "
                << "receive the initial sync";
  }

  //  Add new sys ports to the switch state
  updateFn(state.get(), numUpdates);

  // benchmark test: update state and wait for N subscribers to receive it
  suspender.dismiss();
  helper.publishStatePatch(*state, 3);

  if (!updateReceived.try_wait_for(kBenchWaitTimeout)) {
    XLOG(FATAL) << benchName << ": timed out waiting for subscribers to "
                << "receive the update";
  }
  suspender.rehire();

  for (auto& thread : threads) {
    thread.join();
  }
  for (int i = 0; i < numPeerDevices; i++) {
    helper.removeSubscription(false, i);
  }
  helper.TearDown();
}

BENCHMARK(FsdbUpdateSysPortsAndRIFs) {
  InternalBenchLogGuard logGuard;
  auto sysPortUpdateFn = [](state::SwitchState* state, int32_t numUpdates) {
    StateGenerator::updateSysPorts(state, numUpdates);
  };
  subscriberUpdateHelper(
      "FsdbUpdateSysPortsAndRIFs", sysPortUpdateFn, FLAGS_n_sysports_to_add);
}

BENCHMARK(FsdbUpdateNeighborTable) {
  auto neighborTableUpdateFn = [](state::SwitchState* state,
                                  int32_t numUpdates) {
    StateGenerator::updateNeighborTables(state, numUpdates);
  };
  subscriberUpdateHelper(
      "FsdbUpdateNeighborTable",
      neighborTableUpdateFn,
      FLAGS_n_neighbor_tables);
}
} // namespace facebook::fboss::fsdb::test
