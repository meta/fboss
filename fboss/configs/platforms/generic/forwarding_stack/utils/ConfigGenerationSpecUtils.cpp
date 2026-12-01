/*
 *  Copyright (c) Meta Platforms, Inc. and affiliates.
 *  All rights reserved.
 *
 *  This source code is licensed under the BSD-style license found in the
 *  LICENSE file in the root directory of this source tree. An additional grant
 *  of patent rights can be found in the PATENTS file in the same directory.
 *
 */

#include "fboss/configs/platforms/generic/forwarding_stack/utils/ConfigGenerationSpecUtils.h"

#include <algorithm>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include <folly/FileUtil.h>
#include <folly/String.h>
#include <folly/json/json.h>
#include <thrift/lib/cpp/util/EnumUtils.h>

#include "fboss/agent/FbossError.h"
#include "fboss/configs/platforms/generic/forwarding_stack/utils/ConfigPathUtils.h"
#include "fboss/configs/platforms/generic/forwarding_stack/utils/ThriftConfigUtils.h"

namespace facebook::fboss::configgen {
namespace fs = std::filesystem;
namespace {

constexpr std::string_view kConfigGenerationFile = "config_generation.json";

template <typename Enum>
int64_t parseEnumName(const folly::dynamic& value, std::string_view field) {
  if (!value.isString()) {
    throw FbossError(field, " must use a Thrift enum name");
  }
  return thriftEnumToInt(parseThriftEnumName<Enum>(value.asString(), field));
}

void normalizeOptionEnumNames(folly::dynamic& option) {
  if (const auto profileIt = option.find("profile");
      profileIt != option.items().end()) {
    profileIt->second =
        parseEnumName<ConfigProfileType>(profileIt->second, "profile");
  }
  if (const auto cpuTypeIt = option.find("platformCPUType");
      cpuTypeIt != option.items().end()) {
    cpuTypeIt->second =
        parseEnumName<PlatformCPUType>(cpuTypeIt->second, "platformCPUType");
  }
  const auto overrideIt = option.find("asicConfigOverride");
  if (overrideIt == option.items().end() || !overrideIt->second.isObject()) {
    return;
  }
  if (const auto typeIt = overrideIt->second.find("asicConfigType");
      typeIt != overrideIt->second.items().end()) {
    typeIt->second =
        parseEnumName<cfg::AsicConfigType>(typeIt->second, "asicConfigType");
  }
}

// SimpleJSON encodes enums as integers. Keep checked-in declarations readable
// by accepting only enum names at their boundary, then convert those names
// before deserializing into the strongly typed Thrift model.
std::string normalizeConfigEnumNames(std::string_view contents) {
  auto config = folly::parseJson(contents);
  if (!config.isObject()) {
    return folly::toJson(config);
  }
  const auto servicesIt = config.find("serviceToOptions");
  if (servicesIt == config.items().end() || !servicesIt->second.isObject()) {
    return folly::toJson(config);
  }

  folly::dynamic normalizedServices = folly::dynamic::object();
  for (const auto& [serviceName, rawOptions] : servicesIt->second.items()) {
    const auto service = parseEnumName<ServiceType>(serviceName, "service");
    auto options = rawOptions;
    if (options.isArray()) {
      for (auto& option : options) {
        if (option.isObject()) {
          normalizeOptionEnumNames(option);
        }
      }
    }
    normalizedServices[std::to_string(service)] = std::move(options);
  }
  servicesIt->second = std::move(normalizedServices);
  return folly::toJson(config);
}

void validateAsicConfigOverride(
    const AsicConfigOverrideOption& asicConfigOverride,
    bool hasAsicConfigVariant) {
  if (hasAsicConfigVariant) {
    throw FbossError(
        "Config option asicConfigOverride cannot be combined with asicConfigVariant");
  }
  const fs::path path{*asicConfigOverride.asicConfigFile()};
  if (path.empty()) {
    throw FbossError(
        "Config option asicConfigOverride.asicConfigFile is empty");
  }
  if (*asicConfigOverride.asicConfigType() == cfg::AsicConfigType::NONE) {
    throw FbossError(
        "Config option asicConfigOverride.asicConfigType is required");
  }
  validateThriftEnum(
      *asicConfigOverride.asicConfigType(),
      "Config option asicConfigOverride.asicConfigType");
  if (!*asicConfigOverride.relativeToFbossRoot()) {
    if (!path.is_absolute()) {
      throw FbossError(
          "Config option asicConfigOverride.asicConfigFile must be absolute "
          "when relativeToFbossRoot is false: ",
          path.string());
    }
    return;
  }
  if (path.is_absolute() ||
      std::find(path.begin(), path.end(), fs::path("..")) != path.end()) {
    throw FbossError(
        "Config option asicConfigOverride.asicConfigFile must be relative to "
        "the FBOSS root: ",
        path.string());
  }
}

void validateSpec(const ConfigGenerationSpec& spec) {
  if (spec.serviceToOptions()->empty()) {
    throw FbossError("Config generation declaration has no service options");
  }

  for (const auto& [service, options] : *spec.serviceToOptions()) {
    validateThriftEnum(service, "Target service");
    if (options.empty()) {
      throw FbossError(
          "Config generation declaration has no options for service ",
          apache::thrift::util::enumNameSafe(service));
    }

    std::set<std::pair<ConfigProfileType, std::optional<std::string>>>
        uniqueOptions;
    for (const auto& option : options) {
      const auto profile = *option.profile();
      validateThriftEnum(profile, "Config profile");
      if (const auto cpuType = option.platformCPUType().to_optional()) {
        validateThriftEnum(*cpuType, "Platform CPU type");
      }
      const auto variant = option.variant().to_optional();
      if (variant && variant->empty()) {
        throw FbossError("Config option variant must not be empty");
      }
      const auto asicConfigVariant = option.asicConfigVariant().to_optional();
      if (asicConfigVariant && asicConfigVariant->empty()) {
        throw FbossError("Config option asicConfigVariant must not be empty");
      }
      const auto linkTopologyVariant =
          option.linkTopologyVariant().to_optional();
      if (linkTopologyVariant && linkTopologyVariant->empty()) {
        throw FbossError("Config option linkTopologyVariant must not be empty");
      }
      const auto platformMappingVariant =
          option.platformMappingVariant().to_optional();
      if (platformMappingVariant && platformMappingVariant->empty()) {
        throw FbossError(
            "Config option platformMappingVariant must not be empty");
      }
      if (const auto& asicConfigOverride = option.asicConfigOverride()) {
        validateAsicConfigOverride(
            *asicConfigOverride, asicConfigVariant.has_value());
      }
      if (const auto& features = option.features()) {
        if (features->empty()) {
          throw FbossError("Config option features must not be empty");
        }
        if (features->contains("")) {
          throw FbossError(
              "Config option features must not contain an empty name");
        }
      }
      if (!uniqueOptions.emplace(profile, variant).second) {
        throw FbossError(
            "Duplicate config option for ",
            apache::thrift::util::enumNameSafe(service),
            ", and ",
            apache::thrift::util::enumNameSafe(profile));
      }
    }
  }
}

PlatformType getPlatformType(std::string_view platformName) {
  auto enumName = "PLATFORM_" + std::string(platformName);
  folly::toUpperAscii(enumName);
  const auto platform =
      parseThriftEnumName<PlatformType>(enumName, "platform directory");
  if (getPlatformName(platform) != platformName) {
    throw FbossError(
        "Platform directory name is not canonical: ", platformName);
  }
  return platform;
}

} // namespace

std::string getPlatformName(PlatformType platform) {
  auto name = std::string(apache::thrift::util::enumNameSafe(platform));
  constexpr std::string_view kPlatformPrefix = "PLATFORM_";
  if (!name.starts_with(kPlatformPrefix)) {
    throw FbossError("Invalid PlatformType name: ", name);
  }
  name.erase(0, kPlatformPrefix.size());
  folly::toLowerAscii(name);
  return name;
}

ConfigGenerationSpec parseConfigGenerationSpec(std::string_view contents) {
  auto spec = parseStrictSimpleJson<ConfigGenerationSpec>(
      normalizeConfigEnumNames(contents));
  validateSpec(spec);
  return spec;
}

ConfigGenerationTarget loadConfigGenerationTarget(
    const fs::path& platformDirectory) {
  const auto forwardingStackDirectory = platformDirectory / "forwarding_stack";
  const auto declaration =
      findConfigFile(forwardingStackDirectory, kConfigGenerationFile);
  if (!declaration) {
    throw FbossError(
        "Config generation declaration does not exist in ",
        forwardingStackDirectory.string());
  }
  std::string contents;
  if (!folly::readFile(declaration->path.c_str(), contents)) {
    throw FbossError(
        "Unable to read config generation declaration from ",
        declaration->path.string());
  }

  try {
    return {
        .platform = getPlatformType(platformDirectory.filename().string()),
        .platformDirectory = platformDirectory,
        .spec = parseConfigGenerationSpec(contents),
        .isInternal = declaration->isInternal,
    };
  } catch (const std::exception& error) {
    throw FbossError(
        "Unable to parse config generation declaration from ",
        declaration->path.string(),
        ": ",
        error.what());
  }
}

std::vector<ConfigGenerationTarget> loadConfigGenerationTargets(
    const fs::path& fbossRoot) {
  const auto platformsDirectory = fbossRoot / "configs" / "platforms";
  if (!fs::is_directory(platformsDirectory)) {
    throw FbossError(
        "Platform config directory does not exist: ",
        platformsDirectory.string());
  }

  std::vector<fs::path> platformDirectories;
  for (const auto& vendorEntry : fs::directory_iterator(platformsDirectory)) {
    if (!vendorEntry.is_directory() ||
        vendorEntry.path().filename() == "generic") {
      continue;
    }
    for (const auto& platformEntry :
         fs::directory_iterator(vendorEntry.path())) {
      if (platformEntry.is_directory() &&
          findConfigFile(
              platformEntry.path() / "forwarding_stack",
              kConfigGenerationFile)) {
        platformDirectories.push_back(platformEntry.path());
      }
    }
  }
  std::sort(platformDirectories.begin(), platformDirectories.end());

  std::vector<ConfigGenerationTarget> targets;
  std::set<PlatformType> platforms;
  for (const auto& platformDirectory : platformDirectories) {
    auto target = loadConfigGenerationTarget(platformDirectory);
    if (!platforms.insert(target.platform).second) {
      throw FbossError(
          "Duplicate config generation target for ",
          apache::thrift::util::enumNameSafe(target.platform));
    }
    targets.push_back(std::move(target));
  }
  if (targets.empty()) {
    throw FbossError("No platform config generation declarations found");
  }
  return targets;
}

} // namespace facebook::fboss::configgen
