// (c) Meta Platforms, Inc. and affiliates. Confidential and proprietary.

#include <folly/Benchmark.h>
#include <gflags/gflags.h>

#include <atomic>

#include <folly/logging/xlog.h>
#include <folly/synchronization/Baton.h>
#include "fboss/fsdb/benchmarks/FsdbBenchmarkTestHelper.h"
#include "fboss/fsdb/benchmarks/FsdbInternalBench.h"
#include "fboss/fsdb/benchmarks/StateGenerator.h"

DEFINE_int32(n_sysports, 16000, "number of SysPorts");
DEFINE_int32(n_voqs_per_sysport, 4, "number of VOQs per SysPort");
DEFINE_int32(n_publish_iters, 1000, "number of iterations for stats publish");
DEFINE_int32(
    n_pubsub_iters,
    100,
    "number of iterations for stats publish and serve");

namespace facebook::fboss::fsdb::test {

BENCHMARK(FsdbPublishVoqStats) {
  auto n_iterations = FLAGS_n_publish_iters;

  folly::BenchmarkSuspender suspender;

  // setup FsdbTestServer
  FsdbBenchmarkTestHelper helper;
  helper.setup();

  // start publisher and publish initial empty stats
  helper.startPublisher();

  auto stats = std::make_shared<AgentStats>();
  helper.publishPath(*stats, 0);

  StateGenerator::fillVoqStats(
      stats.get(), FLAGS_n_sysports, FLAGS_n_voqs_per_sysport);

  helper.waitForPublisherConnected();

  // benchmark test: publish N iterations of stats
  suspender.dismiss();

  for (int round = 0; round < n_iterations; round++) {
    StateGenerator::updateVoqStats(stats.get());
    helper.publishPath(*stats, round + 1);
  }

  // wait for server to process all the updates
  while (true) {
    auto md = helper.getPublisherRootMetadata(true);
    if (*apache::thrift::get_pointer(md->operMetadata.lastConfirmedAt()) ==
        n_iterations) {
      break;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }

  suspender.rehire();

  helper.TearDown();
}

BENCHMARK(FsdbSubscribeVoqStats) {
  InternalBenchLogGuard logGuard;
  auto n_iterations = FLAGS_n_pubsub_iters;

  folly::BenchmarkSuspender suspender;

  // setup FsdbTestServer
  FsdbBenchmarkTestHelper helper;
  helper.setup();

  // start publisher and publish initial empty stats
  helper.startPublisher();

  auto stats = std::make_shared<AgentStats>();
  helper.publishPath(*stats, 0);
  if (!helper.tryWaitForPublisherConnected(kBenchWaitTimeout)) {
    XLOG(FATAL) << "FsdbSubscribeVoqStats: timed out waiting for the "
                << "publisher to connect";
  }

  // setup subscription and signal when the expected publish is received
  folly::Baton<> updateReceived;
  // Stamp the current round waits for; consumed (set to -1) on first receipt.
  std::atomic<int64_t> expectedStamp{-1};

  fsdb::FsdbStateSubscriber::FsdbOperStateUpdateCb subscriptionCb =
      [&](fsdb::OperState&& operState) {
        if (!operState.metadata().has_value()) {
          return;
        }
        int64_t stamp = operState.metadata()->lastConfirmedAt().value_or(-1);
        if (stamp >= 0 && expectedStamp.compare_exchange_strong(stamp, -1)) {
          updateReceived.post();
        }
      };
  helper.addSubscription(subscriptionCb);

  // complete initial sync of full stats before starting benchmark loop
  StateGenerator::fillVoqStats(
      stats.get(), FLAGS_n_sysports, FLAGS_n_voqs_per_sysport);
  uint64_t lastPublishedStamp = 0;
  expectedStamp = ++lastPublishedStamp;
  helper.publishPath(*stats, lastPublishedStamp);

  if (!updateReceived.try_wait_for(kBenchWaitTimeout)) {
    XLOG(FATAL) << "FsdbSubscribeVoqStats: timed out waiting for the "
                << "initial sync";
  }
  updateReceived.reset();

  // start benchmark for incremental publish and subscription serve
  suspender.dismiss();

  for (int round = 0; round < n_iterations; round++) {
    StateGenerator::updateVoqStats(stats.get());
    expectedStamp = ++lastPublishedStamp;
    helper.publishPath(*stats, lastPublishedStamp);
    if (!updateReceived.try_wait_for(kBenchWaitTimeout)) {
      XLOG(FATAL) << "FsdbSubscribeVoqStats: timed out waiting for the "
                  << "update in round " << round;
    }
    updateReceived.reset();
  }

  suspender.rehire();

  helper.removeSubscription();
  helper.TearDown();
}

} // namespace facebook::fboss::fsdb::test
