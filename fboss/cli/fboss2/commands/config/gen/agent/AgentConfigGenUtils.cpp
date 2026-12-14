/*
 *  Copyright (c) 2004-present, Facebook, Inc.
 *  All rights reserved.
 *
 *  This source code is licensed under the BSD-style license found in the
 *  LICENSE file in the root directory of this source tree. An additional grant
 *  of patent rights can be found in the PATENTS file in the same directory.
 *
 */

#include "fboss/cli/fboss2/commands/config/gen/agent/AgentConfigGenUtils.h"

#include <algorithm>
#include <exception>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include <folly/FileUtil.h>
#include <folly/String.h>
#include <folly/json/json.h>
#include <folly/logging/xlog.h>
#include <thrift/lib/cpp/util/EnumUtils.h>
#include <thrift/lib/cpp2/protocol/Serializer.h>

#include "fboss/agent/FbossError.h"
#include "fboss/agent/hw/switch_asics/HwAsic.h"
#include "fboss/cli/fboss2/commands/config/gen/PlatformConfigPathUtils.h"
#include "fboss/cli/fboss2/utils/ConfigFileUtils.h"
#include "fboss/configs/platforms/generic/forwarding_stack/utils/ConfigPathUtils.h"
#include "fboss/configs/platforms/generic/forwarding_stack/utils/FeatureDefaultCommandArgsUtils.h" // @manual=//fboss/configs/platforms/generic/forwarding_stack/utils:config_generation_utils
#include "fboss/configs/platforms/generic/forwarding_stack/utils/LinkTopologyUtils.h"
#include "fboss/lib/config/PlatformConfigUtils.h"
#include "fboss/lib/config/agent/AclConfigUtils.h"
#include "fboss/lib/config/agent/CoppConfigUtils.h"
#include "fboss/lib/config/agent/InterfaceConfigUtils.h"
#include "fboss/lib/config/agent/PortConfigUtils.h"
#include "fboss/lib/config/agent/SwitchSettingsConfigUtils.h"
#include "fboss/lib/config/agent/VlanConfigUtils.h"
#include "fboss/lib/platforms/PlatformDescriptor.h"
#include "fboss/lib/platforms/PlatformMappingUtils.h"

