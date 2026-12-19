// Copyright (c) Meta Platforms, Inc. and affiliates.

#include <algorithm>
#include <cstddef>
#include <initializer_list>
#include <set>
#include <string>
#include <vector>

#include <folly/logging/LogCategory.h>
#include <folly/logging/LogLevel.h>
#include <folly/logging/LoggerDB.h>
#include <glog/logging.h>
#include <gtest/gtest.h>

#include "fboss/fsdb/benchmarks/FsdbInternalBench.h"
#include "fboss/fsdb/benchmarks/FsdbInternalBenchMetrics.h"

namespace facebook::fboss::fsdb::test {

namespace {

std::vector<std::string> newInternalBenchNames() {
  const auto& selected = selectedServerBenchNames();
  std::vector<std::string> names;
  for (const auto& name : internalBenchNames()) {
    if (std::find(selected.begin(), selected.end(), name) == selected.end()) {
      names.push_back(name);
    }
  }
  return names;
}

} // namespace

TEST(FsdbInternalBenchNamesTest, prefixAndCharset) {
  const auto names = newInternalBenchNames();
  ASSERT_FALSE(names.empty());
  for (const auto& name : names) {
    EXPECT_TRUE(name.starts_with("FsdbInternal")) << name;
    EXPECT_TRUE(std::all_of(name.begin(), name.end(), [](char c) {
      return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
          (c >= '0' && c <= '9');
    })) << name;
  }
}

TEST(FsdbInternalBenchNamesTest, noSuffixCollision) {
  const auto& names = internalBenchNames();
  for (size_t a = 0; a < names.size(); ++a) {
    for (size_t b = 0; b < names.size(); ++b) {
      if (a != b) {
        EXPECT_FALSE(names[b].ends_with(names[a]))
            << names[a] << " is a suffix of " << names[b];
      }
    }
  }
}

TEST(FsdbInternalBenchNamesTest, avoidsExistingNodeRegexes) {
  for (const auto& name : newInternalBenchNames()) {
    for (const auto* reserved :
         {"VoqStats", "SystemScaleStats", "SystemScaleChurn"}) {
      EXPECT_EQ(name.find(reserved), std::string::npos)
          << name << " contains " << reserved;
    }
  }
}

TEST(FsdbInternalBenchNamesTest, manifestCoversAll) {
  const auto manifest = registeredInternalBenchMetrics();
  const auto& names = internalBenchNames();
  EXPECT_EQ(manifest.size(), names.size());
  for (const auto& name : names) {
    auto it = manifest.find(name);
    ASSERT_NE(it, manifest.end()) << name << " is not in the manifest";
    const std::set<std::string> uniqueKeys(
        it->second.begin(), it->second.end());
    EXPECT_EQ(uniqueKeys.size(), it->second.size()) << name;
    EXPECT_FALSE(uniqueKeys.contains("")) << name;
  }
  for (const auto& name : selectedServerBenchNames()) {
    auto it = manifest.find(name);
    ASSERT_NE(it, manifest.end()) << name << " is not in the manifest";
    EXPECT_TRUE(it->second.empty()) << name;
  }
}

TEST(FsdbInternalBenchLogGuardTest, setsErrAndRestores) {
  auto& db = folly::LoggerDB::get();
  db.setLevel("fboss", folly::LogLevel::DBG3);
  google::SetStderrLogging(google::GLOG_INFO);
  const auto rootLevel = db.getCategory(".")->getLevel();
  {
    InternalBenchLogGuard guard;
    EXPECT_EQ(db.getCategory(".")->getLevel(), folly::LogLevel::ERR);
    EXPECT_EQ(db.getCategory("fboss")->getLevel(), folly::LogLevel::ERR);
    EXPECT_EQ(
        db.getCategory("fboss.fsdb")->getEffectiveLevel(),
        folly::LogLevel::ERR);
    EXPECT_EQ(FLAGS_stderrthreshold, google::GLOG_ERROR);
  }
  EXPECT_EQ(db.getCategory(".")->getLevel(), rootLevel);
  EXPECT_EQ(db.getCategory("fboss")->getLevel(), folly::LogLevel::DBG3);
  EXPECT_EQ(FLAGS_stderrthreshold, google::GLOG_INFO);
}

} // namespace facebook::fboss::fsdb::test
