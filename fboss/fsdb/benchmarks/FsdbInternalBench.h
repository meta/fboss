// Copyright (c) Meta Platforms, Inc. and affiliates.

#pragma once

#include <string>
#include <vector>

#include <folly/logging/LogLevel.h>

namespace facebook::fboss::fsdb::test {

// Every benchmark in the FSDB internal set, new and selected server ones.
const std::vector<std::string>& internalBenchNames();

// Existing server benchmarks in the internal set. They keep their names and
// export no gated counters.
const std::vector<std::string>& selectedServerBenchNames();

// Sets folly logging and the glog stderr threshold to ERR for its lifetime,
// then restores them.
class InternalBenchLogGuard {
 public:
  InternalBenchLogGuard();
  ~InternalBenchLogGuard();

  InternalBenchLogGuard(const InternalBenchLogGuard&) = delete;
  InternalBenchLogGuard& operator=(const InternalBenchLogGuard&) = delete;
  InternalBenchLogGuard(InternalBenchLogGuard&&) = delete;
  InternalBenchLogGuard& operator=(InternalBenchLogGuard&&) = delete;

 private:
  struct SavedLevel {
    std::string category;
    folly::LogLevel level;
    bool inheritParentLevel;
  };
  std::vector<SavedLevel> savedLevels_;
  int savedStderrThreshold_;
};

} // namespace facebook::fboss::fsdb::test
