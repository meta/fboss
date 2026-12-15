// Copyright (c) Meta Platforms, Inc. and affiliates.

#pragma once

#include <folly/ExceptionWrapper.h>
#include <folly/coro/AsyncGenerator.h>
#include <folly/coro/Invoke.h>
#include <folly/coro/Result.h>
#include <thrift/lib/cpp/Thrift.h>
#include "fboss/fsdb/if/gen-cpp2/fsdb_common_types.h"
#include "fboss/fsdb/if/gen-cpp2/fsdb_types.h"

#include <memory>
#include <optional>
#include <string>

namespace facebook::fboss::fsdb {

struct SubscriptionStreamInfo;

inline constexpr size_t kNumSubscriptionEndReasons =
    apache::thrift::TEnumTraits<SubscriptionEndReason>::size;
static_assert(
    static_cast<size_t>(
        apache::thrift::TEnumTraits<SubscriptionEndReason>::min()) == 0 &&
        static_cast<size_t>(
            apache::thrift::TEnumTraits<SubscriptionEndReason>::max()) +
                1 ==
            kNumSubscriptionEndReasons,
    "SubscriptionEndReason values must be contiguous from 0");

// Lower-case reason name, used in counter names and logs.
std::string subscriptionEndReasonToString(SubscriptionEndReason reason);

// How a subscription stream ended, filled in by trackSubscriptionEnd and read
// when the subscription is unregistered. The first recorded reason wins; none
// means the stream was torn down without completing.
struct SubscriptionEndState {
  std::optional<SubscriptionEndReason> reason;
  std::optional<FsdbErrorCode> errorCode;
  std::string errorMessage;
  // Served stats of the stream, set by the subscribe handler when available.
  std::shared_ptr<SubscriptionStreamInfo> streamInfo;

  void setServerClosed();
  void setException(const folly::exception_wrapper& ew);
  SubscriptionEndReason getReason() const {
    return reason.value_or(SubscriptionEndReason::TORN_DOWN);
  }
};

// Forwards a subscription stream unchanged, recording how it ended.
template <typename T>
folly::coro::AsyncGenerator<T&&> trackSubscriptionEnd(
    folly::coro::AsyncGenerator<T&&> gen,
    std::shared_ptr<SubscriptionEndState> endState) {
  while (true) {
    auto result = co_await folly::coro::co_awaitTry(gen.next());
    if (result.hasException()) {
      endState->setException(result.exception());
      co_yield folly::coro::co_error(std::move(result.exception()));
      co_return;
    }
    if (!result->has_value()) {
      endState->setServerClosed();
      co_return;
    }
    co_yield std::move(result->value());
  }
}

template <typename F>
auto coInvokeTrackingEnd(std::shared_ptr<SubscriptionEndState> endState, F f) {
  return trackSubscriptionEnd(
      folly::coro::co_invoke(std::move(f)), std::move(endState));
}

} // namespace facebook::fboss::fsdb
