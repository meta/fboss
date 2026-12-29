// (c) Facebook, Inc. and its affiliates. Confidential and proprietary.

#include "fboss/fsdb/client/FsdbStreamClient.h"
#include <gtest/gtest.h>
#include "fboss/fsdb/client/FsdbPatchSubscriber.h"
#include "fboss/fsdb/tests/client/FsdbTestClients.h"
#include "fboss/fsdb/tests/utils/FsdbTestServer.h"
#include "fboss/lib/CommonUtils.h"
#include "fboss/lib/thrift_service_client/ConnectionOptions.h"

#include <fb303/ServiceData.h>
#include <fb303/ThreadCachedServiceData.h>
#include <fmt/format.h>
#include <folly/Synchronized.h>
#include <folly/coro/Sleep.h>
#include <folly/io/async/ScopedEventBaseThread.h>
#include <folly/logging/LogCategory.h>
#include <folly/logging/LogHandler.h>
#include <folly/logging/LogHandlerConfig.h>
#include <folly/logging/LogMessage.h>
#include <folly/logging/LoggerDB.h>
#include <folly/logging/xlog.h>
#include <thrift/lib/cpp/util/EnumUtils.h>

#include <initializer_list>
#include <string_view>
#include <utility>

namespace facebook::fboss::fsdb::test {

namespace {
using apache::thrift::transport::TTransportException;

// setupStream makes an RPC, so it fails when the server is unreachable.
// serveStream polls the server and throws an injected error when set.
class FaultInjectingStreamClient : public FsdbStreamClient {
 public:
  FaultInjectingStreamClient(
      folly::EventBase* streamEvb,
      folly::EventBase* timerEvb,
      const std::string& counterPrefix)
      : FsdbStreamClient(
            "fault_injecting_client",
            streamEvb,
            timerEvb,
            counterPrefix) {}
  ~FaultInjectingStreamClient() override {
    cancel();
  }

  void injectStreamError(TTransportException ex) {
    *streamError_.wlock() = std::move(ex);
  }

  void injectFsdbError(FsdbErrorCode errorCode) {
    *fsdbError_.wlock() = errorCode;
  }

 private:
  folly::coro::movable_task<StreamT> setupStream() override {
    co_await client_->co_getOperSubscriberInfos({});
    co_return StreamT();
  }

  folly::coro::movable_task<void> serveStream(StreamT&& /* stream */) override {
    while (!isCancelled()) {
      std::optional<TTransportException> ex;
      streamError_.wlock()->swap(ex);
      if (ex) {
        throw *ex;
      }
      std::optional<FsdbErrorCode> fsdbError;
      fsdbError_.wlock()->swap(fsdbError);
      if (fsdbError) {
        FsdbException fsdbEx;
        fsdbEx.errorCode() = *fsdbError;
        fsdbEx.message() = "injected";
        throw fsdbEx;
      }
      co_await client_->co_getOperSubscriberInfos({});
      co_await folly::coro::sleep(std::chrono::milliseconds(10));
    }
  }

  folly::Synchronized<std::optional<TTransportException>> streamError_;
  folly::Synchronized<std::optional<FsdbErrorCode>> fsdbError_;
};

class LogCollector : public folly::LogHandler {
 public:
  void handleMessage(
      const folly::LogMessage& message,
      const folly::LogCategory* /* handlerCategory */) override {
    messages_.wlock()->emplace_back(message.getLevel(), message.getMessage());
  }
  void flush() override {}
  folly::LogHandlerConfig getConfig() const override {
    return folly::LogHandlerConfig{"test"};
  }

  // Messages at minLevel or above that contain every needle.
  size_t count(
      folly::LogLevel minLevel,
      std::initializer_list<std::string_view> needles) const {
    size_t matches = 0;
    auto messages = messages_.rlock();
    for (const auto& [level, msg] : *messages) {
      bool match = level >= minLevel;
      for (auto needle : needles) {
        match = match && msg.find(needle) != std::string::npos;
      }
      matches += match ? 1 : 0;
    }
    return matches;
  }

 private:
  folly::Synchronized<std::vector<std::pair<folly::LogLevel, std::string>>>
      messages_;
};

// Captures INFO and higher messages logged from FsdbStreamClient.cpp.
class StreamClientLogCapture {
 public:
  StreamClientLogCapture()
      : category_(folly::LoggerDB::get().getCategory(categoryName())),
        savedLevel_(category_->getLevelInfo()) {
    category_->setLevel(folly::LogLevel::INFO);
    category_->addHandler(collector_);
  }
  ~StreamClientLogCapture() {
    category_->clearHandlers();
    category_->setLevel(savedLevel_.first, savedLevel_.second);
  }
  StreamClientLogCapture(const StreamClientLogCapture&) = delete;
  StreamClientLogCapture& operator=(const StreamClientLogCapture&) = delete;

