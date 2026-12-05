// Copyright (c) Meta Platforms, Inc. and affiliates.

#include "fboss/fsdb/client/FsdbSyncManager.h"

#include <folly/ScopeGuard.h>
#include <folly/synchronization/Baton.h>
#include <gtest/gtest.h>

#include <chrono>
#include <cstdlib>
#include <future>
#include <thread>

#include "fboss/fsdb/client/FsdbDeltaPublisher.h"
#include "fboss/fsdb/client/FsdbStreamClient.h"
#include "fboss/fsdb/common/Flags.h"
#include "fboss/fsdb/if/FsdbModel.h" // NOLINT(misc-include-cleaner)
#include "fboss/fsdb/tests/utils/FsdbTestServer.h"
#include "fboss/lib/CommonUtils.h"

namespace facebook::fboss::fsdb::test {

namespace {
using SyncManager = FsdbSyncManager<AgentData>;
using CowState = SyncManager::CowState;
const std::string kPublishRoot{"agent"};
} // namespace

// stop() must return even if the publisher connects while stop() is waiting
// to run.
TEST(FsdbSyncManagerTest, stopWhilePublisherConnects) {
  const auto savedPort = FLAGS_fsdbPort;
  const auto savedPublishState = FLAGS_publish_state_to_fsdb;
  SCOPE_EXIT {
    FLAGS_fsdbPort = savedPort;
    FLAGS_publish_state_to_fsdb = savedPublishState;
  };
  FLAGS_publish_state_to_fsdb = true;

  // Use a free port with no server on it yet, so the publisher keeps retrying
  // until we start one.
  uint16_t port{0};
  {
    FsdbTestServer probe;
    port = probe.getFsdbPort();
  }
  FLAGS_fsdbPort = port;

  auto syncer = std::make_unique<SyncManager>(
      "fsdb_sync_manager_test",
      std::vector<std::string>{kPublishRoot},
      false /* isStats */,
      PubSubType::DELTA);
  syncer->start();

  // Block the storage thread so that stop() has to wait behind this update.
  folly::Baton<> evbHeld;
  folly::Baton<> releaseEvb;
  syncer->updateState(
      [&](const std::shared_ptr<CowState>&) -> std::shared_ptr<CowState> {
        evbHeld.post();
        releaseEvb.wait();
        return nullptr;
      });
  evbHeld.wait();

  std::promise<void> stopped;
  auto stoppedFuture = stopped.get_future();
  std::thread stopper([&] {
    syncer->stop();
    stopped.set_value();
  });
  // Give stop() time to queue up behind the blocked update.
  std::this_thread::sleep_for(std::chrono::milliseconds(200));

  // Start the server and wait for the publisher to report CONNECTED.
  auto server = std::make_unique<FsdbTestServer>(port);
  auto* publisher = syncer->pubSubMgr()->getDeltaPublisher();
  bool connected = false;
  for (int i = 0; i < 300 && !connected; ++i) {
    connected = publisher->getState() == FsdbStreamClient::State::CONNECTED;
    if (!connected) {
      std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
  }
  // Unblock the storage thread on every path so the test can finish.
  releaseEvb.post();
  EXPECT_TRUE(connected) << "Publisher never connected, so the test is invalid";

  if (stoppedFuture.wait_for(std::chrono::seconds(30)) !=
      std::future_status::ready) {
    ADD_FAILURE() << "FsdbSyncManager::stop() did not return";
    // stop() is stuck, so cleaning up would hang too. Exit now.
    std::_Exit(1);
  }
  stopper.join();
  syncer.reset();
  WITH_RETRIES({
    EXPECT_EVENTUALLY_FALSE(
        server->getPublisherRootMetadata(kPublishRoot, false).has_value());
  });
}

} // namespace facebook::fboss::fsdb::test
