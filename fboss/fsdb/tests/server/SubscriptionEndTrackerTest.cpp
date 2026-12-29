// Copyright (c) Meta Platforms, Inc. and affiliates.

#include "fboss/fsdb/server/SubscriptionEndTracker.h"

#include <folly/CancellationToken.h>
#include <folly/OperationCancelled.h>
#include <folly/coro/BlockingWait.h>
#include <folly/coro/Task.h>
#include <folly/coro/WithCancellation.h>
#include <gtest/gtest.h>
#include <thrift/lib/cpp/util/EnumUtils.h>

#include <stdexcept>
#include <vector>

namespace facebook::fboss::fsdb {

namespace {

using Gen = folly::coro::AsyncGenerator<std::unique_ptr<int>&&>;

// Yields values, recording the address of each yielded object, then throws
// error if set, else completes.
Gen yieldValues(
    std::vector<int> values,
    std::vector<int*>* yielded,
    folly::exception_wrapper error = {}) {
  for (auto value : values) {
    auto item = std::make_unique<int>(value);
    yielded->push_back(item.get());
    co_yield std::move(item);
  }
  if (error) {
    co_yield folly::coro::co_error(std::move(error));
  }
}

struct Drained {
  std::vector<int> values;
  std::vector<int*> addresses;
  folly::exception_wrapper error;
};

folly::coro::movable_task<Drained> drain(Gen gen) {
  Drained drained;
  while (true) {
    auto item = co_await folly::coro::co_awaitTry(gen.next());
    if (item.hasException()) {
      drained.error = std::move(item.exception());
      break;
    }
    if (!item->has_value()) {
      break;
    }
    std::unique_ptr<int> value = std::move(item->value());
    drained.values.push_back(*value);
    drained.addresses.push_back(value.get());
  }
  co_return drained;
}

FsdbException makeFsdbException(FsdbErrorCode code) {
  FsdbException ex;
  ex.errorCode() = code;
  ex.message() = "injected";
  return ex;
}

} // namespace

TEST(SubscriptionEndTrackerTest, forwardsValuesThenServerClosed) {
  auto endState = std::make_shared<SubscriptionEndState>();
  std::vector<int*> yielded;
  auto drained = folly::coro::blockingWait(
      drain(trackSubscriptionEnd(yieldValues({1, 2, 3}, &yielded), endState)));

  EXPECT_EQ(drained.values, (std::vector<int>{1, 2, 3}));
  // The same objects reach the consumer, moved rather than copied.
  EXPECT_EQ(drained.addresses, yielded);
  EXPECT_FALSE(drained.error);
  EXPECT_EQ(endState->getReason(), SubscriptionEndReason::SERVER_CLOSED);
  EXPECT_FALSE(endState->errorCode.has_value());
}

TEST(SubscriptionEndTrackerTest, forwardsFsdbExceptionUnchanged) {
  const std::vector<std::pair<FsdbErrorCode, SubscriptionEndReason>> cases = {
      {FsdbErrorCode::SUBSCRIPTION_SERVE_QUEUE_FULL,
       SubscriptionEndReason::SERVE_QUEUE_FULL},
      {FsdbErrorCode::ALL_PUBLISHERS_GONE,
       SubscriptionEndReason::PUBLISHERS_GONE},
      {FsdbErrorCode::PUBLISHER_GR_DISCONNECT,
       SubscriptionEndReason::PUBLISHERS_GONE},
      {FsdbErrorCode::INVALID_PATH, SubscriptionEndReason::ERROR},
  };
  for (const auto& [code, expectedReason] : cases) {
    SCOPED_TRACE(apache::thrift::util::enumNameSafe(code));
    auto endState = std::make_shared<SubscriptionEndState>();
    std::vector<int*> yielded;
    auto drained = folly::coro::blockingWait(drain(trackSubscriptionEnd(
        yieldValues(
            {7},
            &yielded,
            folly::make_exception_wrapper<FsdbException>(
                makeFsdbException(code))),
        endState)));

    EXPECT_EQ(drained.values, (std::vector<int>{7}));
    const auto* ex = drained.error.get_exception<FsdbException>();
    ASSERT_NE(ex, nullptr);
    EXPECT_EQ(*ex->errorCode(), code);
    EXPECT_EQ(*ex->message(), "injected");
    EXPECT_EQ(endState->getReason(), expectedReason);
    EXPECT_EQ(endState->errorCode, code);
    EXPECT_EQ(endState->errorMessage, "injected");
  }
}

TEST(SubscriptionEndTrackerTest, forwardsOtherExceptionAsError) {
  auto endState = std::make_shared<SubscriptionEndState>();
  std::vector<int*> yielded;
  auto drained = folly::coro::blockingWait(drain(trackSubscriptionEnd(
      yieldValues(
          {}, &yielded, folly::make_exception_wrapper<std::runtime_error>("x")),
      endState)));

  EXPECT_TRUE(drained.values.empty());
  const auto* ex = drained.error.get_exception<std::runtime_error>();
  ASSERT_NE(ex, nullptr);
  EXPECT_STREQ(ex->what(), "x");
  EXPECT_EQ(endState->getReason(), SubscriptionEndReason::ERROR);
  EXPECT_FALSE(endState->errorCode.has_value());
  EXPECT_NE(endState->errorMessage.find("x"), std::string::npos);
}

TEST(SubscriptionEndTrackerTest, cancelWhileWaitingIsClientCancelled) {
  auto endState = std::make_shared<SubscriptionEndState>();
  // Mirrors a server stream waiting for its next update when the client
  // cancels: the inner generator observes cancellation and fails.
  auto gen = coInvokeTrackingEnd(endState, []() -> Gen {
    auto token = co_await folly::coro::co_current_cancellation_token;
    if (token.isCancellationRequested()) {
      co_yield folly::coro::co_stopped_may_throw;
    }
    co_yield std::make_unique<int>(1);
  });
  folly::CancellationSource cancelSource;
  cancelSource.requestCancellation();
  auto drained = folly::coro::blockingWait(
      folly::coro::co_withCancellation(
          cancelSource.getToken(), drain(std::move(gen))));

  EXPECT_TRUE(drained.values.empty());
  EXPECT_TRUE(drained.error.is_compatible_with<folly::OperationCancelled>());
  EXPECT_EQ(endState->getReason(), SubscriptionEndReason::CLIENT_CANCELLED);
}

TEST(SubscriptionEndTrackerTest, destroyedMidStreamIsTornDown) {
  auto endState = std::make_shared<SubscriptionEndState>();
  std::vector<int*> yielded;
  {
    auto gen = trackSubscriptionEnd(yieldValues({1, 2}, &yielded), endState);
    auto first = folly::coro::blockingWait(gen.next());
    ASSERT_TRUE(first.has_value());
    EXPECT_EQ(*first.value(), 1);
  }
  EXPECT_FALSE(endState->reason.has_value());
  EXPECT_EQ(endState->getReason(), SubscriptionEndReason::TORN_DOWN);
}

TEST(SubscriptionEndTrackerTest, firstReasonWins) {
  SubscriptionEndState endState;
  endState.setException(
      folly::make_exception_wrapper<folly::OperationCancelled>());
  endState.setServerClosed();
  endState.setException(
      folly::make_exception_wrapper<FsdbException>(
          makeFsdbException(FsdbErrorCode::SUBSCRIPTION_SERVE_QUEUE_FULL)));
  EXPECT_EQ(endState.getReason(), SubscriptionEndReason::CLIENT_CANCELLED);
  EXPECT_FALSE(endState.errorCode.has_value());
}

TEST(SubscriptionEndTrackerTest, reasonToString) {
  EXPECT_EQ(
      subscriptionEndReasonToString(SubscriptionEndReason::TORN_DOWN),
      "torn_down");
  EXPECT_EQ(
      subscriptionEndReasonToString(SubscriptionEndReason::CLIENT_CANCELLED),
      "client_cancelled");
}

} // namespace facebook::fboss::fsdb