  size_t count(
      folly::LogLevel minLevel,
      std::initializer_list<std::string_view> needles) const {
    return collector_->count(minLevel, needles);
  }

 private:
  // The xlog category is derived from the source path.
  static std::string categoryName() {
    std::string file = XLOG_FILENAME;
    auto pos = file.rfind("tests/client/FsdbStreamClientTest.cpp");
    CHECK_NE(pos, std::string::npos);
    file.replace(
        pos, std::string::npos, std::string("client/FsdbStreamClient.cpp"));
    return std::string(folly::getXlogCategoryNameForFile(file));
  }

  folly::LogCategory* category_;
  std::pair<folly::LogLevel, bool> savedLevel_;
  std::shared_ptr<LogCollector> collector_{std::make_shared<LogCollector>()};
};

int64_t getDisconnectReasonCount(
    const std::string& counterPrefix,
    const std::string& reason) {
  fb303::ThreadCachedServiceData::get()->publishStats();
  return fb303::ServiceData::get()
      ->getCounterIfExists(
          counterPrefix + ".disconnectReason." + reason + ".sum")
      .value_or(0);
}
} // namespace

class FsdbStreamClientTest : public ::testing::Test {
 public:
  void SetUp() override {
    fsdbTestServer_ = std::make_unique<FsdbTestServer>();
    streamEvbThread_ = std::make_unique<folly::ScopedEventBaseThread>();
    connRetryEvbThread_ = std::make_unique<folly::ScopedEventBaseThread>();
    streamClient_ = std::make_unique<TestFsdbStreamClient>(
        streamEvbThread_->getEventBase(), connRetryEvbThread_->getEventBase());
  }
  void TearDown() override {
    fsdbTestServer_.reset();
    streamClient_.reset();
    streamEvbThread_.reset();
    connRetryEvbThread_.reset();
  }

