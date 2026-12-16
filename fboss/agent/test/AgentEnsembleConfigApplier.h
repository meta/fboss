// Copyright (c) Meta Platforms, Inc. and affiliates.

#pragma once

#include <string>

#include "fboss/agent/gen-cpp2/agent_config_types.h"
#include "fboss/agent/gen-cpp2/switch_config_types.h"

namespace facebook::fboss {

class SwSwitch;

// Horizon mode needs ConfigManager, not the ensemble, to own the agent config.
class AgentEnsembleConfigApplier {
 public:
  virtual ~AgentEnsembleConfigApplier() = default;

  virtual void writeConfig(
      const cfg::AgentConfig& config,
      const std::string& fileName) = 0;
  virtual void activateConfig(
      SwSwitch& sw,
      const cfg::SwitchConfig& config) = 0;
};

class NativeConfigApplier : public AgentEnsembleConfigApplier {
 public:
  void writeConfig(const cfg::AgentConfig& config, const std::string& fileName)
      override;
  void activateConfig(SwSwitch& sw, const cfg::SwitchConfig& config) override;
};

void dumpAgentConfig(
    const cfg::AgentConfig& config,
    const std::string& fileName);

} // namespace facebook::fboss
