// (c) Meta Platforms, Inc. and affiliates. Confidential and proprietary.

#pragma once

#include <chrono>

#include <folly/executors/IOThreadPoolExecutor.h>
#include <folly/synchronization/Baton.h>

#include <gflags/gflags.h>
#include "fboss/fsdb/client/FsdbPubSubManager.h"
#include "fboss/fsdb/tests/utils/FsdbTestServer.h"

DECLARE_string(write_agent_config_marker_for_fsdb);
namespace facebook::fboss::fsdb::test {

// Upper bound for a benchmark wait; expiry fails the run.
constexpr std::chrono::seconds kBenchWaitTimeout{300};

class FsdbBenchmarkTestHelper {
 public:
  void setup(
      int32_t numSubscriptions = 1,
      bool startFsdbTestServer = true,
      std::optional<std::string> serviceFileName = std::nullopt,
      // Override the FsdbTestServer state serve interval (lowers the
      // serve-cycle latency floor for latency-sensitive benchmarks); default
      // when unset.
      std::optional<uint32_t> stateServeIntervalMs = std::nullopt);

  void publishPath(const AgentStats& stats, uint64_t stamp);
  void publishStatePatch(const state::SwitchState& state, uint64_t stamp);
  void startPublisher(bool stats = true);
  void stopPublisher(bool gr = false);
  void TearDown(bool stopFsdbTestServer = true);
  void waitForPublisherConnected();
  // Returns false if the publisher does not connect within timeout.
  bool tryWaitForPublisherConnected(std::chrono::milliseconds timeout) {
    return publisherConnected_.try_wait_for(timeout);
  }
  bool isPublisherConnected() {
    return readyForPublishing_.load();
  }
  std::optional<fboss::fsdb::FsdbOperTreeMetadata> getPublisherRootMetadata(
      bool isStats);
  fsdb::test::FsdbTestServer& testServer() {
    return *fsdbTestServer_;
  }
  void addSubscription(
      const fsdb::FsdbStateSubscriber::FsdbOperStateUpdateCb& stateUpdateCb);
  void addStatePatchSubscription(
      const fsdb::FsdbPatchSubscriber::FsdbOperPatchUpdateCb& stateUpdateCb,
      int32_t subscriberID);
  void removeSubscription(bool stats = true, int32_t subscriberID = 0);
  bool isSubscriptionConnected(int32_t subscriberID = 0);
  void waitForAllSubscribersConnected(int32_t numSubscribers = 1);
  std::optional<std::string> serviceFileName_;

 private:
  std::vector<std::string> getAgentStatsPath();

  std::unique_ptr<fsdb::test::FsdbTestServer> fsdbTestServer_;
  // Shared, bounded IO thread pools used by every FsdbPubSubManager so the
  // client thread count does not grow linearly with the number of subscribers.
  // Each pool backs two of the four manager EventBase roles.
  std::shared_ptr<folly::IOThreadPoolExecutor> ioPoolA_;
  std::shared_ptr<folly::IOThreadPoolExecutor> ioPoolB_;
  // Dedicated pool for the sole publisher (manager 0) so its publish path is
  // not co-scheduled with subscriber work.
  std::shared_ptr<folly::IOThreadPoolExecutor> publisherPool_;
  std::vector<std::unique_ptr<fsdb::FsdbPubSubManager>> pubsubMgrs_;
  folly::Baton<> publisherConnected_;
  std::atomic_bool readyForPublishing_ = false;
  std::vector<std::atomic_bool> subscriptionConnected_;
};

} // namespace facebook::fboss::fsdb::test
