// (c) Meta Platforms, Inc. and affiliates. Confidential and proprietary.

#include <fb303/ServiceData.h>
#include <fb303/ThreadCachedServiceData.h>
#include <folly/ScopeGuard.h>
#include <folly/Synchronized.h>
#include <folly/coro/AsyncGenerator.h>
#include <folly/coro/Baton.h>
#include <folly/coro/BlockingWait.h>
#include <folly/coro/Task.h>
#include <folly/logging/LogCategory.h>
#include <folly/logging/LogHandler.h>
#include <folly/logging/LogHandlerConfig.h>
#include <folly/logging/LogMessage.h>
#include <folly/logging/LoggerDB.h>
#include <gflags/gflags.h>
#include <gtest/gtest.h>
#include <algorithm>
#include <latch>
#include <optional>
#include <string_view>
#include <thread>

#include "fboss/fsdb/common/Utils.h"
#include "fboss/fsdb/if/gen-cpp2/fsdb_common_constants.h"
#include "fboss/fsdb/tests/client/FsdbTestClients.h"
#include "fboss/fsdb/tests/utils/FsdbTestServer.h"
#include "fboss/lib/CommonUtils.h"
#include "fboss/lib/thrift_service_client/ThriftServiceClient.h"

namespace facebook::fboss::fsdb::test {

// Collects log message text from every thread.
class LogCollector : public folly::LogHandler {
 public:
  void handleMessage(
      const folly::LogMessage& message,
      const folly::LogCategory* /* handlerCategory */) override {
    messages_.wlock()->push_back(message.getMessage());
  }
  void flush() override {}
  folly::LogHandlerConfig getConfig() const override {
    return folly::LogHandlerConfig{"test"};
  }

  std::vector<std::string> find(const std::string& needle) const {
    std::vector<std::string> found;
    for (const auto& msg : messages_.copy()) {
      if (msg.find(needle) != std::string::npos) {
        found.push_back(msg);
      }
    }
    return found;
  }

 private:
  folly::Synchronized<std::vector<std::string>> messages_;
};

// Captures INFO and higher log messages process wide while in scope.
class ScopedLogCapture {
 public:
  ScopedLogCapture()
      : root_(folly::LoggerDB::get().getCategory("")),
        savedLevel_(root_->getLevel()),
        savedHandlers_(root_->getHandlers()) {
    root_->setLevel(folly::LogLevel::INFO);
    root_->addHandler(collector_);
  }
  ~ScopedLogCapture() {
    root_->replaceHandlers(savedHandlers_);
    root_->setLevel(savedLevel_);
  }
  ScopedLogCapture(const ScopedLogCapture&) = delete;
  ScopedLogCapture& operator=(const ScopedLogCapture&) = delete;

  std::vector<std::string> find(const std::string& needle) const {
    return collector_->find(needle);
  }

 private:
  folly::LogCategory* root_;
  folly::LogLevel savedLevel_;
  std::vector<std::shared_ptr<folly::LogHandler>> savedHandlers_;
  std::shared_ptr<LogCollector> collector_{std::make_shared<LogCollector>()};
};

// Holds a state delta publisher stream open, publishing only the optional
// first delta, until done is posted.
folly::coro::AsyncGenerator<OperDelta&&> idlePublisherStream(
    folly::coro::Baton& done,
    std::optional<OperDelta> firstDelta) {
  if (firstDelta) {
    co_yield std::move(*firstDelta);
  }
  co_await done;
}

folly::coro::movable_task<void> publishStateDeltaUntil(
    std::shared_ptr<apache::thrift::Client<FsdbService>> client,
    OperPubRequest request,
    folly::coro::Baton& done,
    std::optional<OperDelta> firstDelta = std::nullopt) {
  auto pub = co_await client->co_publishOperStateDelta(request);
  [[maybe_unused]] auto finalResponse =
      co_await pub.sink.sink(idlePublisherStream(done, std::move(firstDelta)));
}

// Publishes first, then second once publishSecond is posted, then holds the
// stream open until done is posted.
folly::coro::AsyncGenerator<OperDelta&&> twoDeltaPublisherStream(
    folly::coro::Baton& publishSecond,
    folly::coro::Baton& done,
    OperDelta first,
    OperDelta second) {
  co_yield std::move(first);
  co_await publishSecond;
  co_yield std::move(second);
  co_await done;
}

folly::coro::movable_task<void> publishTwoStateDeltas(
    std::shared_ptr<apache::thrift::Client<FsdbService>> client,
    OperPubRequest request,
    folly::coro::Baton& publishSecond,
    folly::coro::Baton& done,
    OperDelta first,
    OperDelta second) {
  auto pub = co_await client->co_publishOperStateDelta(request);
  [[maybe_unused]] auto finalResponse =
      co_await pub.sink.sink(twoDeltaPublisherStream(
          publishSecond, done, std::move(first), std::move(second)));
}

// Whether s is well-formed UTF-8 (lead and continuation bytes only).
bool isValidUtf8(std::string_view s) {
  size_t i = 0;
  while (i < s.size()) {
    auto c = static_cast<unsigned char>(s[i]);
    size_t len = c < 0x80  ? 1
        : (c >> 5) == 0x6  ? 2
        : (c >> 4) == 0xE  ? 3
        : (c >> 3) == 0x1E ? 4
                           : 0;
    if (len == 0 || i + len > s.size()) {
      return false;
    }
    for (size_t j = 1; j < len; ++j) {
      if ((static_cast<unsigned char>(s[i + j]) & 0xC0) != 0x80) {
        return false;
      }
    }
    i += len;
  }
  return true;
}

class ServiceHandlerTest : public ::testing::Test {
 public:
  void SetUp() override {
    fsdb_ = std::make_unique<FsdbTestServer>();
  }

  void TearDown() override {
    fsdb_.reset();
  }

  std::unique_ptr<apache::thrift::Client<FsdbService>> createClient(
      folly::EventBase* evb) {
    return utils::createFsdbClient(
        utils::ConnectionOptions("::1", getFsdbPort()), evb);
  }

  uint16_t getFsdbPort() const {
    return fsdb_->getFsdbPort();
  }

  OperSubRequest createRequest(const std::string& subId) {
    OperPath operPath;
    operPath.raw() = {"agent"};
    OperSubRequest req;
    req.subscriberId() = subId;
    req.path() = operPath;
    return req;
  }

  SubRequest createPatchRequest(
      const std::string& subId,
      bool forceSubscribe = false) {
    SubRequest req;
    RawOperPath p;
    p.path() = {"agent"};
    req.paths() = {{0, p}};
    req.clientId()->client() = FsdbClient::AGENT;
    req.clientId()->instanceId() = subId;
    req.forceSubscribe() = forceSubscribe;
    return req;
  }

  SubRequest createExtendedPatchRequest(const std::string& subId) {
    OperPathElem elem;
    elem.raw() = "agent";
    ExtendedOperPath path;
    path.path() = {elem};
    SubRequest req;
    req.extPaths() = {{0, path}};
    req.clientId()->client() = FsdbClient::AGENT;
    req.clientId()->instanceId() = subId;
    return req;
  }

