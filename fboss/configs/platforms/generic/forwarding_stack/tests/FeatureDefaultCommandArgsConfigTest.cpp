/*
 *  Copyright (c) Meta Platforms, Inc. and affiliates.
 *  All rights reserved.
 *
 *  This source code is licensed under the BSD-style license found in the
 *  LICENSE file in the root directory of this source tree. An additional grant
 *  of patent rights can be found in the PATENTS file in the same directory.
 *
 */

#include <exception>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <gtest/gtest.h>
#include <thrift/lib/cpp/util/EnumUtils.h>

#include "fboss/configs/platforms/generic/forwarding_stack/utils/FeatureDefaultCommandArgsUtils.h"

namespace facebook::fboss::configgen {
namespace {

TEST(FeatureDefaultCommandArgsConfigTest, ParsesAndResolvesConditions) {
  const auto config = parseFeatureDefaultCommandArgsConfig(
      R"({"profileDefaultArgs":{"default":{"profile_arg":"profile_value"}},"features":{"matching_feature":{"args":{"feature_arg":"feature_value"},"autoEnableWhen":[{"configProfiles":{"included":["default"]},"asicTypes":{"included":["ASIC_TYPE_TOMAHAWK5"]},"platforms":{"included":["PLATFORM_WEDGE800BACT"]}},{"configProfiles":{"included":["link_test"]},"platforms":{"included":["PLATFORM_MONTBLANC"]}}]},"excluded_feature":{"args":{"excluded_arg":"excluded_value"},"autoEnableWhen":[{"platforms":{"excluded":["PLATFORM_WEDGE800BACT"]}}]},"explicit_only":{"args":{"explicit_arg":"explicit_value"}}}})");

  EXPECT_EQ(
      config.profileDefaultArgs()->at("default").at("profile_arg"),
      "profile_value");
  EXPECT_TRUE(config.features()->contains("matching_feature"));

  const auto resolved = resolveFeatureDefaultCommandArgs(
      config,
      "default",
      cfg::AsicType::ASIC_TYPE_TOMAHAWK5,
      std::nullopt,
      PlatformType::PLATFORM_WEDGE800BACT);
  const std::map<std::string, std::string> expected{
      {"feature_arg", "feature_value"},
      {"profile_arg", "profile_value"},
  };
  EXPECT_EQ(resolved, expected);

  const std::map<std::string, std::string> alternativeExpected{
      {"excluded_arg", "excluded_value"},
      {"feature_arg", "feature_value"},
  };
  EXPECT_EQ(
      resolveFeatureDefaultCommandArgs(
          config,
          "link_test",
          std::nullopt,
          std::nullopt,
          PlatformType::PLATFORM_MONTBLANC),
      alternativeExpected);
}

TEST(FeatureDefaultCommandArgsConfigTest, ResolvesAsicVendorConditions) {
  const auto config = parseFeatureDefaultCommandArgsConfig(
      R"({"profileDefaultArgs":{"default":{"profile_arg":"profile_value"}},"features":{"bcm_only":{"args":{"bcm_arg":"true"},"autoEnableWhen":[{"configProfiles":{"included":["default"]},"asicVendors":{"included":["ASIC_VENDOR_BCM"]}}]},"not_tajo":{"args":{"not_tajo_arg":"true"},"autoEnableWhen":[{"asicVendors":{"excluded":["ASIC_VENDOR_TAJO"]}}]}}})");

  struct TestCase {
    std::string_view profile;
    std::optional<cfg::AsicVendor> asicVendor;
    std::map<std::string, std::string> expected;
  };
  const std::vector<TestCase> testCases{
      {"default",
       cfg::AsicVendor::ASIC_VENDOR_BCM,
       {{"bcm_arg", "true"},
        {"not_tajo_arg", "true"},
        {"profile_arg", "profile_value"}}},
      {"default",
       cfg::AsicVendor::ASIC_VENDOR_TAJO,
       {{"profile_arg", "profile_value"}}},
      {"default",
       cfg::AsicVendor::ASIC_VENDOR_CHENAB,
       {{"not_tajo_arg", "true"}, {"profile_arg", "profile_value"}}},
      {"default", std::nullopt, {{"profile_arg", "profile_value"}}},
      {"hw_test", cfg::AsicVendor::ASIC_VENDOR_BCM, {{"not_tajo_arg", "true"}}},
  };
  for (const auto& testCase : testCases) {
    SCOPED_TRACE(
        std::string(testCase.profile) + " " +
        (testCase.asicVendor
             ? apache::thrift::util::enumNameSafe(*testCase.asicVendor)
             : "no vendor"));
    EXPECT_EQ(
        resolveFeatureDefaultCommandArgs(
            config,
            testCase.profile,
            std::nullopt,
            testCase.asicVendor,
            PlatformType::PLATFORM_WEDGE800BACT),
        testCase.expected);
  }
}

TEST(FeatureDefaultCommandArgsConfigTest, CommentDoesNotAffectResolution) {
  const auto config = parseFeatureDefaultCommandArgsConfig(
      R"({"features":{"documented_feature":{"args":{"feature_arg":"feature_value"},"autoEnableWhen":[{"configProfiles":{"included":["link_test"]},"comment":"Explain this enablement decision."}]}}})");

  EXPECT_EQ(
      config.features()
          ->at("documented_feature")
          .autoEnableWhen()
          ->at(0)
          .comment()
          .value(),
      "Explain this enablement decision.");
  const std::map<std::string, std::string> expected{
      {"feature_arg", "feature_value"},
  };
  EXPECT_EQ(
      resolveFeatureDefaultCommandArgs(
          config,
          "link_test",
          std::nullopt,
          std::nullopt,
          PlatformType::PLATFORM_MONTBLANC),
      expected);
}

TEST(FeatureDefaultCommandArgsConfigTest, RejectsInvalidConfigs) {
  const std::vector<std::string_view> invalidConfigs{
      R"({"profileDefaultArgs":[],"features":{}})",
      R"({"profileDefaultArgs":{},"features":{"feature":{"args":{"foo":"true"},"autoEnabledWhen":[{"configProfiles":{"included":["hw_test"]}}]}}})",
      R"({"profileDefaultArgs":{},"features":{"feature":{"args":{"foo":"true"},"autoEnableWhen":[]}}})",
      R"({"profileDefaultArgs":{},"features":{"feature":{"args":{"foo":"true"},"autoEnableWhen":[{}]}}})",
      R"({"features":{"feature":{"args":{"foo":"true"},"autoEnableWhen":[{"asicTypes":{"included":["TOMAHAWK5"]}}]}}})",
      R"({"features":{"feature":{"args":{"foo":"true"},"autoEnableWhen":[{"platforms":{"included":["wedge800bact"]}}]}}})",
      R"({"features":{"feature":{"args":{"foo":"true"},"autoEnableWhen":[{"asicVendors":{"included":["BCM"]}}]}}})",
      R"({"features":{"feature":{"args":{"foo":"true"},"autoEnableWhen":[{"asicVendors":{}}]}}})",
  };

  for (const auto config : invalidConfigs) {
    EXPECT_THROW(parseFeatureDefaultCommandArgsConfig(config), std::exception)
        << config;
  }
}

} // namespace
} // namespace facebook::fboss::configgen
