// Copyright 2021-present Facebook. All Rights Reserved.
#pragma once
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <thread>

namespace rackmon {

using PollThreadTime = std::chrono::seconds;
template <class T>
class PollThread {
 protected:
  std::mutex eventMutex_{};
  std::condition_variable ack_{};
  std::condition_variable eventCV_{};
  std::thread threadID_{};
  std::atomic<bool> started_ = false;
  // Ticks requested, and the ticks the last run satisfied. Guarded by
  // eventMutex_. A run satisfies only the ticks requested before it started,
  // so a blocking tick() which lands while a run is in flight waits for the
  // next run rather than returning when the in-flight one finishes.
  uint64_t requested_ = 0;
  uint64_t completed_ = 0;

  std::function<void(T*)> func_{};
  T* obj_ = nullptr;
  PollThreadTime sleepTime_{5};

  void worker() {
    // Call once at start. Ticks requested meanwhile get a run of their own.
    func_(obj_);
    std::unique_lock lk(eventMutex_);
    while (started_.load()) {
      eventCV_.wait_for(lk, sleepTime_, [this]() {
        return !started_.load() || requested_ != completed_;
      });
      if (started_.load()) {
        uint64_t satisfies = requested_;
        // Do not call function with lock held.
        lk.unlock();
        func_(obj_);
        lk.lock();
        completed_ = satisfies;
        ack_.notify_all();
      }
    }
  }
  void notifyStop() {
    std::unique_lock lk(eventMutex_);
    started_ = false;
    eventCV_.notify_all();
    ack_.notify_all();
  }

 public:
  PollThread(
      std::function<void(T*)> func,
      T* obj,
      const PollThreadTime& pollInterval)
      : func_(func), obj_(obj), sleepTime_(pollInterval) {}
  ~PollThread() {
    stop();
  }
  void start() {
    if (!started_.load()) {
      started_ = true;
      threadID_ = std::thread(&PollThread::worker, this);
    }
  }
  void stop() {
    if (started_.load()) {
      notifyStop();
      threadID_.join();
    }
  }
  // Request a run. Unless nonBlocking, wait for a run which started after
  // this request to complete (or for the thread to stop).
  void tick(bool nonBlocking = false) {
    std::unique_lock lk(eventMutex_);
    uint64_t ticket = ++requested_;
    eventCV_.notify_all();
    if (!nonBlocking) {
      ack_.wait(lk, [this, ticket]() {
        return completed_ >= ticket || !started_.load();
      });
    }
  }
};

} // namespace rackmon