  // All-time sum of an fsdb.handler timeseries counter.
  int64_t getHandlerSum(const std::string& name) const {
    fb303::ThreadCachedServiceData::get()->publishStats();
    return fb303::ServiceData::get()->getCounter(
        folly::to<std::string>(
            fsdb_common_constants::kFsdbServiceHandlerNativeStatsPrefix(),
            name,
            ".sum"));
  }

  // Current value of an fsdb.handler counter, 0 before it is first set.
  int64_t getHandlerCounter(const std::string& name) const {
    fb303::ThreadCachedServiceData::get()->publishStats();
    return fb303::ServiceData::get()
        ->getCounterIfExists(
            folly::to<std::string>(
                fsdb_common_constants::kFsdbServiceHandlerNativeStatsPrefix(),
                name))
        .value_or(0);
  }

  std::map<SubscriptionEndReason, int64_t> getSubscriptionEndSums() const {
    std::map<SubscriptionEndReason, int64_t> sums;
    for (size_t i = 0; i < kNumSubscriptionEndReasons; ++i) {
      auto reason = static_cast<SubscriptionEndReason>(i);
      sums[reason] = getHandlerSum(
          folly::to<std::string>(
              "subscription_end.", subscriptionEndReasonToString(reason)));
    }
    return sums;
  }

  void waitForNoActiveSubscriptions() {
    WITH_RETRIES(EXPECT_EVENTUALLY_TRUE(
        fsdb_->serviceHandler().getActiveSubscriptions().empty()));
  }

  std::vector<OperSubscriptionEndInfo> getSubscriptionHistory() {
    folly::EventBase evb;
    auto client = createClient(&evb);
    std::vector<OperSubscriptionEndInfo> ends;
    client->sync_getSubscriptionHistory(ends);
    return ends;
  }

  // Subscribes, waits for the stream to start, then lets the client cancel
  // and waits for the end to register.
  void subscribeAndCancel(const std::string& subId) {
    {
      folly::EventBase evb;
      auto client = createClient(&evb);
      auto sub = client->sync_subscribeState(createPatchRequest(subId));
      WITH_RETRIES({
        auto subs = fsdb_->serviceHandler().getStateStorageSubscriptions();
        EXPECT_EVENTUALLY_TRUE(
            std::any_of(subs.begin(), subs.end(), [&](const auto& info) {
              return *info.subscriberId() == subId;
            }));
      });
    }
    waitForNoActiveSubscriptions();
  }