namespace facebook::fboss::configgen {
namespace fs = std::filesystem;
namespace {

constexpr std::string_view kAgentConfigFileName = "agent.conf";
constexpr std::string_view kDefaultProfileName = "default";
constexpr std::string_view kPortAssignmentFileName =
    "port_id_to_port_assignment.json";
constexpr std::string_view kPlatformDescriptorFileName =
    "platform_descriptor.json";
constexpr std::string_view kRawPlatformMappingFileName =
    "raw_platform_mapping.json";
constexpr std::string_view kSaiUserDefinedTrapArg = "sai_user_defined_trap";

constexpr std::string_view kRawAsicConfigKey = "raw_asic_config";

struct AsicConfigFile {
  fs::path path;
  cfg::AsicConfigType configType;
  std::vector<fs::path> internalInputs;
  // A vendor-provided file named by raw_asic_config instead of a generated
  // artifact.
  bool isRaw{false};
};

bool isCommandLineArgEnabled(
    const std::map<std::string, std::string>& defaultCommandLineArgs,
    std::string_view name) {
  const auto it = defaultCommandLineArgs.find(std::string(name));
  return it != defaultCommandLineArgs.end() && it->second == "true";
}

std::string normalizeAsicConfigVariant(
    std::string_view profile,
    std::optional<std::string_view> asicConfigVariant) {
  const auto variant = std::string(asicConfigVariant.value_or(profile));
  const fs::path component{variant};
  if (component.empty() || component.has_parent_path() || component == "." ||
      component == "..") {
    throw FbossError("Invalid ASIC config variant: ", variant);
  }
  return variant;
}

std::string readFile(const fs::path& path) {
  std::string contents;
  if (!folly::readFile(path.c_str(), contents)) {
    throw FbossError("Unable to read config-generation input ", path.string());
  }
  return contents;
}

std::optional<std::string> getConfigTypeName(
    const folly::dynamic& variant,
    const fs::path& metadataPath) {
  if (!variant.isObject()) {
    throw FbossError(
        "ASIC config variant in ", metadataPath.string(), " is not an object");
  }
  if (!variant.count("asic_config_params")) {
    return std::nullopt;
  }

  const auto& params = variant["asic_config_params"];
  if (!params.isObject()) {
    throw FbossError(
        "asic_config_params in ", metadataPath.string(), " is not an object");
  }
  if (!params.count("config_type")) {
    return std::nullopt;
  }
  if (!params["config_type"].isString()) {
    throw FbossError(
        "config_type in ", metadataPath.string(), " is not a string");
  }
  return params["config_type"].asString();
}

// Returns the raw ASIC config file name of a variant: the variant's own
// raw_asic_config, else the defaults' one. A null value means generated.
std::optional<std::string> getRawAsicConfigFileName(
    const folly::dynamic& metadata,
    const folly::dynamic& variant,
    const fs::path& metadataPath) {
  const folly::dynamic* value = nullptr;
  if (metadata.count("defaults") && metadata["defaults"].isObject() &&
      metadata["defaults"].count(kRawAsicConfigKey)) {
    value = &metadata["defaults"][kRawAsicConfigKey];
  }
  if (variant.isObject() && variant.count(kRawAsicConfigKey)) {
    value = &variant[kRawAsicConfigKey];
  }
  if (value == nullptr || value->isNull()) {
    return std::nullopt;
  }
  const auto fileName = value->isString() ? value->asString() : std::string();
  const fs::path component{fileName};
  if (component.empty() || component.has_parent_path() || component == "." ||
      component == "..") {
    throw FbossError(
        kRawAsicConfigKey,
        " in ",
        metadataPath.string(),
        " must be a plain file name");
  }
  return fileName;
}

std::string_view getGeneratedFileExtension(cfg::AsicConfigType configType) {
  switch (configType) {
    case cfg::AsicConfigType::KEY_VALUE_CONFIG:
    case cfg::AsicConfigType::JSON_CONFIG:
      return ".json";
    case cfg::AsicConfigType::YAML_CONFIG:
      return ".yml";
    case cfg::AsicConfigType::NONE:
      throw FbossError("ASIC config type NONE does not have a generated file");
  }
  throw FbossError("Unknown ASIC config type");
}

AsicConfigFile resolveAsicConfig(
    const PlatformConfigDirectory& platformDirectory,
    std::string_view platform,
    std::string_view asicConfigVariant,
    const std::optional<fs::path>& asicConfigFile = std::nullopt,
    const std::optional<cfg::AsicConfigType>& asicConfigType = std::nullopt) {
  if (asicConfigType && !asicConfigFile) {
    throw FbossError("ASIC config type requires an ASIC config file override");
  }
  if (asicConfigFile && !asicConfigType) {
    throw FbossError("ASIC config file override requires an ASIC config type");
  }
  if (asicConfigFile) {
    if (!fs::is_regular_file(*asicConfigFile)) {
      throw FbossError(
          "ASIC config override does not exist: ", asicConfigFile->string());
    }
    return {.path = *asicConfigFile, .configType = *asicConfigType};
  }

  const auto asicConfigDirectory =
      findPlatformConfigComponentDirectory(platformDirectory, "asic_config");
  const auto metadataFile =
      findConfigFile(asicConfigDirectory, "asic_config.json");
  if (!metadataFile) {
    throw FbossError(
        "ASIC config metadata does not exist: ",
        (asicConfigDirectory / "asic_config.json").string());
  }
  const auto& metadataPath = metadataFile->path;
  std::vector<fs::path> internalInputs;
  if (metadataFile->isInternal) {
    internalInputs.push_back(metadataPath);
  }

  const auto metadata = folly::parseJson(readFile(metadataPath));
  const auto platformName = std::string(platform);
  const auto variantName = std::string(asicConfigVariant);
  if (!metadata.isObject() || !metadata.count("platform_name") ||
      !metadata["platform_name"].isString() ||
      metadata["platform_name"].asString() != platformName) {
    throw FbossError(
        "ASIC config metadata ",
        metadataPath.string(),
        " does not describe platform '",
        platform,
        "'");
  }
  if (!metadata.count("variants") || !metadata["variants"].isObject() ||
      !metadata["variants"].count(variantName)) {
    throw FbossError(
        "ASIC config variant '",
        asicConfigVariant,
        "' does not exist for platform '",
        platform,
        "'");
  }

  std::optional<std::string> configTypeName;
  if (metadata.count("defaults")) {
    configTypeName = getConfigTypeName(metadata["defaults"], metadataPath);
  }
  if (const auto variantConfigType =
          getConfigTypeName(metadata["variants"][variantName], metadataPath)) {
    configTypeName = variantConfigType;
  }
  if (!configTypeName) {
    throw FbossError(
        "ASIC config metadata ",
        metadataPath.string(),
        " does not define config_type for variant '",
        asicConfigVariant,
        "'");
  }
  cfg::AsicConfigType configType;
  if (!apache::thrift::util::tryParseEnum(*configTypeName, &configType)) {
    throw FbossError(
        "Unsupported ASIC config type '",
        *configTypeName,
        "' in ",
        metadataPath.string());
  }

  if (const auto rawFileName = getRawAsicConfigFileName(
          metadata, metadata["variants"][variantName], metadataPath)) {
    auto rawFile = findConfigFile(asicConfigDirectory, *rawFileName);
    if (!rawFile) {
      throw FbossError(
          "Raw ASIC config does not exist: ",
          (asicConfigDirectory / *rawFileName).string());
    }
    if (rawFile->isInternal) {
      internalInputs.push_back(rawFile->path);
    }
    return {
        .path = std::move(rawFile->path),
        .configType = configType,
        .internalInputs = std::move(internalInputs),
        .isRaw = true};
  }

  auto fileName = variantName;
  fileName += getGeneratedFileExtension(configType);
  const auto generatedDirectory = asicConfigDirectory / "generated";
  auto generatedFile = findConfigFile(generatedDirectory, fileName);
  if (!generatedFile) {
    throw FbossError(
        "Generated ASIC config does not exist: ",
        (generatedDirectory / fileName).string());
  }
  if (generatedFile->isInternal) {
    internalInputs.push_back(generatedFile->path);
  }
  return {
      .path = std::move(generatedFile->path),
      .configType = configType,
      .internalInputs = std::move(internalInputs)};
}

std::map<std::string, std::string> loadKeyValueConfig(
    const std::string& contents,
    const fs::path& path) {
  const auto json = folly::parseJson(contents);
  if (!json.isObject()) {
    throw FbossError(
        "Key-value ASIC config is not a JSON object: ", path.string());
  }

  std::map<std::string, std::string> config;
  for (const auto& [key, value] : json.items()) {
    if (!key.isString() || !value.isString()) {
      throw FbossError(
          "Key-value ASIC config must contain only string values: ",
          path.string());
    }
    config.emplace(key.asString(), value.asString());
  }
  return config;
}

cfg::AsicConfigEntry loadJsonConfig(
    const std::string& contents,
    const fs::path& path) {
  cfg::AsicConfigEntry common;
  try {
    const auto json = folly::parseJson(contents);
    if (json.isObject() && json.count("common") && json["common"].isObject() &&
        json["common"].count("jsonConfig")) {
      apache::thrift::SimpleJSONSerializer::deserialize(
          folly::toJson(json["common"]), common);
      folly::parseJson(common.jsonConfig().value());
    } else {
      common.set_jsonConfig(contents);
    }
  } catch (const std::exception& error) {
    throw FbossError(
        "Invalid JSON ASIC config in ", path.string(), ": ", error.what());
  }
  return common;
}

cfg::ChipConfig loadAsicConfig(const AsicConfigFile& asicConfigFile) {
  const auto contents = readFile(asicConfigFile.path);
  cfg::AsicConfigEntry common;
  switch (asicConfigFile.configType) {
    case cfg::AsicConfigType::KEY_VALUE_CONFIG:
      if (asicConfigFile.isRaw) {
        common.set_config(
            {{asicConfigFile.path.filename().string(), contents}});
      } else {
        common.set_config(loadKeyValueConfig(contents, asicConfigFile.path));
      }
      break;
    case cfg::AsicConfigType::JSON_CONFIG:
      common = loadJsonConfig(contents, asicConfigFile.path);
      break;
    case cfg::AsicConfigType::YAML_CONFIG:
      common.set_yamlConfig(contents);
      break;
    case cfg::AsicConfigType::NONE:
      throw FbossError("ASIC config type NONE cannot be loaded");
  }

  cfg::AsicConfig asicConfig;
  asicConfig.common() = std::move(common);

  cfg::ChipConfig chipConfig;
  chipConfig.set_asicConfig(std::move(asicConfig));
  return chipConfig;
}

fs::path getGeneratedPlatformMappingArtifactPath(
    const PlatformConfigDirectory& platformDirectory,
    std::string_view fileName,
    std::optional<std::string_view> platformMappingVariant = std::nullopt) {
  auto generatedMappingDirectory =
      platformDirectory.path / "platform_mapping" / "generated";
  if (platformMappingVariant) {
    generatedMappingDirectory = platformDirectory.path / "variants" /
        std::string(*platformMappingVariant) / "platform_mapping" / "generated";
  }
  return generatedMappingDirectory / fileName;
}

void addMatchingPlatformDescriptors(
    const fs::path& platformDirectory,
    std::string_view platform,
    std::vector<std::pair<fs::path, PlatformDescriptor>>& matches) {
  for (const auto& directory :
       PlatformDescriptorRegistry::findPlatformDescriptorDirectories(
           platformDirectory.string())) {
    const auto descriptorPath = directory / kPlatformDescriptorFileName;
    auto descriptor =
        PlatformDescriptorRegistry::loadPlatformDescriptorFromFile(
            descriptorPath.string());
    const auto& modeNames = *descriptor.modeNames();
    if (std::find(modeNames.begin(), modeNames.end(), platform) !=
        modeNames.end()) {
      matches.emplace_back(descriptorPath, std::move(descriptor));
    }
  }
}

std::pair<fs::path, PlatformDescriptor> findPlatformDescriptorByDiscovery(
    const PlatformConfigDirectory& platformDirectory,
    std::string_view platform) {
  std::vector<std::pair<fs::path, PlatformDescriptor>> matches;
  addMatchingPlatformDescriptors(platformDirectory.path, platform, matches);
  if (matches.empty()) {
    throw FbossError(
        "Generated platform descriptor does not exist for platform '",
        platform,
        "'");
  }

  const auto expectedAsicType = *matches.front().second.asicType();
  const auto expectedNumSwitchAsics = *matches.front().second.numSwitchAsics();
  for (const auto& [path, descriptor] : matches) {
    if (*descriptor.asicType() != expectedAsicType ||
        *descriptor.numSwitchAsics() != expectedNumSwitchAsics) {
      throw FbossError(
          "Platform descriptors disagree on switch properties for '",
          platform,
          "'; conflicting descriptor: ",
          path.string());
    }
  }
  return std::move(matches.front());
}

std::pair<fs::path, PlatformDescriptor> resolvePlatformDescriptor(
    const PlatformConfigDirectory& platformDirectory,
    std::string_view platform,
    std::optional<std::string_view> platformMappingVariant = std::nullopt) {
  const auto descriptorPath = getGeneratedPlatformMappingArtifactPath(
      platformDirectory, kPlatformDescriptorFileName, platformMappingVariant);
  if (fs::is_regular_file(descriptorPath)) {
    auto descriptor =
        PlatformDescriptorRegistry::loadPlatformDescriptorFromFile(
            descriptorPath.string());
    return {descriptorPath, std::move(descriptor)};
  }
  if (platformMappingVariant) {
    throw FbossError(
        "Generated platform descriptor does not exist for mapping variant '",
        *platformMappingVariant,
        "'");
  }
  return findPlatformDescriptorByDiscovery(platformDirectory, platform);
}

void addDefaultProfilePortGraph(
    cfg::SwitchConfig& switchConfig,
    const PlatformMapping& platformMapping,
    const HwAsic& asic) {
  const auto& platformPorts = platformMapping.getPlatformPorts();

  const auto portGroups = utility::getSubsidiaryPortIDs(platformPorts);
  std::map<PortID, std::vector<PortID>> supportedPortGroups;
  std::set<PortID> controllingPorts;
  for (const auto& group : portGroups) {
    const auto& portEntryMapping =
        platformMapping.getPlatformPort(group.first).mapping();
    const auto portType = *portEntryMapping->portType();
    if (portType != cfg::PortType::INTERFACE_PORT &&
        portType != cfg::PortType::MANAGEMENT_PORT) {
      XLOG(WARN) << "Skipping unsupported port " << group.first << " ('"
                 << *portEntryMapping->name() << "') with type "
                 << apache::thrift::util::enumNameSafe(portType)
                 << " during default profile config generation";
      continue;
    }
    supportedPortGroups.emplace(group.first, group.second);
    controllingPorts.insert(group.first);
  }
  // A standalone default config intentionally programs only controlling
  // ports, so safe profiles may subsume unrequired subsidiary ports.
  const utility::SafeProfileSelectionOptions options{
      .asicType = asic.getAsicType(),
      .supportsAddRemovePort = true,
      .preferOpticalProfiles = true,
      .requiredPorts = std::move(controllingPorts),
  };
  const auto portProfiles =
      utility::getSafeProfileIDs(platformMapping, supportedPortGroups, options);

  const auto interfaceType = utility::getDefaultInterfaceType(asic);
  auto interfaceVlanID = utility::kInterfaceVlanIdMin;
  auto managementVlanID = utility::kManagementVlanIdMax;
  for (const auto& [portID, profileID] : portProfiles) {
    if (interfaceVlanID > managementVlanID) {
      throw FbossError("No free VLAN ID available for default port config");
    }
    const auto portType =
        *platformMapping.getPlatformPort(portID).mapping()->portType();
    int32_t vlanID;
    if (portType == cfg::PortType::MANAGEMENT_PORT) {
      // Allocate management VLANs downward to keep them separate from regular
      // interface VLANs and later low-to-high port additions.
      vlanID = managementVlanID--;
    } else {
      // Allocate regular interface VLANs upward from the low end.
      vlanID = interfaceVlanID++;
    }
    if (interfaceType == cfg::InterfaceType::PORT) {
      utility::addPortRouterInterfacePortToConfig(
          switchConfig,
          &platformMapping,
          portID,
          profileID,
          InterfaceID(vlanID));
    } else {
      utility::addRoutedPortToConfig(
          switchConfig, &platformMapping, portID, profileID, VlanID(vlanID));
    }
    if (portType == cfg::PortType::MANAGEMENT_PORT) {
      // Keep the management L3 interface logically up independently of the
      // physical port state, matching the established COOP configuration.
      auto& managementInterface = switchConfig.interfaces()->back();
      managementInterface.isVirtual() = true;
      managementInterface.isStateSyncDisabled() = true;
    }
    auto& port = switchConfig.ports()->back();
    port.state() = cfg::PortState::ENABLED;
  }

  utility::addDefaultVlan(switchConfig, asic);
  utility::addDefaultLoopbackInterface(switchConfig, asic);
}

struct LinkTopologyEndpoint {
  std::string portName;
  std::optional<std::string> peer;
  cfg::PortProfileID profile;
};

std::map<PortID, LinkTopologyEndpoint> resolveLinkTopologyEndpoints(
    const LinkTopology& topology,
    const PlatformMapping& platformMapping) {
  std::map<PortID, LinkTopologyEndpoint> endpoints;
  const auto addEndpoint = [&](const std::string& portName,
                               std::optional<std::string> peerName,
                               cfg::PortProfileID profile) {
    const auto portID = platformMapping.getPortID(portName);
    if (!endpoints
             .emplace(
                 portID,
                 LinkTopologyEndpoint{
                     .portName = portName,
                     .peer = std::move(peerName),
                     .profile = profile})
             .second) {
      throw FbossError(
          "Link topology resolves more than one endpoint to port '",
          portName,
          "'");
    }
  };

  for (const auto& link : topology) {
    addEndpoint(link.portA, link.portB, link.profile);
    if (link.portB && *link.portB != link.portA) {
      addEndpoint(*link.portB, link.portA, link.profile);
    }
  }
  return endpoints;
}

void enableTopologyPort(
    cfg::SwitchConfig& switchConfig,
    PortID portID,
    const LinkTopologyEndpoint& endpoint) {
  auto portIt = std::find_if(
      switchConfig.ports()->begin(),
      switchConfig.ports()->end(),
      [portID](const auto& port) {
        return *port.logicalID() == static_cast<int32_t>(portID);
      });
  if (portIt == switchConfig.ports()->end()) {
    throw FbossError(
        "Link topology profile application did not create port '",
        endpoint.portName,
        "'");
  }
  if (*portIt->portType() == cfg::PortType::MANAGEMENT_PORT) {
    // Routed management interfaces remain logically up independently of the
    // physical port state, matching the default port graph behavior.
    const auto managementInterface = std::find_if(
        switchConfig.interfaces()->begin(),
        switchConfig.interfaces()->end(),
        [&](const auto& interface) {
          if (interface.portID().has_value()) {
            return *interface.portID() == static_cast<int32_t>(portID);
          }
          return *interface.vlanID() == *portIt->ingressVlan();
        });
    if (managementInterface == switchConfig.interfaces()->end()) {
      throw FbossError(
          "No routed interface exists for management port '",
          endpoint.portName,
          "'");
    }
    managementInterface->isVirtual() = true;
    managementInterface->isStateSyncDisabled() = true;
  }
  portIt->state() = cfg::PortState::ENABLED;
  if (endpoint.peer) {
    portIt->expectedLLDPValues()[cfg::LLDPTag::PORT] = *endpoint.peer;
  }
}

std::string generateAgentConfigContents(
    std::string_view platform,
    std::string_view profile,
    const fs::path& fbossRoot,
    const std::optional<fs::path>& asicConfigFile,
    const std::optional<cfg::AsicConfigType>& asicConfigType,
    std::optional<std::string_view> asicConfigVariant,
    std::optional<std::string_view> linkTopologyVariant,
    std::optional<std::string_view> platformMappingVariant,
    const std::set<std::string>& explicitFeatures,
    std::optional<PlatformCPUType> platformCPUType,
    bool allowInternalInputs) {
  auto inputs = resolveAgentConfigInputs(
      fbossRoot,
      platform,
      profile,
      asicConfigFile,
      asicConfigType,
      asicConfigVariant,
      linkTopologyVariant,
      platformMappingVariant,
      platformCPUType);
  if (!allowInternalInputs && !inputs.internalInputs.empty()) {
    throw FbossError(
        "Open-source config generation declaration for '",
        platform,
        "' uses internal input ",
        inputs.internalInputs.front().string(),
        "; move the declaration to forwarding_stack/facebook/");
  }
  auto switchSettings =
      generateSwitchSettings(inputs.platformDescriptor, inputs.platformCPUType);
  const auto asic = generateHwAsic(switchSettings);
  // TODO(@joseph5wu) Only update the l2LearningMode for `default` profile. Once
  // FBOSS Agent team finishes migrating test config to use Software mode for
  // TH4/5/6, we can remove the profile limitation here
  if (inputs.profile == ConfigProfileType::DEFAULT) {
    switchSettings.l2LearningMode() = asic->getDefaultL2LearningMode();
  }
  auto defaultCommandLineArgs = generateFeatureDefaultCommandArgs(
      fbossRoot,
      ServiceType::AGENT,
      getProfileName(inputs.profile),
      *inputs.platformDescriptor.asicType(),
      asic->getAsicVendor(),
      *inputs.platformDescriptor.platformType(),
      explicitFeatures);
  auto switchConfig =
      generateSwitchConfig(inputs, *asic, defaultCommandLineArgs);
  switchConfig.switchSettings() = std::move(switchSettings);
  auto config = assembleAgentConfig(
      std::move(defaultCommandLineArgs),
      std::move(switchConfig),
      generatePlatformConfig(inputs));
  return utils::serializeToPrettyJson(config) + "\n";
}

} // namespace

bool subsumes(
    const PlatformMapping& platformMapping,
    PortID controllingPort,
    cfg::PortProfileID profile,
    PortID portID) {
  const auto subsumedPorts =
      platformMapping.getSubsumedPorts(controllingPort, profile);
  return std::find(subsumedPorts.begin(), subsumedPorts.end(), portID) !=
      subsumedPorts.end();
}

// A topology endpoint can be a subport whose controlling port is not in the
// topology, for example when a lab topology drops one link of a breakout pair.
// If the controlling port's configured profile subsumes that endpoint, move
// the controlling port to the endpoint's profile so the endpoint gets its
// lanes. The controlling port remains disabled with the other non-topology
// ports.
void addControllingPortRequests(
    const cfg::SwitchConfig& switchConfig,
    const PlatformMapping& platformMapping,
    const std::map<PortID, LinkTopologyEndpoint>& endpoints,
    std::vector<utility::PortProfileRequest>& requests) {
  std::set<PortID> narrowedControllingPorts;
  for (const auto& [portID, endpoint] : endpoints) {
    const auto controllingPort = PortID(
        *platformMapping.getPlatformPort(portID).mapping()->controllingPort());
    if (controllingPort == portID || endpoints.contains(controllingPort) ||
        narrowedControllingPorts.contains(controllingPort)) {
      continue;
    }
    const auto configuredControllingPort = std::find_if(
        switchConfig.ports()->begin(),
        switchConfig.ports()->end(),
        [controllingPort](const auto& port) {
          return *port.logicalID() == static_cast<int32_t>(controllingPort);
        });
    if (configuredControllingPort == switchConfig.ports()->end() ||
        !subsumes(
            platformMapping,
            controllingPort,
            *configuredControllingPort->profileID(),
            portID)) {
      continue;
    }

    const auto controllingName =
        platformMapping.getPortNameByPortId(controllingPort)
            .value_or(std::to_string(static_cast<uint32_t>(controllingPort)));
    const auto& supportedProfiles =
        *platformMapping.getPlatformPort(controllingPort).supportedProfiles();
    if (!supportedProfiles.contains(endpoint.profile) ||
        subsumes(platformMapping, controllingPort, endpoint.profile, portID)) {
      throw FbossError(
          "Link topology endpoint ",
          endpoint.portName,
          " requires its controlling port ",
          controllingName,
          " to leave it unsubsumed, but ",
          controllingName,
          " cannot use profile ",
          apache::thrift::util::enumNameSafe(endpoint.profile),
          " without subsuming it. Add ",
          controllingName,
          " to the link topology.");
    }
    requests.push_back(
        {.portName = controllingName, .profileID = endpoint.profile});
    narrowedControllingPorts.insert(controllingPort);
  }
}

void applyLinkTopology(
    cfg::SwitchConfig& switchConfig,
    const PlatformMapping& platformMapping,
    const LinkTopology& topology,
    cfg::InterfaceType interfaceType) {
  // Resolve every named endpoint before mutating the config so invalid or
  // ambiguous platform mappings fail without partially applying the topology.
  const auto endpoints =
      resolveLinkTopologyEndpoints(topology, platformMapping);
  std::vector<utility::PortProfileRequest> requests;
  requests.reserve(endpoints.size());
  for (const auto& [_, endpoint] : endpoints) {
    requests.push_back(
        {.portName = endpoint.portName, .profileID = endpoint.profile});
  }
  addControllingPortRequests(
      switchConfig, platformMapping, endpoints, requests);
  const auto result = utility::applyPortProfileChanges(
      switchConfig, platformMapping, requests, {}, interfaceType);
  // Profile changes can collapse a breakout group. Remove the subsumed ports
  // and their dependent VLAN/interface state before enabling the final graph.
  if (!result.subsumedPorts.empty()) {
    std::set<PortID> subsumedPortIDs;
    for (const auto& [portID, _] : result.subsumedPorts) {
      subsumedPortIDs.insert(portID);
    }
    utility::removePortsFromConfig(switchConfig, subsumedPortIDs);
  }

  // Only topology endpoints remain active. Clear any default-graph LLDP state
  // before adding peer expectations for explicitly paired endpoints.
  for (auto& port : *switchConfig.ports()) {
    port.state() = cfg::PortState::DISABLED;
    port.expectedLLDPValues()->clear();
  }
  for (const auto& [portID, endpoint] : endpoints) {
    enableTopologyPort(switchConfig, portID, endpoint);
  }
}

void assignLinkTestInterfaceIpAddresses(cfg::SwitchConfig& switchConfig) {
  // Preserve the legacy 10.0.0.0/24, 11.0.0.0/24, ... sequence until the
  // first octet reaches 224. Then wrap it to 10 and increment the second
  // octet, producing 10.1.0.0/24, 11.1.0.0/24, ... so configurations can
  // assign unique IPv4 subnets to more than 250 interfaces.
  constexpr size_t kIpv4FirstOctetStart = 10;
  constexpr size_t kIpv4OctetLimit = 224;
  constexpr size_t kIpv4FirstOctetCount =
      kIpv4OctetLimit - kIpv4FirstOctetStart;
  // IPv6 hextets are emitted as decimal digits to preserve the legacy output.
  // 9999 is the largest such value that still fits in one hexadecimal hextet.
  constexpr size_t kIpv6FirstHextetStart = 2400;
  constexpr size_t kIpv6FirstHextetLimit = 10000;
  constexpr size_t kMaxInterfaces =
      kIpv6FirstHextetLimit - kIpv6FirstHextetStart;
  if (switchConfig.interfaces()->size() > kMaxInterfaces) {
    throw FbossError(
        "Link-test interface address assignment supports at most ",
        kMaxInterfaces,
        " interfaces");
  }
  for (size_t index = 0; index < switchConfig.interfaces()->size(); ++index) {
    const auto ipv4FirstOctet =
        kIpv4FirstOctetStart + index % kIpv4FirstOctetCount;
    const auto ipv4SecondOctet = index / kIpv4FirstOctetCount;
    switchConfig.interfaces()[index].ipAddresses() = {
        std::to_string(kIpv6FirstHextetStart + index) + "::/64",
        std::to_string(ipv4FirstOctet) + "." + std::to_string(ipv4SecondOctet) +
            ".0.0/24",
    };
  }
}

cfg::AsicConfigType parseAsicConfigType(std::string_view configType) {
  if (configType == "key_value") {
    return cfg::AsicConfigType::KEY_VALUE_CONFIG;
  }
  if (configType == "json") {
    return cfg::AsicConfigType::JSON_CONFIG;
  }
  if (configType == "yaml") {
    return cfg::AsicConfigType::YAML_CONFIG;
  }
  throw FbossError(
      "Unsupported ASIC config type '",
      configType,
      "'; expected key_value, json, or yaml");
}

std::set<std::string> parseFeatureNames(std::string_view features) {
  std::vector<std::string_view> names;
  folly::split(',', features, names);
  std::set<std::string> parsed;
  for (const auto name : names) {
    const auto trimmed = folly::trimWhitespace(name);
    if (trimmed.empty()) {
      throw FbossError("Invalid feature list '", features, "': empty name");
    }
    parsed.emplace(trimmed);
  }
  return parsed;
}

cfg::AgentConfig assembleAgentConfig(
    std::map<std::string, std::string> defaultCommandLineArgs,
    cfg::SwitchConfig sw,
    cfg::PlatformConfig platform) {
  cfg::AgentConfig config;
  config.defaultCommandLineArgs() = std::move(defaultCommandLineArgs);
  config.sw() = std::move(sw);
  config.platform() = std::move(platform);
  return config;
}

cfg::PlatformConfig assemblePlatformConfig(
    cfg::ChipConfig chipConfig,
    std::map<int32_t, cfg::PortAssignment> portAssignments) {
  cfg::PlatformConfig platformConfig;
  platformConfig.chip() = std::move(chipConfig);
  platformConfig.portIdToPortAssignment() = std::move(portAssignments);
  return platformConfig;
}

fs::path findGeneratedAsicConfig(
    const fs::path& fbossRoot,
    std::string_view platform,
    std::string_view asicConfigVariant) {
  const auto platformDirectory =
      findPlatformConfigDirectory(fbossRoot, platform);
  return resolveAsicConfig(
             platformDirectory,
             platform,
             normalizeAsicConfigVariant(
                 kDefaultProfileName,
                 asicConfigVariant.empty()
                     ? std::nullopt
                     : std::optional<std::string_view>(asicConfigVariant)))
      .path;
}

fs::path findPortIdToPortAssignmentConfig(
    const fs::path& fbossRoot,
    std::string_view platform) {
  const auto descriptorPath =
      findPlatformDescriptorConfigWithDescriptor(fbossRoot, platform).first;
  const auto assignmentPath =
      descriptorPath.parent_path() / kPortAssignmentFileName;
  if (!fs::is_regular_file(assignmentPath)) {
    throw FbossError(
        "Generated ",
        kPortAssignmentFileName,
        " does not exist next to selected platform descriptor ",
        descriptorPath.string());
  }
  return assignmentPath;
}

std::pair<fs::path, PlatformDescriptor>
findPlatformDescriptorConfigWithDescriptor(
    const fs::path& fbossRoot,
    std::string_view platform,
    std::optional<std::string_view> platformMappingVariant) {
  const auto platformDirectory =
      findPlatformConfigDirectory(fbossRoot, platform);
  return resolvePlatformDescriptor(
      platformDirectory, platform, platformMappingVariant);
}

ResolvedAgentConfigInputs resolveAgentConfigInputs(
    const fs::path& fbossRoot,
    std::string_view platform,
    std::string_view profile,
    const std::optional<fs::path>& asicConfigFile,
    const std::optional<cfg::AsicConfigType>& asicConfigType,
    std::optional<std::string_view> asicConfigVariant,
    std::optional<std::string_view> linkTopologyVariant,
    std::optional<std::string_view> platformMappingVariant,
    std::optional<PlatformCPUType> platformCPUType) {
  const auto normalizedProfile = normalizeProfile(profile);
  const auto profileName = getProfileName(normalizedProfile);
  const auto normalizedAsicConfigVariant =
      normalizeAsicConfigVariant(profileName, asicConfigVariant);
  const auto platformDirectory =
      findPlatformConfigDirectory(fbossRoot, platform);
  auto [descriptorPath, descriptor] = resolvePlatformDescriptor(
      platformDirectory, platform, platformMappingVariant);
  const auto mappingDirectory = descriptorPath.parent_path();
  const auto rawMappingPath = resolveRawPlatformMappingPath(
      (mappingDirectory / kRawPlatformMappingFileName).string());
  const auto assignmentPath = mappingDirectory / kPortAssignmentFileName;
  auto portAssignments = readPortIdToPortAssignment(assignmentPath.string());
  auto platformMapping =
      std::make_unique<PlatformMapping>(reconstructPlatformMapping(
          readRawPlatformMapping(rawMappingPath), portAssignments));
  std::vector<fs::path> internalInputs;
  if (isInternalConfigPath(descriptorPath, platformDirectory.path)) {
    internalInputs.push_back(descriptorPath);
  }
  std::optional<LinkTopology> linkTopology;
  if (linkTopologyVariant) {
    const auto linkTopologyFile =
        findLinkTopologyVariant(platformDirectory.path, *linkTopologyVariant);
    if (linkTopologyFile.isInternal) {
      internalInputs.push_back(linkTopologyFile.path);
    }
    linkTopology = loadLinkTopologyCsv(linkTopologyFile.path);
  }
  const auto asicConfig = resolveAsicConfig(
      platformDirectory,
      platform,
      normalizedAsicConfigVariant,
      asicConfigFile,
      asicConfigType);
  internalInputs.insert(
      internalInputs.end(),
      asicConfig.internalInputs.begin(),
      asicConfig.internalInputs.end());
  if (asicConfigFile &&
      isInternalConfigPath(
          fs::absolute(*asicConfigFile), fs::absolute(fbossRoot))) {
    internalInputs.push_back(*asicConfigFile);
  }

  return {
      .profile = normalizedProfile,
      .platformCPUType = platformCPUType,
      .platformDescriptor = std::move(descriptor),
      .portAssignments = std::move(portAssignments),
      .platformMapping = std::move(platformMapping),
      .linkTopology = std::move(linkTopology),
      .chipConfig = loadAsicConfig(asicConfig),
      .internalInputs = std::move(internalInputs),
  };
}

std::unique_ptr<HwAsic> generateHwAsic(
    const cfg::SwitchSettings& switchSettings) {
  if (switchSettings.switchIdToSwitchInfo()->empty()) {
    throw FbossError("Switch settings do not contain switch information");
  }
  // Even for multiple NPU platforms, we should only have one AsicType
  const auto& [switchId, switchInfo] =
      *switchSettings.switchIdToSwitchInfo()->begin();
  auto asicSwitchInfo = switchInfo;
  // HwAsic stores a per-switch MAC because runtime packet handling uses it and
  // the constructor enfoces it. For config generation, we only need
  // HwAsic::isSupported() and ASIC type/vendor methods. The MAC is not relevant
  // to config generation.
  constexpr std::string_view kMockAsicMac = "02:00:00:00:00:01";
  asicSwitchInfo.switchMac() = kMockAsicMac;
  auto asic =
      HwAsic::makeAsic(switchId, asicSwitchInfo, std::nullopt, std::nullopt);
  if (!asic) {
    throw FbossError("Unable to construct HwAsic from switch settings");
  }
  return asic;
}

cfg::SwitchSettings generateSwitchSettings(
    const PlatformDescriptor& platformDescriptor,
    std::optional<PlatformCPUType> platformCPUType) {
  auto switchSettings = utility::genNpuSwitchSettingsConfig(
      *platformDescriptor.asicType(),
      *platformDescriptor.platformType(),
      platformCPUType);
  const auto expectedSwitchCount = *platformDescriptor.numSwitchAsics();
  const auto generatedSwitchCount =
      switchSettings.switchIdToSwitchInfo()->size();
  if (generatedSwitchCount != expectedSwitchCount) {
    throw FbossError(
        "Generated ",
        generatedSwitchCount,
        " NPU switch settings for a platform descriptor with ",
        expectedSwitchCount,
        " switch ASICs");
  }
  return switchSettings;
}

cfg::SwitchConfig generateSwitchConfig(
    const ResolvedAgentConfigInputs& inputs,
    const HwAsic& asic,
    const std::map<std::string, std::string>& defaultCommandLineArgs) {
  cfg::SwitchConfig switchConfig;

  // DEFAULT and LINK_TEST are standalone service configurations, so they need
  // the ASIC's ACL tables, a usable port graph and control-plane policy.
  // HW_TEST and BENCHMARK remain intentionally minimal because their test
  // fixtures construct the required switch state, including their ACL tables.
  if (inputs.profile == ConfigProfileType::DEFAULT ||
      inputs.profile == ConfigProfileType::LINK_TEST) {
    utility::setupDefaultAclTableGroups(switchConfig, asic);
    utility::addDefaultCpuQueueConfig(switchConfig, asic);
    utility::addDefaultCpuTrafficPolicyConfig(
        switchConfig,
        asic,
        isCommandLineArgEnabled(
            defaultCommandLineArgs, kSaiUserDefinedTrapArg));
    addDefaultProfilePortGraph(switchConfig, *inputs.platformMapping, asic);

    if (inputs.linkTopology) {
      applyLinkTopology(
          switchConfig,
          *inputs.platformMapping,
          *inputs.linkTopology,
          utility::getDefaultInterfaceType(asic));
    }
    // Link tests derive ECMP next hops from non-link-local interface addresses.
    if (inputs.profile == ConfigProfileType::LINK_TEST) {
      assignLinkTestInterfaceIpAddresses(switchConfig);
    }
  } else {
    utility::setupEmptyDefaultAclTableGroup(switchConfig, asic);
  }
  return switchConfig;
}

cfg::PlatformConfig generatePlatformConfig(
    const ResolvedAgentConfigInputs& inputs) {
  return assemblePlatformConfig(inputs.chipConfig, inputs.portAssignments);
}

fs::path generateAgentConfig(
    std::string_view platform,
    std::string_view profile,
    const fs::path& fbossRoot,
    const std::optional<fs::path>& outputDirectory,
    const std::optional<fs::path>& asicConfigFile,
    const std::optional<cfg::AsicConfigType>& asicConfigType,
    std::optional<std::string_view> asicConfigVariant,
    std::optional<std::string_view> platformMappingVariant,
    const std::set<std::string>& explicitFeatures,
    std::optional<PlatformCPUType> platformCPUType) {
  auto directory = utils::prepareOutputDirectory(outputDirectory);
  auto outputPath = directory / kAgentConfigFileName;
  utils::writeFileWithoutOverwrite(
      outputPath,
      generateAgentConfigContents(
          platform,
          profile,
          fbossRoot,
          asicConfigFile,
          asicConfigType,
          asicConfigVariant,
          std::nullopt,
          platformMappingVariant,
          explicitFeatures,
          platformCPUType,
          true));
  return outputPath;
}

std::string generateAgentConfigForManifest(
    const ConfigGenerationRequest& request) {
  if (request.service != ServiceType::AGENT) {
    throw FbossError("Agent config generator received a non-Agent request");
  }
  return generateAgentConfigContents(
      request.platform,
      request.profile,
      request.fbossRoot,
      request.asicConfigFile,
      request.asicConfigType,
      request.asicConfigVariant
          ? std::optional<std::string_view>(*request.asicConfigVariant)
          : std::nullopt,
      request.linkTopologyVariant
          ? std::optional<std::string_view>(*request.linkTopologyVariant)
          : std::nullopt,
      request.platformMappingVariant
          ? std::optional<std::string_view>(*request.platformMappingVariant)
          : std::nullopt,
      request.features,
      request.platformCPUType,
      request.internal);
}

} // namespace facebook::fboss::configgen
