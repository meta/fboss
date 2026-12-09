/*
 *  Copyright (c) Meta Platforms, Inc. and affiliates.
 *  All rights reserved.
 *
 *  This source code is licensed under the BSD-style license found in the
 *  LICENSE file in the root directory of this source tree. An additional grant
 *  of patent rights can be found in the PATENTS file in the same directory.
 *
 */
#pragma once

#include <filesystem>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>

#include "fboss/agent/gen-cpp2/switch_config_types.h"
#include "fboss/configs/platforms/generic/forwarding_stack/gen-cpp2/config_generation_types.h"
#include "fboss/configs/platforms/generic/forwarding_stack/gen-cpp2/feature_default_command_args_types.h"
#include "fboss/lib/if/gen-cpp2/fboss_common_types.h"

namespace facebook::fboss::configgen {

// Parses JSON into the shared Thrift model and rejects unknown fields, invalid
// field types, and semantic errors. This entry point is also used by the
// checked-in config validation test.
FeatureDefaultCommandArgsConfig parseFeatureDefaultCommandArgsConfig(
    std::string_view contents);

// Loads and parses the config associated with serviceType from fbossRoot.
FeatureDefaultCommandArgsConfig loadFeatureDefaultCommandArgsConfig(
    const std::filesystem::path& fbossRoot,
    ServiceType serviceType);

// Combines defaults for profile with every automatically enabled feature whose
// configured profile, ASIC type, ASIC vendor, and platform conditions all
// match. A missing ASIC type or vendor does not match a condition on it.
// Features named in explicitFeatures are enabled regardless of their
// autoEnableWhen conditions, including explicit-only features; unknown names
// are rejected. Conflicting argument values are rejected.
std::map<std::string, std::string> resolveFeatureDefaultCommandArgs(
    const FeatureDefaultCommandArgsConfig& config,
    std::string_view profile,
    std::optional<cfg::AsicType> asicType,
    std::optional<cfg::AsicVendor> asicVendor,
    PlatformType platformType,
    const std::set<std::string>& explicitFeatures = {});

// Convenience entry point that loads the service config and resolves its
// command-line arguments for one config-generation request.
std::map<std::string, std::string> generateFeatureDefaultCommandArgs(
    const std::filesystem::path& fbossRoot,
    ServiceType serviceType,
    std::string_view profile,
    std::optional<cfg::AsicType> asicType,
    std::optional<cfg::AsicVendor> asicVendor,
    PlatformType platformType,
    const std::set<std::string>& explicitFeatures = {});

} // namespace facebook::fboss::configgen