  std::unique_ptr<FsdbTestServer> fsdb_;
};

TEST_F(ServiceHandlerTest, testSubscriberRemovedOnFailure) {
  // Subscribe with many threads at once to induce trasport level errors
  std::vector<folly::ScopedEventBaseThread> threads(500);
  std::latch latch(threads.size());
  for (int i = 0; i < threads.size(); i++) {
    auto subId = fmt::format("test-sub-{}", i);
    threads[i].getEventBaseKeepAlive()->runInEventBaseThread(
        [this, subId, &latch]() {
          folly::EventBase evb;
          auto isSubscribed = [this, &subId]() {
            auto subscribers = fsdb_->serviceHandler().getActiveSubscriptions();
            for (const auto& it : subscribers) {
              for (const auto& subscription : it.second) {
                if (subscription.subscriberId() == subId) {
                  return true;
                }
              }
            }
            return false;
          };
          try {
            auto client = createClient(&evb);
            auto result =
                client->sync_subscribeOperStatsDelta(createRequest(subId));
            // if we were able to connect, server should have the subscriber
            EXPECT_TRUE(isSubscribed());
          } catch (const std::exception&) {
            // Expect some timeout errors, server should not have registered
            // subscriber
            EXPECT_FALSE(isSubscribed());
          }
          latch.count_down();
        });
  }
  latch.wait();
  // server should still clean up all subscribers
  WITH_RETRIES(EXPECT_EVENTUALLY_EQ(
      fsdb_->serviceHandler().getActiveSubscriptions().size(), 0));
}

TEST_F(ServiceHandlerTest, testSubscriberInfo) {
  folly::EventBase evb;
  auto client = createClient(&evb);
  auto sub1 = client->sync_subscribeOperStatsDelta(createRequest("test-sub-1"));
  SubscriberIdToOperSubscriberInfos subInfos;
  {
    auto client2 = createClient(&evb);
    auto sub2 =
        client2->sync_subscribeOperStatsDelta(createRequest("test-sub-2"));
    // empty sub ids should return both subscribers
    WITH_RETRIES({
      client2->sync_getAllOperSubscriberInfos(subInfos);
      EXPECT_EVENTUALLY_EQ(subInfos.size(), 2);
    });

    client2->sync_getOperSubscriberInfos(
        subInfos, SubscriberIds({"test-sub-1"}));
    EXPECT_EQ(subInfos.size(), 1);
  }

  // subscriber 2 should be gone
  WITH_RETRIES({
    client->sync_getAllOperSubscriberInfos(subInfos);
    EXPECT_EVENTUALLY_EQ(subInfos.size(), 1);
  });
}

// Regression test for `fboss2 show fsdb subscribers` to correctly report
// isStats flag for extended State and Stats subscriptions.
TEST_F(ServiceHandlerTest, extendedSubscriptionIsStatsAttribute) {
  folly::EventBase evb;
  auto client = createClient(&evb);
  auto stateSub = client->sync_subscribeStateExtended(
      createExtendedPatchRequest("ext-state-sub"));
  auto statsSub = client->sync_subscribeStatsExtended(
      createExtendedPatchRequest("ext-stats-sub"));

  SubscriberIdToOperSubscriberInfos subInfos;
  WITH_RETRIES({
    client->sync_getAllOperSubscriberInfos(subInfos);
    EXPECT_EVENTUALLY_EQ(subInfos.size(), 2);
  });

  ASSERT_EQ(subInfos.count("ext-state-sub"), 1);
  ASSERT_EQ(subInfos.at("ext-state-sub").size(), 1);
  const auto& stateInfo = subInfos.at("ext-state-sub").at(0);
  EXPECT_FALSE(*stateInfo.isStats());
  EXPECT_TRUE(stateInfo.extendedPaths().has_value());

  ASSERT_EQ(subInfos.count("ext-stats-sub"), 1);
  ASSERT_EQ(subInfos.at("ext-stats-sub").size(), 1);
  const auto& statsInfo = subInfos.at("ext-stats-sub").at(0);
  EXPECT_TRUE(*statsInfo.isStats());
  EXPECT_TRUE(statsInfo.extendedPaths().has_value());
}

TEST_F(ServiceHandlerTest, subscriberInfoHasPeerAddress) {
  folly::EventBase evb;
  auto client = createClient(&evb);
  auto pathSub =
      client->sync_subscribeOperStatsDelta(createRequest("path-sub"));
  OperPathElem elem;
  elem.raw() = "agent";
  ExtendedOperPath extPath;
  extPath.path() = {elem};
  OperSubRequestExtended extReq;
  extReq.subscriberId() = "ext-path-sub";
  extReq.paths() = {extPath};
  auto extPathSub = client->sync_subscribeOperStatePathExtended(extReq);
  auto patchSub = client->sync_subscribeState(createPatchRequest("patch-sub"));

  SubscriberIdToOperSubscriberInfos subInfos;
  WITH_RETRIES({
    client->sync_getAllOperSubscriberInfos(subInfos);
    EXPECT_EVENTUALLY_EQ(subInfos.size(), 3);
  });
  for (const auto& subId : {"path-sub", "ext-path-sub", "patch-sub"}) {
    ASSERT_EQ(subInfos.count(subId), 1) << subId;
    ASSERT_EQ(subInfos.at(subId).size(), 1) << subId;
    auto peer = subInfos.at(subId).at(0).peerAddress().to_optional();
    ASSERT_TRUE(peer.has_value()) << subId;
    EXPECT_TRUE(peer->starts_with("[::1]:")) << subId << " peer=" << *peer;
  }
}

TEST_F(ServiceHandlerTest, subscribeDup) {
  folly::EventBase evb;
  auto client = createClient(&evb);
  auto sub1 = client->sync_subscribeState(createPatchRequest("test-sub-1"));
  EXPECT_THROW(
      client->sync_subscribeState(createPatchRequest("test-sub-1")),
      fsdb::FsdbException);

  auto sub2 =
      client->sync_subscribeState(createPatchRequest("test-sub-2", true));
  EXPECT_NO_THROW(
      client->sync_subscribeState(createPatchRequest("test-sub-2", true)));
}

TEST_F(ServiceHandlerTest, subscriberDupIdRejectCounted) {
  auto before = getHandlerSum("subscriber_dup_id_rejects");
  auto endsBefore = getSubscriptionEndSums();
  folly::EventBase evb;
  auto client = createClient(&evb);
  auto sub = client->sync_subscribeState(createPatchRequest("dup-sub"));
  EXPECT_THROW(
      client->sync_subscribeState(createPatchRequest("dup-sub")),
      fsdb::FsdbException);
  EXPECT_EQ(getHandlerSum("subscriber_dup_id_rejects"), before + 1);
  auto expectedEnds = endsBefore;
  expectedEnds[SubscriptionEndReason::REJECTED] += 1;
  EXPECT_EQ(getSubscriptionEndSums(), expectedEnds);
}

TEST_F(ServiceHandlerTest, clientCancelEndsSubscriptionClientCancelled) {
  ScopedLogCapture logs;
  auto before = getSubscriptionEndSums();
  {
    folly::EventBase evb;
    auto client = createClient(&evb);
    auto patchSub =
        client->sync_subscribeState(createPatchRequest("cancel-patch"));
    auto deltaSub =
        client->sync_subscribeOperStateDelta(createRequest("cancel-delta"));
    EXPECT_EQ(fsdb_->serviceHandler().getActiveSubscriptions().size(), 2);
    // Both streams register with storage once they start, so the cancel finds
    // them waiting for updates.
    WITH_RETRIES(EXPECT_EVENTUALLY_EQ(
        fsdb_->serviceHandler().getStateStorageSubscriptions().size(), 2));
  }
  waitForNoActiveSubscriptions();

  auto expected = before;
  expected[SubscriptionEndReason::CLIENT_CANCELLED] += 2;
  WITH_RETRIES(EXPECT_EVENTUALLY_EQ(getSubscriptionEndSums(), expected));

  for (const auto* subId : {"cancel-patch", "cancel-delta"}) {
    auto ends =
        logs.find(fmt::format("Subscription complete subscriberId={} ", subId));
    ASSERT_EQ(ends.size(), 1) << subId;
    EXPECT_TRUE(ends[0].ends_with(" reason=client_cancelled")) << ends[0];
    EXPECT_EQ(
        logs.find(fmt::format("Registering subscription {} uid=", subId))
            .size(),
        1)
        << subId;
  }
}

TEST_F(ServiceHandlerTest, publisherGoneEndsSubscriptionPublishersGone) {
  ScopedLogCapture logs;
  auto before = getSubscriptionEndSums();
  OperPubRequest pubReq;
  pubReq.path()->raw() = {"agent"};
  pubReq.publisherId() = "test-publisher";
  folly::coro::Baton stopPublishing;
  std::thread publisher([&]() {
    folly::coro::blockingWait(
        publishStateDeltaUntil(fsdb_->getClient(), pubReq, stopPublishing));
  });
  WITH_RETRIES(EXPECT_EVENTUALLY_EQ(
      fsdb_->serviceHandler().getActivePublishers().size(), 1));

  folly::EventBase evb;
  auto client = createClient(&evb);
  auto sub = client->sync_subscribeOperStateDelta(createRequest("pub-gone"));
  WITH_RETRIES(EXPECT_EVENTUALLY_EQ(
      fsdb_->serviceHandler().getStateStorageSubscriptions().size(), 1));

  // Ending the only publisher closes the subscription server side with
  // ALL_PUBLISHERS_GONE.
  stopPublishing.post();
  publisher.join();
  waitForNoActiveSubscriptions();

  auto expected = before;
  expected[SubscriptionEndReason::PUBLISHERS_GONE] += 1;
  WITH_RETRIES(EXPECT_EVENTUALLY_EQ(getSubscriptionEndSums(), expected));
  auto ends = logs.find("Subscription complete subscriberId=pub-gone ");
  ASSERT_EQ(ends.size(), 1);
  EXPECT_TRUE(
      ends[0].ends_with(
          " reason=publishers_gone errorCode=ALL_PUBLISHERS_GONE"))
      << ends[0];
}

TEST_F(ServiceHandlerTest, subscriptionHistoryHaveReasonPeerAndStats) {
  OperPubRequest pubReq;
  pubReq.path()->raw() = {"agent"};
  pubReq.publisherId() = "test-publisher";
  folly::coro::Baton stopPublishing;
  std::thread publisher([&]() {
    folly::coro::blockingWait(publishStateDeltaUntil(
        fsdb_->getClient(),
        pubReq,
        stopPublishing,
        test::makeDelta(test::makeAgentConfig({{"foo", "bar"}}))));
  });
  {
    folly::EventBase evb;
    auto client = createClient(&evb);
    auto sub = client->sync_subscribeState(createPatchRequest("ends-patch"));
    // Wait for the initial sync to be served so the end carries served stats.
    WITH_RETRIES({
      SubscriberIdToOperSubscriberInfos subInfos;
      client->sync_getAllOperSubscriberInfos(subInfos);
      ASSERT_EVENTUALLY_EQ(subInfos.count("ends-patch"), 1);
      EXPECT_EVENTUALLY_GE(
          subInfos.at("ends-patch").at(0).numUpdatesServed().value_or(0), 1);
    });
  }
  waitForNoActiveSubscriptions();
  stopPublishing.post();
  publisher.join();

  auto ends = getSubscriptionHistory();
  ASSERT_EQ(ends.size(), 1);
  const auto& end = ends[0];
  EXPECT_EQ(*end.endReason(), SubscriptionEndReason::CLIENT_CANCELLED);
  EXPECT_FALSE(end.errorCode().has_value());
  const auto& info = *end.info();
  EXPECT_EQ(*info.subscriberId(), "ends-patch");
  EXPECT_EQ(*info.type(), PubSubType::PATCH);
  EXPECT_TRUE(info.peerAddress().value_or("").starts_with("[::1]:"));
  EXPECT_GE(info.numUpdatesServed().value_or(0), 1);
  EXPECT_TRUE(info.enqueuedDataSize().has_value());
  EXPECT_TRUE(info.servedDataSize().has_value());
  EXPECT_GT(info.lastUpdateWrittenAt().value_or(0), 0);
  EXPECT_GE(*end.endedAt(), info.lastUpdateWrittenAt().value_or(0));
  EXPECT_GE(*end.endedAt(), info.subscribedSince().value_or(0) * 1000);
}

TEST_F(ServiceHandlerTest, subscribeTimelineRecordedAndLoggedOnce) {
  ScopedLogCapture logs;
  OperPubRequest pubReq;
  pubReq.path()->raw() = {"agent"};
  pubReq.publisherId() = "test-publisher";
  folly::coro::Baton publishSecond;
  folly::coro::Baton stopPublishing;
  std::thread publisher([&]() {
    folly::coro::blockingWait(publishTwoStateDeltas(
        fsdb_->getClient(),
        pubReq,
        publishSecond,
        stopPublishing,
        test::makeDelta(test::makeAgentConfig({{"foo", "bar"}})),
        test::makeDelta(test::makeAgentConfig({{"foo", "baz"}}))));
  });
  auto stopPublisher = [&]() {
    if (publisher.joinable()) {
      publishSecond.post();
      stopPublishing.post();
      publisher.join();
    }
  };
  SCOPE_EXIT {
    stopPublisher();
  };
  {
    folly::EventBase evb;
    auto client = createClient(&evb);
    auto sub =
        client->sync_subscribeState(createPatchRequest("timeline-patch"));
    auto getInfo = [&]() {
      SubscriberIdToOperSubscriberInfos subInfos;
      client->sync_getAllOperSubscriberInfos(subInfos);
      return subInfos.count("timeline-patch")
          ? subInfos.at("timeline-patch").at(0)
          : OperSubscriberInfo();
    };
    WITH_RETRIES(
        EXPECT_EVENTUALLY_GE(getInfo().numUpdatesServed().value_or(0), 1));
    // A second write must not log again.
    publishSecond.post();
    OperSubscriberInfo info;
    WITH_RETRIES({
      info = getInfo();
      EXPECT_EVENTUALLY_GE(info.numUpdatesServed().value_or(0), 2);
    });
    ASSERT_TRUE(info.requestReceivedAt().has_value());
    ASSERT_TRUE(info.registeredAt().has_value());
    ASSERT_TRUE(info.firstUpdateWrittenAt().has_value());
    EXPECT_GT(*info.requestReceivedAt(), 0);
    EXPECT_LE(*info.requestReceivedAt(), *info.registeredAt());
    EXPECT_LE(*info.registeredAt(), *info.firstUpdateWrittenAt());
    EXPECT_LE(*info.firstUpdateWrittenAt(), *info.lastUpdateWrittenAt());
  }
  waitForNoActiveSubscriptions();
  stopPublisher();

  auto firstWrites =
      logs.find("Subscription first write subscriberId=timeline-patch ");
  ASSERT_EQ(firstWrites.size(), 1);
  EXPECT_NE(
      firstWrites[0].find(" received_to_registered_ms="), std::string::npos)
      << firstWrites[0];
  EXPECT_NE(firstWrites[0].find(" total_ms="), std::string::npos)
      << firstWrites[0];

  auto ends = getSubscriptionHistory();
  ASSERT_EQ(ends.size(), 1);
  const auto& info = *ends[0].info();
  ASSERT_TRUE(info.requestReceivedAt().has_value());
  ASSERT_TRUE(info.registeredAt().has_value());
  ASSERT_TRUE(info.firstUpdateWrittenAt().has_value());
  EXPECT_LE(*info.requestReceivedAt(), *info.registeredAt());
  EXPECT_LE(*info.registeredAt(), *info.firstUpdateWrittenAt());
  EXPECT_GT(info.initialSyncCompletedAt().value_or(0), 0);
}

TEST_F(ServiceHandlerTest, dupIdRejectKeptInHistoryWithHolder) {
  ScopedLogCapture logs;
  folly::EventBase evb;
  auto client = createClient(&evb);
  auto sub = client->sync_subscribeState(createPatchRequest("dup-holder"));
  auto active = fsdb_->serviceHandler().getActiveSubscriptions();
  ASSERT_EQ(active.size(), 1);
  const auto holder = active.begin()->second.at(0);
  auto numSubscriptions = getHandlerCounter("num_subscriptions");

  EXPECT_THROW(
      client->sync_subscribeState(createPatchRequest("dup-holder")),
      fsdb::FsdbException);

  EXPECT_EQ(getHandlerCounter("num_subscriptions"), numSubscriptions);
  auto warns = logs.find(
      "FSDB rejected subscriber: ID_ALREADY_EXISTS subscriberId=dup-holder ");
  ASSERT_EQ(warns.size(), 1);
  EXPECT_NE(
      warns[0].find(fmt::format(" existingUid={} ", *holder.subscriptionUid())),
      std::string::npos)
      << warns[0];
  EXPECT_NE(
      warns[0].find(fmt::format(" existingPeer={} ", *holder.peerAddress())),
      std::string::npos)
      << warns[0];
  EXPECT_TRUE(
      warns[0].ends_with(
          fmt::format(" existingRegisteredAt={}", *holder.registeredAt())))
      << warns[0];

  auto ends = getSubscriptionHistory();
  ASSERT_EQ(ends.size(), 1);
  const auto& end = ends[0];
  EXPECT_EQ(*end.endReason(), SubscriptionEndReason::REJECTED);
  EXPECT_EQ(end.errorCode().value_or(""), "ID_ALREADY_EXISTS");
  const auto& info = *end.info();
  EXPECT_EQ(*info.subscriberId(), "dup-holder");
  EXPECT_NE(info.subscriptionUid(), holder.subscriptionUid());
  EXPECT_TRUE(info.peerAddress().value_or("").starts_with("[::1]:"));
  EXPECT_TRUE(info.requestReceivedAt().has_value());
  EXPECT_FALSE(info.registeredAt().has_value());
  EXPECT_EQ(info.paths(), holder.paths());
  EXPECT_FALSE(end.omittedPathCount().has_value());
  ASSERT_TRUE(end.conflictingSubscription().has_value());
  const auto& conflicting = *end.conflictingSubscription();
  EXPECT_EQ(conflicting.subscriptionUid(), holder.subscriptionUid());
  EXPECT_EQ(conflicting.peerAddress(), holder.peerAddress());
  EXPECT_EQ(conflicting.registeredAt(), holder.registeredAt());
  EXPECT_FALSE(conflicting.configKey().has_value());
}

TEST_F(ServiceHandlerTest, invalidSubscribeRequestsKeptInHistory) {
  auto numSubscriptions = getHandlerCounter("num_subscriptions");
  folly::EventBase evb;
  auto client = createClient(&evb);
  auto noPaths = createPatchRequest("no-paths");
  noPaths.paths()->clear();
  EXPECT_THROW(client->sync_subscribeState(noPaths), fsdb::FsdbException);
  auto emptyPath = createRequest("empty-path");
  emptyPath.path()->raw()->clear();
  EXPECT_THROW(
      client->sync_subscribeOperStatsDelta(emptyPath), fsdb::FsdbException);
  EXPECT_THROW(
      client->sync_subscribeState(createPatchRequest("")), fsdb::FsdbException);

  EXPECT_EQ(getHandlerCounter("num_subscriptions"), numSubscriptions);
  auto ends = getSubscriptionHistory();
  std::vector<std::tuple<std::string, SubscriptionEndReason, std::string>> rows;
  for (const auto& end : ends) {
    EXPECT_TRUE(end.info()->peerAddress().value_or("").starts_with("[::1]:"));
    EXPECT_TRUE(end.info()->requestReceivedAt().has_value());
    EXPECT_FALSE(end.info()->registeredAt().has_value());
    EXPECT_FALSE(end.conflictingSubscription().has_value());
    rows.emplace_back(
        *end.info()->subscriberId(),
        *end.endReason(),
        end.errorCode().value_or(""));
  }
  const std::vector<std::tuple<std::string, SubscriptionEndReason, std::string>>
      expected{
          {"no-paths", SubscriptionEndReason::REJECTED, "INVALID_REQUEST"},
          {"empty-path", SubscriptionEndReason::REJECTED, "INVALID_PATH"},
          {"", SubscriptionEndReason::REJECTED, "EMPTY_SUBSCRIBER_ID"}};
  EXPECT_EQ(rows, expected);
}

TEST_F(ServiceHandlerTest, oversizedRejectedRequestDropsPaths) {
  auto req = createPatchRequest("oversized");
  req.paths()->clear();
  for (int i = 0; i < 64; ++i) {
    RawOperPath p;
    p.path() = {"agent", std::string(100, 'x')};
    (*req.paths())[i] = p;
  }
  folly::EventBase evb;
  auto client = createClient(&evb);
  EXPECT_THROW(client->sync_subscribeState(req), fsdb::FsdbException);

  auto ends = getSubscriptionHistory();
  ASSERT_EQ(ends.size(), 1);
  const auto& end = ends[0];
  EXPECT_EQ(*end.endReason(), SubscriptionEndReason::REJECTED);
  EXPECT_EQ(end.errorCode().value_or(""), "INVALID_PATH");
  EXPECT_TRUE(end.errorMessage().has_value());
  EXPECT_FALSE(end.info()->paths().has_value());
  EXPECT_EQ(end.omittedPathCount().value_or(0), 64);
  EXPECT_TRUE(end.info()->peerAddress().value_or("").starts_with("[::1]:"));
  EXPECT_TRUE(end.info()->requestReceivedAt().has_value());
}

TEST_F(ServiceHandlerTest, rejectedRequestMessageBounded) {
  folly::EventBase evb;
  auto client = createClient(&evb);
  // Two-byte characters at both offsets, so one message is cut mid-character.
  std::string wide;
  for (int i = 0; i < (1 << 19); ++i) {
    wide += "\xC3\xA9";
  }
  for (const auto& elem : {wide, "x" + wide}) {
    auto req = createPatchRequest("long-path");
    RawOperPath p;
    p.path() = {"agent", elem};
    req.paths() = {{0, p}};
    try {
      client->sync_subscribeState(req);
      ADD_FAILURE() << "subscribe was not rejected";
    } catch (const fsdb::FsdbException& ex) {
      EXPECT_GT(ex.message()->size(), 512);
    }
  }

  auto ends = getSubscriptionHistory();
  ASSERT_EQ(ends.size(), 2);
  for (const auto& end : ends) {
    EXPECT_EQ(end.errorCode().value_or(""), "INVALID_PATH");
    const auto& msg = end.errorMessage().value_or("");
    EXPECT_FALSE(msg.empty());
    EXPECT_LE(msg.size(), 512);
    EXPECT_TRUE(isValidUtf8(msg)) << msg;
    EXPECT_FALSE(end.info()->paths().has_value());
  }
}

TEST_F(ServiceHandlerTest, rejectedRequestLongSubscriberIdBounded) {
  const std::string longId(1 << 20, 's');
  folly::EventBase evb;
  auto client = createClient(&evb);
  auto holder = client->sync_subscribeState(createPatchRequest(longId));
  EXPECT_THROW(
      client->sync_subscribeState(createPatchRequest(longId)),
      fsdb::FsdbException);
  auto noPaths = createPatchRequest(longId + "x");
  noPaths.paths()->clear();
  EXPECT_THROW(client->sync_subscribeState(noPaths), fsdb::FsdbException);

  auto ends = getSubscriptionHistory();
  ASSERT_EQ(ends.size(), 2);
  EXPECT_EQ(ends[0].errorCode().value_or(""), "ID_ALREADY_EXISTS");
  EXPECT_EQ(ends[1].errorCode().value_or(""), "INVALID_REQUEST");
  for (const auto& end : ends) {
    EXPECT_EQ(*end.info()->subscriberId(), longId.substr(0, 256));
    EXPECT_LE(end.errorMessage().value_or("").size(), 512);
  }
  ASSERT_TRUE(ends[0].conflictingSubscription().has_value());
  EXPECT_EQ(
      *ends[0].conflictingSubscription()->subscriberId(),
      longId.substr(0, 256));
  auto active = fsdb_->serviceHandler().getActiveSubscriptions();
  ASSERT_EQ(active.size(), 1);
  EXPECT_EQ(*active.begin()->second.at(0).subscriberId(), longId);
}

TEST_F(ServiceHandlerTest, rejectedRequestManyEmptyPathsDropped) {
  auto req = createPatchRequest("many-empty");
  req.paths()->clear();
  for (int i = 0; i < 1000; ++i) {
    (*req.paths())[i] = RawOperPath();
  }
  RawOperPath invalid;
  invalid.path() = {"agent", "bogus"};
  (*req.paths())[1000] = invalid;
  folly::EventBase evb;
  auto client = createClient(&evb);
  EXPECT_THROW(client->sync_subscribeState(req), fsdb::FsdbException);

  auto ends = getSubscriptionHistory();
  ASSERT_EQ(ends.size(), 1);
  EXPECT_EQ(*ends[0].endReason(), SubscriptionEndReason::REJECTED);
  EXPECT_EQ(ends[0].errorCode().value_or(""), "INVALID_PATH");
  EXPECT_FALSE(ends[0].info()->paths().has_value());
  EXPECT_EQ(ends[0].omittedPathCount().value_or(0), 1001);
}

TEST_F(ServiceHandlerTest, forcedDuplicateSubscribeNotRejected) {
  auto dupRejects = getHandlerSum("subscriber_dup_id_rejects");
  auto endsBefore = getSubscriptionEndSums();
  folly::EventBase evb;
  auto client = createClient(&evb);
  auto sub1 =
      client->sync_subscribeState(createPatchRequest("forced-dup", true));
  auto sub2 =
      client->sync_subscribeState(createPatchRequest("forced-dup", true));

  auto active = fsdb_->serviceHandler().getActiveSubscriptions();
  ASSERT_EQ(active.size(), 1);
  EXPECT_EQ(active.begin()->second.size(), 2);
  EXPECT_EQ(getHandlerSum("subscriber_dup_id_rejects"), dupRejects);
  EXPECT_EQ(getSubscriptionEndSums(), endsBefore);
  EXPECT_TRUE(getSubscriptionHistory().empty());
}

TEST_F(ServiceHandlerTest, subscriptionHistoryOldestFirst) {
  OperPubRequest pubReq;
  pubReq.path()->raw() = {"agent"};
  pubReq.publisherId() = "test-publisher";
  folly::coro::Baton stopPublishing;
  std::thread publisher([&]() {
    folly::coro::blockingWait(
        publishStateDeltaUntil(fsdb_->getClient(), pubReq, stopPublishing));
  });
  WITH_RETRIES(EXPECT_EVENTUALLY_EQ(
      fsdb_->serviceHandler().getActivePublishers().size(), 1));
  {
    folly::EventBase evb;
    auto client = createClient(&evb);
    auto sub = client->sync_subscribeOperStateDelta(createRequest("first"));
    WITH_RETRIES(EXPECT_EVENTUALLY_EQ(
        fsdb_->serviceHandler().getStateStorageSubscriptions().size(), 1));
    stopPublishing.post();
    publisher.join();
    waitForNoActiveSubscriptions();
  }
  subscribeAndCancel("second");

  auto ends = getSubscriptionHistory();
  ASSERT_EQ(ends.size(), 2);
  EXPECT_EQ(*ends[0].info()->subscriberId(), "first");
  EXPECT_EQ(*ends[0].endReason(), SubscriptionEndReason::PUBLISHERS_GONE);
  EXPECT_EQ(ends[0].errorCode().value_or(""), "ALL_PUBLISHERS_GONE");
  EXPECT_FALSE(ends[0].errorMessage().value_or("").empty());
  // Delta handlers hand their stream stats to the end state.
  EXPECT_TRUE(ends[0].info()->servedDataSize().has_value());
  EXPECT_EQ(*ends[1].info()->subscriberId(), "second");
  EXPECT_EQ(*ends[1].endReason(), SubscriptionEndReason::CLIENT_CANCELLED);
  EXPECT_LE(*ends[0].endedAt(), *ends[1].endedAt());
}

TEST_F(ServiceHandlerTest, subscriptionHistoryBounded) {
  gflags::FlagSaver flagSaver;
  FLAGS_subscriptionEndHistorySize = 2;
  for (const auto* subId : {"bounded-1", "bounded-2", "bounded-3"}) {
    subscribeAndCancel(subId);
  }
  auto ends = getSubscriptionHistory();
  ASSERT_EQ(ends.size(), 2);
  EXPECT_EQ(*ends[0].info()->subscriberId(), "bounded-2");
  EXPECT_EQ(*ends[1].info()->subscriberId(), "bounded-3");

  FLAGS_subscriptionEndHistorySize = 0;
  subscribeAndCancel("bounded-4");
  EXPECT_TRUE(getSubscriptionHistory().empty());
}

TEST_F(ServiceHandlerTest, verifyActiveSubscriptions) {
  SubscriberIdToOperSubscriberInfos subInfos;
  SubscriberIds idsToQuery = {"test-sub-1"};
  folly::EventBase evb;

  auto client = createClient(&evb);
  auto sub1 =
      client->sync_subscribeState(createPatchRequest("test-sub-1", true));

  auto countActiveSubs = [](auto& subInfos) {
    int count{0};
    for (const auto& [_, info] : subInfos) {
      count += info.size();
    }
    return count;
  };

  // forceSubscribe, and verify activeSubscriptions
  {
    auto client2 = createClient(&evb);
    auto sub2 =
        client2->sync_subscribeState(createPatchRequest("test-sub-1", true));
    int expectedActiveSubscriptions = 2;
    WITH_RETRIES({
      client2->sync_getOperSubscriberInfos(subInfos, idsToQuery);
      EXPECT_EVENTUALLY_EQ(
          countActiveSubs(subInfos), expectedActiveSubscriptions);
    });
  }

  // after sub2 is gone, should still see sub1
  int expectedActiveSubscriptions = 1;
  WITH_RETRIES({
    client->sync_getOperSubscriberInfos(subInfos, idsToQuery);
    EXPECT_EVENTUALLY_EQ(
        countActiveSubs(subInfos), expectedActiveSubscriptions);
  });
}

TEST_F(ServiceHandlerTest, testPublisherInfoConnectedAt) {
  // Verify that getActivePublishers entries include stream state
  // with connectedAt. Full publisher lifecycle testing is done
  // in FsdbPubSubTest.
  auto publishers = fsdb_->serviceHandler().getActivePublishers();
  // No publishers connected yet
  EXPECT_EQ(publishers.size(), 0);
}

class ExpectedSubscriptionsTest : public ::testing::Test {
 protected:
  void TearDown() override {
    fsdb_.reset();
    // fb303::ServiceData is a process-global singleton; counters
    // registered by setupServer() persist across TEST_F instances and
    // would otherwise leak into notConfigured_NoCounter (which asserts
    // absence). Clear every fsdb expected_subscriptions counter.
    auto* svc = fb303::ServiceData::get();
    const auto prefix = folly::to<std::string>(
        fsdb_common_constants::kFsdbServiceHandlerNativeStatsPrefix(),
        "expected_subscriptions.");
    std::map<std::string, int64_t> counters;
    svc->getCounters(counters);
    for (const auto& [name, _] : counters) {
      if (name.starts_with(prefix)) {
        svc->clearCounter(name);
      }
    }
  }

