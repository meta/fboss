// (c) Meta Platforms, Inc. and affiliates. Confidential and proprietary.

#pragma once

#include <folly/coro/AsyncGenerator.h>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>

namespace facebook::fboss::fsdb {

// shared object to keep track of subscription stream metrics
struct SubscriptionStreamInfo {
  std::atomic<uint64_t> enqueuedDataSize{0};
  std::atomic<uint64_t> servedDataSize{0};
  std::atomic<int64_t> lastUpdateWrittenAt{0}; // epoch ms
  std::atomic<int64_t> firstUpdateWrittenAt{0}; // epoch ms
  std::atomic<int64_t> initialSyncCompletedAt{0}; // epoch ms
  std::atomic<std::chrono::steady_clock::rep> initialSyncCompletedSteady{0};
  std::atomic<int64_t> numUpdatesServed{0};

  // Returns true for the stream's first written item.
  bool recordUpdateWritten(int64_t nowMs) {
    lastUpdateWrittenAt.store(nowMs, std::memory_order_relaxed);
    if (firstUpdateWrittenAt.load(std::memory_order_relaxed) != 0) {
      return false;
    }
    int64_t unset{0};
    return firstUpdateWrittenAt.compare_exchange_strong(
        unset, nowMs, std::memory_order_relaxed);
  }
};

template <typename generator_type>
struct SubscriptionStreamReader {
  folly::coro::AsyncGenerator<generator_type&&> generator_;
  std::shared_ptr<SubscriptionStreamInfo> streamInfo_;
};

// Wrapper type for subscription serve queue elements
template <typename T>
struct SubscriptionServeQueueElement {
  T val;
  size_t allocatedBytes{0};

  explicit SubscriptionServeQueueElement(T&& v, size_t bytes = 0)
      : val(std::move(v)), allocatedBytes(bytes) {}
};

} // namespace facebook::fboss::fsdb