 protected:
  static auto constexpr kRetryInterval = 60;
  std::unique_ptr<FsdbTestServer> fsdbTestServer_;
  std::unique_ptr<folly::ScopedEventBaseThread> streamEvbThread_;
  std::unique_ptr<folly::ScopedEventBaseThread> connRetryEvbThread_;
  std::unique_ptr<TestFsdbStreamClient> streamClient_;
};

TEST_F(FsdbStreamClientTest, connectAndCancel) {
  streamClient_->setConnectionOptions(
      utils::ConnectionOptions("::1", fsdbTestServer_->getFsdbPort()));
  WITH_RETRIES(ASSERT_EVENTUALLY_TRUE(streamClient_->isConnectedToServer()));
  EXPECT_EQ(
      *streamClient_->lastStateUpdateSeen(),
      FsdbStreamClient::State::CONNECTED);
  streamClient_->cancel();
  WITH_RETRIES(ASSERT_EVENTUALLY_FALSE(streamClient_->isConnectedToServer()));
  EXPECT_EQ(
      *streamClient_->lastStateUpdateSeen(),
      FsdbStreamClient::State::CANCELLED);
}

TEST_F(FsdbStreamClientTest, multipleStreamClientsOnSameEvb) {
  streamClient_->setConnectionOptions(
      utils::ConnectionOptions("::1", fsdbTestServer_->getFsdbPort()));
  auto streamClient2 = std::make_unique<TestFsdbStreamClient>(
      streamEvbThread_->getEventBase(), connRetryEvbThread_->getEventBase());
  streamClient2->setConnectionOptions(
      utils::ConnectionOptions("::1", fsdbTestServer_->getFsdbPort()));
  WITH_RETRIES(ASSERT_EVENTUALLY_TRUE(streamClient_->isConnectedToServer()));
  WITH_RETRIES(ASSERT_EVENTUALLY_TRUE(streamClient2->isConnectedToServer()));
  EXPECT_EQ(
      *streamClient_->lastStateUpdateSeen(),
      FsdbStreamClient::State::CONNECTED);
  EXPECT_EQ(
      *streamClient2->lastStateUpdateSeen(),
      FsdbStreamClient::State::CONNECTED);
  streamClient_->cancel();
  WITH_RETRIES(ASSERT_EVENTUALLY_FALSE(streamClient_->isConnectedToServer()));
  EXPECT_EQ(
      *streamClient_->lastStateUpdateSeen(),
      FsdbStreamClient::State::CANCELLED);
  streamClient2->cancel();
  WITH_RETRIES(ASSERT_EVENTUALLY_FALSE(streamClient2->isConnectedToServer()));
  EXPECT_EQ(
      *streamClient2->lastStateUpdateSeen(),
      FsdbStreamClient::State::CANCELLED);
}

TEST_F(FsdbStreamClientTest, reconnect) {
  streamClient_->setConnectionOptions(
      utils::ConnectionOptions("::1", fsdbTestServer_->getFsdbPort()));
  WITH_RETRIES(ASSERT_EVENTUALLY_TRUE(streamClient_->isConnectedToServer()));
  EXPECT_EQ(
      *streamClient_->lastStateUpdateSeen(),
      FsdbStreamClient::State::CONNECTED);
  // Break server, assert for disconnect
  fsdbTestServer_.reset();
  WITH_RETRIES(ASSERT_EVENTUALLY_FALSE(streamClient_->isConnectedToServer()));
  EXPECT_EQ(
      *streamClient_->lastStateUpdateSeen(),
      FsdbStreamClient::State::DISCONNECTED);
  // Setup server again and assert for reconnect
  fsdbTestServer_ = std::make_unique<FsdbTestServer>();
  // Need to update server address since we are binding to ephemeral port
  // which will change on server recreate
  streamClient_->setConnectionOptions(
      utils::ConnectionOptions("::1", fsdbTestServer_->getFsdbPort()), true);
  WITH_RETRIES(ASSERT_EVENTUALLY_TRUE(streamClient_->isConnectedToServer()));
  EXPECT_EQ(
      *streamClient_->lastStateUpdateSeen(),
      FsdbStreamClient::State::CONNECTED);
}

TEST_F(FsdbStreamClientTest, connectErrorCounted) {
  const std::string prefix = "fault_injecting_client_connect_error";
  auto client = std::make_unique<FaultInjectingStreamClient>(
      streamEvbThread_->getEventBase(),
      connRetryEvbThread_->getEventBase(),
      prefix);
  auto port = fsdbTestServer_->getFsdbPort();
  fsdbTestServer_.reset();
  client->setConnectionOptions(utils::ConnectionOptions("::1", port));
  WITH_RETRIES({
    EXPECT_EVENTUALLY_GE(getDisconnectReasonCount(prefix, "connectError"), 1);
    EXPECT_EVENTUALLY_GE(getDisconnectReasonCount(prefix, "transportError"), 1);
  });
  EXPECT_FALSE(client->isConnectedToServer());
  EXPECT_EQ(getDisconnectReasonCount(prefix, "streamTransportError"), 0);
  client.reset();
}

TEST_F(FsdbStreamClientTest, establishedStreamErrorCounted) {
  const std::string prefix = "fault_injecting_client_stream_error";
  auto client = std::make_unique<FaultInjectingStreamClient>(
      streamEvbThread_->getEventBase(),
      connRetryEvbThread_->getEventBase(),
      prefix);
  client->setConnectionOptions(
      utils::ConnectionOptions("::1", fsdbTestServer_->getFsdbPort()));
  WITH_RETRIES(ASSERT_EVENTUALLY_TRUE(client->isConnectedToServer()));
  client->injectStreamError(TTransportException(
      TTransportException::END_OF_FILE, "connection reset"));
  WITH_RETRIES({
    EXPECT_EVENTUALLY_EQ(
        getDisconnectReasonCount(prefix, "streamTransportError"), 1);
    EXPECT_EVENTUALLY_EQ(getDisconnectReasonCount(prefix, "transportError"), 1);
  });
  EXPECT_EQ(getDisconnectReasonCount(prefix, "connectError"), 0);
  EXPECT_EQ(getDisconnectReasonCount(prefix, "chunkTimeout"), 0);
  client.reset();
}

TEST_F(FsdbStreamClientTest, serverCloseReasonsCounted) {
  const std::vector<std::pair<FsdbErrorCode, std::string>> cases = {
      {FsdbErrorCode::SUBSCRIPTION_SERVE_QUEUE_FULL, "serveQueueFull"},
      {FsdbErrorCode::ALL_PUBLISHERS_GONE, "publishersGone"},
      {FsdbErrorCode::PUBLISHER_GR_DISCONNECT, "publishersGone"},
  };
  for (const auto& [errorCode, reason] : cases) {
    const auto prefix = fmt::format(
        "fault_injecting_client_{}",
        apache::thrift::util::enumNameSafe(errorCode));
    auto client = std::make_unique<FaultInjectingStreamClient>(
        streamEvbThread_->getEventBase(),
        connRetryEvbThread_->getEventBase(),
        prefix);
    client->setConnectionOptions(
        utils::ConnectionOptions("::1", fsdbTestServer_->getFsdbPort()));
    WITH_RETRIES(ASSERT_EVENTUALLY_TRUE(client->isConnectedToServer()));
    client->injectFsdbError(errorCode);
    WITH_RETRIES(
        EXPECT_EVENTUALLY_EQ(getDisconnectReasonCount(prefix, reason), 1));
    for (const auto* other :
         {"serveQueueFull", "publishersGone", "transportError"}) {
      if (other != reason) {
        EXPECT_EQ(getDisconnectReasonCount(prefix, other), 0) << prefix;
      }
    }
    client.reset();
  }
}

TEST_F(FsdbStreamClientTest, chunkTimeoutCountedAndLogged) {
  const std::string prefix = "fault_injecting_client_chunk_timeout";
  StreamClientLogCapture logs;

  auto client = std::make_unique<FaultInjectingStreamClient>(
      streamEvbThread_->getEventBase(),
      connRetryEvbThread_->getEventBase(),
      prefix);
  client->setConnectionOptions(
      utils::ConnectionOptions("::1", fsdbTestServer_->getFsdbPort()));
  WITH_RETRIES(ASSERT_EVENTUALLY_TRUE(client->isConnectedToServer()));
  client->injectStreamError(
      TTransportException(TTransportException::TIMED_OUT, "chunk timeout"));
  WITH_RETRIES({
    EXPECT_EVENTUALLY_EQ(getDisconnectReasonCount(prefix, "chunkTimeout"), 1);
  });
  EXPECT_EQ(getDisconnectReasonCount(prefix, "streamTransportError"), 0);
  EXPECT_EQ(getDisconnectReasonCount(prefix, "transportError"), 0);
  EXPECT_EQ(getDisconnectReasonCount(prefix, "connectError"), 0);
  client.reset();

  EXPECT_EQ(
      logs.count(
          folly::LogLevel::WARN,
          {"reason=CLIENT_CHUNK_TIMEOUT, phase=established",
           "fault_injecting_client->::1",
           "chunk timeout"}),
      1);
}

TEST_F(FsdbStreamClientTest, userReconnectNotLoggedAsStreamError) {
  StreamClientLogCapture logs;
  RawOperPath path;
  path.path() = {"agent"};
  auto subscriber = std::make_unique<FsdbPatchSubscriber>(
      SubscriptionOptions("user_reconnect_client"),
      std::map<SubscriptionKey, RawOperPath>{{0, path}},
      streamEvbThread_->getEventBase(),
      connRetryEvbThread_->getEventBase(),
      [](SubscriberChunk&&) {});
  const auto prefix = subscriber->getCounterPrefix();
  subscriber->setConnectionOptions(
      utils::ConnectionOptions("::1", fsdbTestServer_->getFsdbPort()));
  WITH_RETRIES(ASSERT_EVENTUALLY_TRUE(subscriber->isConnectedToServer()));
  const auto userRequested = getDisconnectReasonCount(prefix, "userRequested");
  const auto streamErrors =
      getDisconnectReasonCount(prefix, "streamTransportError");
  const auto transportErrors =
      getDisconnectReasonCount(prefix, "transportError");
  const auto chunkTimeouts = getDisconnectReasonCount(prefix, "chunkTimeout");
  const auto loopsDone =
      logs.count(folly::LogLevel::INFO, {"Service loop done"});

  subscriber->reconnect();
  WITH_RETRIES({
    EXPECT_EVENTUALLY_EQ(
        getDisconnectReasonCount(prefix, "userRequested"), userRequested + 1);
    EXPECT_EVENTUALLY_TRUE(subscriber->isConnectedToServer());
    // The pre-reconnect service loop has exited
    EXPECT_EVENTUALLY_EQ(
        logs.count(folly::LogLevel::INFO, {"Service loop done"}),
        loopsDone + 1);
  });
  EXPECT_EQ(
      getDisconnectReasonCount(prefix, "streamTransportError"), streamErrors);
  EXPECT_EQ(
      getDisconnectReasonCount(prefix, "transportError"), transportErrors);
  EXPECT_EQ(getDisconnectReasonCount(prefix, "chunkTimeout"), chunkTimeouts);
  EXPECT_EQ(logs.count(folly::LogLevel::WARN, {"phase=established"}), 0);
  subscriber.reset();
}
} // namespace facebook::fboss::fsdb::test