  void setupServer(
      const std::map<std::string, ExpectedSubscriptionType>&
          subscribersWithExpected) {
    Config thriftCfg;
    auto& subs = thriftCfg.subscribers().value();
    for (const auto& [key, type] : subscribersWithExpected) {
      SubscriberConfig sc;
      sc.expectedSubscriptionType() = type;
      subs.emplace(key, sc);
    }
    auto cfg = std::make_shared<FsdbConfig>(std::move(thriftCfg));
    fsdb_ = std::make_unique<FsdbTestServer>(cfg);
  }

  std::unique_ptr<apache::thrift::Client<FsdbService>> createClient(
      folly::EventBase* evb) {
    return utils::createFsdbClient(
        utils::ConnectionOptions("::1", fsdb_->getFsdbPort()), evb);
  }

  std::string counterName(FsdbClient client) const {
    return folly::to<std::string>(
        fsdb_common_constants::kFsdbServiceHandlerNativeStatsPrefix(),
        "expected_subscriptions.",
        fsdbClient2string(client));
  }

  int64_t getCounter(FsdbClient client) const {
    return fb303::ServiceData::get()->getCounter(counterName(client));
  }

  SubRequest makeRequest(
      const std::string& instanceId,
      FsdbClient client = FsdbClient::AGENT) {
    SubRequest req;
    RawOperPath p;
    p.path() = {"agent"};
    req.paths() = {{0, p}};
    req.clientId()->client() = client;
    req.clientId()->instanceId() = instanceId;
    return req;
  }

