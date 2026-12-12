/*
 *  Copyright (c) Meta Platforms, Inc. and affiliates.
 *  All rights reserved.
 *
 *  This source code is licensed under the BSD-style license found in the
 *  LICENSE file in the root directory of this source tree. An additional grant
 *  of patent rights can be found in the PATENTS file in the same directory.
 */

#include "fboss/lib/config_loader/ConfigLoader.h"

#include <filesystem>
#include <string>
#include <string_view>

#include <folly/FileUtil.h>
#include <folly/testing/TestUtil.h>
#include <gtest/gtest.h>

#include "fboss/agent/FbossError.h"
#include "fboss/fsdb/if/gen-cpp2/fsdb_config_types.h"

namespace facebook::fboss::config {
namespace {

TEST(ConfigLoaderTest, UsesResolvedFileAndItsSidecar) {
  const folly::test::TemporaryDirectory temp;
  const std::filesystem::path directory(temp.path().string());
  const auto published = directory / "generation" / "fsdb.json";
  const auto current = directory / "current";
  const std::string contents =
      R"({"subscribers":{"sample":{"numExpectedSubscriptions":2}}})";
  std::filesystem::create_directory(published.parent_path());
  ASSERT_TRUE(folly::writeFile(contents, published.c_str()));
  std::filesystem::create_symlink(
      published.lexically_relative(directory), current);
  ASSERT_TRUE(
      folly::writeFile(
          folly::StringPiece(R"({"tags":{"release":"r42"}})"),
          (published.string() + ".provenance").c_str()));
  ASSERT_TRUE(
      folly::writeFile(
          folly::StringPiece(R"({"tags":{"release":"other"}})"),
          (current.string() + ".provenance").c_str()));

  const auto loaded = ConfigLoader::load<fsdb::Config>(current);
  EXPECT_EQ(loaded.contents, contents);
  EXPECT_EQ(
      *loaded.file.path(), std::filesystem::canonical(published).string());
  EXPECT_EQ(
      *loaded.file.fingerprint(),
      "289340d62667207c83c89c91e0285799ca72cbdf42bb336110d183a90fc6872f");
  ASSERT_TRUE(loaded.file.provenance().has_value());
  EXPECT_EQ(loaded.file.provenance()->tags()->at("release"), "r42");
  const auto& subscriber = loaded.config.subscribers()->at("sample");
  EXPECT_EQ(*subscriber.numExpectedSubscriptions(), 2);
  EXPECT_FALSE(subscriber.expectedSubscriptionType().has_value());

  ASSERT_TRUE(std::filesystem::remove(published.string() + ".provenance"));
  EXPECT_FALSE(
      ConfigLoader::load<fsdb::Config>(current).file.provenance().has_value());
}

TEST(ConfigLoaderTest, ReadsConfigsWithUnknownNestedFields) {
  const folly::test::TemporaryDirectory temp;
  const auto path = std::filesystem::path(temp.path().string()) / "fsdb.json";
  constexpr std::string_view contents =
      R"({"subscribers":{"sample":{"numExpectedSubscriptions":2,"unexpected":true,"expectedSubscriptionType":null}}})";
  ASSERT_TRUE(folly::writeFile(contents, path.c_str()));

  const auto loaded = ConfigLoader::load<fsdb::Config>(path);
  EXPECT_EQ(loaded.contents, contents);
  const auto& subscriber = loaded.config.subscribers()->at("sample");
  EXPECT_EQ(*subscriber.numExpectedSubscriptions(), 2);
  EXPECT_FALSE(subscriber.expectedSubscriptionType().has_value());
}

TEST(ConfigLoaderTest, RejectsConfigErrorsAndIgnoresUnreadableSidecars) {
  const folly::test::TemporaryDirectory temp;
  const std::filesystem::path directory(temp.path().string());
  const auto path = directory / "fsdb.json";
  EXPECT_THROW(ConfigLoader::load<fsdb::Config>(path), ConfigFileReadError);
  EXPECT_THROW(
      ConfigLoader::load<fsdb::Config>(directory), ConfigFileReadError);

  ASSERT_TRUE(folly::writeFile(std::string_view("{"), path.c_str()));
  EXPECT_THROW(ConfigLoader::load<fsdb::Config>(path), FbossError);

  ASSERT_TRUE(folly::writeFile(std::string_view("{}"), path.c_str()));
  const auto sidecar = path.string() + ".provenance";
  ASSERT_TRUE(std::filesystem::create_directory(sidecar));

  const auto loaded = ConfigLoader::load<fsdb::Config>(path);
  EXPECT_EQ(loaded.contents, "{}");
  EXPECT_EQ(*loaded.file.path(), std::filesystem::canonical(path).string());
  EXPECT_FALSE(loaded.file.provenance().has_value());
}

TEST(ConfigLoaderTest, FingerprintsTheBytesGivenToTheSelectedParser) {
  const folly::test::TemporaryDirectory temp;
  const auto path = std::filesystem::path(temp.path().string()) / "fsdb.json";
  constexpr std::string_view contents = "{}";
  ASSERT_TRUE(folly::writeFile(contents, path.c_str()));
  const auto loaded =
      ConfigLoader::load<fsdb::Config>(path, [&](std::string_view input) {
        EXPECT_EQ(input, contents);
        fsdb::Config config;
        config.defaultCommandLineArgs()->emplace("sample", "selected");
        return config;
      });
  EXPECT_EQ(loaded.config.defaultCommandLineArgs()->at("sample"), "selected");
  EXPECT_EQ(loaded.contents, contents);
  EXPECT_EQ(
      *loaded.file.fingerprint(),
      "44136fa355b3678a1146ad16f7e8649e94fb4fc21fe77e8310c060f61caaff8a");
}

} // namespace
} // namespace facebook::fboss::config
