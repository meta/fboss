// Copyright (c) Meta Platforms, Inc. and affiliates.

#include "fboss/agent/test/AgentEnsembleConfigApplier.h"

#include <thrift/lib/cpp2/protocol/Serializer.h>

#include "fboss/agent/AgentConfig.h"
#include "fboss/agent/SwSwitch.h"

namespace facebook::fboss {

void dumpAgentConfig(
    const cfg::AgentConfig& config,
    const std::string& fileName) {
  AgentConfig(
      config,
      apache::thrift::SimpleJSONSerializer::serialize<std::string>(config))
      .dumpConfig(fileName);
}

void NativeConfigApplier::writeConfig(
    const cfg::AgentConfig& config,
    const std::string& fileName) {
  dumpAgentConfig(config, fileName);
}

void NativeConfigApplier::activateConfig(
    SwSwitch& sw,
    const cfg::SwitchConfig& config) {
  sw.applyConfig("applying new config", config);
}

} // namespace facebook::fboss