  void waitForActiveSubscriptions(size_t expected) {
    WITH_RETRIES(
        EXPECT_EVENTUALLY_EQ(fsdb_->getActiveSubscriptions().size(), expected));
  }

  std::unique_ptr<FsdbTestServer> fsdb_;
};

TEST_F(ExpectedSubscriptionsTest, stateMode) {
  setupServer({{"agent", ExpectedSubscriptionType::STATE}});
  EXPECT_EQ(getCounter(FsdbClient::AGENT), 0);

  folly::EventBase evb;
  auto statsClient = createClient(&evb);
  auto statsSub = statsClient->sync_subscribeStats(makeRequest("agent"));
  waitForActiveSubscriptions(1);
  EXPECT_EQ(getCounter(FsdbClient::AGENT), 0);

  auto stateClient = createClient(&evb);
  auto stateSub = stateClient->sync_subscribeState(makeRequest("agent"));
  waitForActiveSubscriptions(2);
  WITH_RETRIES(EXPECT_EVENTUALLY_EQ(getCounter(FsdbClient::AGENT), 1));
}

TEST_F(ExpectedSubscriptionsTest, rejectedSubscribesLeaveCounter) {
  setupServer({{"agent", ExpectedSubscriptionType::STATE}});
  folly::EventBase evb;
  auto client = createClient(&evb);
  auto noPaths = makeRequest("agent");
  noPaths.paths()->clear();
  EXPECT_THROW(client->sync_subscribeState(noPaths), fsdb::FsdbException);
  EXPECT_EQ(getCounter(FsdbClient::AGENT), 0);

  auto sub = client->sync_subscribeState(makeRequest("agent"));
  WITH_RETRIES(EXPECT_EVENTUALLY_EQ(getCounter(FsdbClient::AGENT), 1));
  EXPECT_THROW(
      client->sync_subscribeState(makeRequest("agent")), fsdb::FsdbException);
  EXPECT_EQ(getCounter(FsdbClient::AGENT), 1);
  EXPECT_EQ(fsdb_->getActiveSubscriptions().size(), 1);
}

TEST_F(ExpectedSubscriptionsTest, statsMode) {
  setupServer({{"agent", ExpectedSubscriptionType::STATS}});
  EXPECT_EQ(getCounter(FsdbClient::AGENT), 0);

  folly::EventBase evb;
  auto stateClient = createClient(&evb);
  auto stateSub = stateClient->sync_subscribeState(makeRequest("agent"));
  waitForActiveSubscriptions(1);
  EXPECT_EQ(getCounter(FsdbClient::AGENT), 0);

  auto statsClient = createClient(&evb);
  auto statsSub = statsClient->sync_subscribeStats(makeRequest("agent"));
  waitForActiveSubscriptions(2);
  WITH_RETRIES(EXPECT_EVENTUALLY_EQ(getCounter(FsdbClient::AGENT), 1));
}

TEST_F(ExpectedSubscriptionsTest, allMode_RequiresBothKinds) {
  setupServer({{"agent", ExpectedSubscriptionType::ALL}});
  EXPECT_EQ(getCounter(FsdbClient::AGENT), 0);

  folly::EventBase evb;
  auto stateClient = createClient(&evb);
  auto stateSub = stateClient->sync_subscribeState(makeRequest("agent"));
  waitForActiveSubscriptions(1);
  EXPECT_EQ(getCounter(FsdbClient::AGENT), 0);

  auto statsClient = createClient(&evb);
  auto statsSub = statsClient->sync_subscribeStats(makeRequest("agent"));
  waitForActiveSubscriptions(2);
  WITH_RETRIES(EXPECT_EVENTUALLY_EQ(getCounter(FsdbClient::AGENT), 1));
}

TEST_F(ExpectedSubscriptionsTest, allMode_DifferentInstancesDoNotCount) {
  // Wildcard config matches both "agent:A" and "agent:B"; both derive
  // FsdbClient::AGENT. ALL mode requires same full ClientId, so a state
  // sub for instance A and a stats sub for instance B must NOT flip the
  // gauge.
  setupServer({{"agent:", ExpectedSubscriptionType::ALL}});
  EXPECT_EQ(getCounter(FsdbClient::AGENT), 0);

  folly::EventBase evb;
  auto stateClient = createClient(&evb);
  auto stateA = stateClient->sync_subscribeState(makeRequest("agent:A"));
  auto statsClient = createClient(&evb);
  auto statsB = statsClient->sync_subscribeStats(makeRequest("agent:B"));
  waitForActiveSubscriptions(2);
  EXPECT_EQ(getCounter(FsdbClient::AGENT), 0);
}

TEST_F(ExpectedSubscriptionsTest, allMode_multipleSubscriberInstances) {
  // switch_agent runs core and cluster instances. ALL mode requires a
  // single subscriberId to hold both a state and a stats subscription.
  // A state sub on "switch_agent:core" and a stats sub on
  // "switch_agent:cluster" are split across two instances, so the gauge
  // stays 0. A third state sub on "switch_agent:cluster" completes the
  // state+stats pair for that instance and flips the gauge to 1.
  setupServer({{"switch_agent:", ExpectedSubscriptionType::ALL}});
  EXPECT_EQ(getCounter(FsdbClient::SWITCH_AGENT), 0);

  folly::EventBase evb;
  auto coreStateClient = createClient(&evb);
  auto coreState =
      coreStateClient->sync_subscribeState(makeRequest("switch_agent:core"));
  auto clusterStatsClient = createClient(&evb);
  auto clusterStats = clusterStatsClient->sync_subscribeStats(
      makeRequest("switch_agent:cluster"));
  waitForActiveSubscriptions(2);
  EXPECT_EQ(getCounter(FsdbClient::SWITCH_AGENT), 0);

  auto clusterStateClient = createClient(&evb);
  auto clusterState = clusterStateClient->sync_subscribeState(
      makeRequest("switch_agent:cluster"));
  waitForActiveSubscriptions(3);
  WITH_RETRIES(EXPECT_EVENTUALLY_EQ(getCounter(FsdbClient::SWITCH_AGENT), 1));
}

TEST_F(ExpectedSubscriptionsTest, allMode_UpdateOnDisconnect) {
  setupServer({{"agent", ExpectedSubscriptionType::ALL}});
  EXPECT_EQ(getCounter(FsdbClient::AGENT), 0);

  folly::EventBase evb;
  auto statsClient = createClient(&evb);
  auto statsSub = statsClient->sync_subscribeStats(makeRequest("agent"));
  {
    auto stateClient = createClient(&evb);
    auto stateSub = stateClient->sync_subscribeState(makeRequest("agent"));
    waitForActiveSubscriptions(2);
    WITH_RETRIES(EXPECT_EVENTUALLY_EQ(getCounter(FsdbClient::AGENT), 1));
  }
  // state sub destroyed: stats remains, gauge returns to 0.
  waitForActiveSubscriptions(1);
  WITH_RETRIES(EXPECT_EVENTUALLY_EQ(getCounter(FsdbClient::AGENT), 0));

  auto stateClient2 = createClient(&evb);
  auto stateSub2 = stateClient2->sync_subscribeState(makeRequest("agent"));
  waitForActiveSubscriptions(2);
  WITH_RETRIES(EXPECT_EVENTUALLY_EQ(getCounter(FsdbClient::AGENT), 1));
}

TEST_F(ExpectedSubscriptionsTest, wildcardConfigKey_RegistersCounter) {
  // Both prefix-wildcard (":agent") and suffix-wildcard ("agent:") config
  // keys must register a counter for FsdbClient::AGENT at init. Without
  // the leading/trailing-colon strip, `:agent` would parse to UNSPECIFIED
  // and the counter would never be registered.
  setupServer(
      {{":agent", ExpectedSubscriptionType::ALL},
       {"openr:", ExpectedSubscriptionType::ALL}});
  std::map<std::string, int64_t> counters;
  fb303::ServiceData::get()->getCounters(counters);
  EXPECT_EQ(counters.count(counterName(FsdbClient::AGENT)), 1);
  EXPECT_EQ(counters.at(counterName(FsdbClient::AGENT)), 0);
  EXPECT_EQ(counters.count(counterName(FsdbClient::OPENR)), 1);
  EXPECT_EQ(counters.at(counterName(FsdbClient::OPENR)), 0);
}

TEST_F(ExpectedSubscriptionsTest, prefixWildcard_RuntimeUpdate) {
  // Prefix-wildcard config ":agent" matches subscribers with non-canonical
  // ids like "node:agent". The runtime gauge update path must derive
  // FsdbClient::AGENT from the matched config key (not from the runtime
  // subscriberId, which would parse client="node" -> UNSPECIFIED).
  setupServer({{":agent", ExpectedSubscriptionType::ALL}});
  EXPECT_EQ(getCounter(FsdbClient::AGENT), 0);

  folly::EventBase evb;
  auto stateClient = createClient(&evb);
  auto stateSub = stateClient->sync_subscribeState(makeRequest("node:agent"));
  waitForActiveSubscriptions(1);
  EXPECT_EQ(getCounter(FsdbClient::AGENT), 0);

  auto statsClient = createClient(&evb);
  auto statsSub = statsClient->sync_subscribeStats(makeRequest("node:agent"));
  waitForActiveSubscriptions(2);
  WITH_RETRIES(EXPECT_EVENTUALLY_EQ(getCounter(FsdbClient::AGENT), 1));
}

TEST_F(ExpectedSubscriptionsTest, registeredSubsCacheMatchedConfigKey) {
  // Verify configKey is populated at register time so
  // updateExpectedSubscriptionCounter() can do an O(1) field compare per
  // active sub. Covers both literal ("agent") and wildcard (":agent")
  // config keys, plus an unmatched id ("foo") that must remain unset.
  setupServer(
      {{"agent", ExpectedSubscriptionType::STATE},
       {":openr", ExpectedSubscriptionType::STATE}});

  folly::EventBase evb;
  auto c1 = createClient(&evb);
  auto s1 = c1->sync_subscribeState(makeRequest("agent"));
  auto c2 = createClient(&evb);
  auto s2 = c2->sync_subscribeState(makeRequest("node:openr"));
  auto c3 = createClient(&evb);
  auto s3 = c3->sync_subscribeState(makeRequest("foo"));
  waitForActiveSubscriptions(3);

  std::map<std::string, std::optional<std::string>> matchedBySubId;
  for (const auto& [_, subs] : fsdb_->getActiveSubscriptions()) {
    for (const auto& sub : subs) {
      matchedBySubId[*sub.subscriberId()] = sub.configKey().has_value()
          ? std::optional<std::string>(*sub.configKey())
          : std::nullopt;
    }
  }
  EXPECT_EQ(matchedBySubId.at("agent"), std::optional<std::string>("agent"));
  EXPECT_EQ(
      matchedBySubId.at("node:openr"), std::optional<std::string>(":openr"));
  EXPECT_EQ(matchedBySubId.at("foo"), std::nullopt);
}

TEST_F(ExpectedSubscriptionsTest, notConfigured_NoCounter) {
  // Empty subscribers map: no expected_subscriptions counter is registered
  // and no crash should occur on subscribe/unsubscribe.
  fsdb_ = std::make_unique<FsdbTestServer>(std::make_shared<FsdbConfig>());

  folly::EventBase evb;
  auto client = createClient(&evb);
  auto sub = client->sync_subscribeState(makeRequest("agent"));
  waitForActiveSubscriptions(1);

  std::map<std::string, int64_t> counters;
  fb303::ServiceData::get()->getCounters(counters);
  EXPECT_EQ(counters.count(counterName(FsdbClient::AGENT)), 0);
}

class SubscriberReconnectCountersTest : public ::testing::Test {
 protected:
  static constexpr auto kSubscriber = "reconnect_sub";

  struct Counters {
    int64_t connectedSubscriptions;
    int64_t numSubscribers;
    int64_t numDisconnectedSubscribers;
    int64_t disconnectedSubscriber;
  };

  void SetUp() override {
    Config thriftCfg;
    SubscriberConfig sc;
    sc.trackReconnect() = true;
    thriftCfg.subscribers()->emplace(kSubscriber, sc);
    fsdb_ = std::make_unique<FsdbTestServer>(
        std::make_shared<FsdbConfig>(std::move(thriftCfg)));
  }

  void TearDown() override {
    fsdb_.reset();
  }

  std::unique_ptr<apache::thrift::Client<FsdbService>> createClient(
      folly::EventBase* evb) {
    return utils::createFsdbClient(
        utils::ConnectionOptions("::1", fsdb_->getFsdbPort()), evb);
  }

  static SubRequest makeRequest() {
    SubRequest req;
    RawOperPath p;
    p.path() = {"agent"};
    req.paths() = {{0, p}};
    req.clientId()->client() = FsdbClient::AGENT;
    req.clientId()->instanceId() = kSubscriber;
    return req;
  }

  static int64_t readCounter(const std::string& name) {
    return fb303::ServiceData::get()
        ->getCounterIfExists(
            folly::to<std::string>(
                fsdb_common_constants::kFsdbServiceHandlerNativeStatsPrefix(),
                name))
        .value_or(0);
  }

  // fb303 counters are process-global, so tests compare against a baseline.
  static Counters readCounters() {
    fb303::ThreadCachedServiceData::get()->publishStats();
    return Counters{
        readCounter(
            folly::to<std::string>("connected_subscriptions.", kSubscriber)),
        readCounter("num_subscribers"),
        readCounter("num_disconnected_subscribers"),
        readCounter(
            folly::to<std::string>("disconnected_subscriber.", kSubscriber)),
    };
  }

  void expectCounters(
      const Counters& baseline,
      int64_t numSubscriptions,
      int64_t numSubscribers) {
    WITH_RETRIES({
      auto now = readCounters();
      EXPECT_EVENTUALLY_EQ(
          now.connectedSubscriptions,
          baseline.connectedSubscriptions + numSubscriptions);
      EXPECT_EVENTUALLY_EQ(
          now.numSubscribers, baseline.numSubscribers + numSubscribers);
      EXPECT_EVENTUALLY_EQ(
          now.numDisconnectedSubscribers,
          baseline.numDisconnectedSubscribers - numSubscribers);
      EXPECT_EVENTUALLY_EQ(
          now.disconnectedSubscriber,
          baseline.disconnectedSubscriber - numSubscribers);
    });
  }

  std::unique_ptr<FsdbTestServer> fsdb_;
};

TEST_F(SubscriberReconnectCountersTest, connectDisconnectCyclesDoNotDrift) {
  const auto baseline = readCounters();
  folly::EventBase evb;
  for (int cycle = 0; cycle < 2; ++cycle) {
    {
      auto stateClient = createClient(&evb);
      auto stateSub = stateClient->sync_subscribeState(makeRequest());
      expectCounters(baseline, 1, 1);
      {
        // A second subscription by the same subscriber is not a new
        // subscriber.
        auto statsClient = createClient(&evb);
        auto statsSub = statsClient->sync_subscribeStats(makeRequest());
        expectCounters(baseline, 2, 1);
      }
      expectCounters(baseline, 1, 1);
    }
    expectCounters(baseline, 0, 0);
  }
}

} // namespace facebook::fboss::fsdb::test
