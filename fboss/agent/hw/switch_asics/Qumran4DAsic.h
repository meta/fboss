// Copyright 2004-present Facebook. All Rights Reserved.

#pragma once

#include <optional>
#include <utility>
#include "fboss/agent/hw/switch_asics/Jericho3Asic.h"

namespace facebook::fboss {

class Qumran4DAsic : public Jericho3Asic {
 public:
  Qumran4DAsic(
      std::optional<int64_t> switchId,
      cfg::SwitchInfo switchInfo,
      std::optional<cfg::SdkVersion> sdkVersion = std::nullopt)
      : Jericho3Asic(switchId, std::move(switchInfo), std::move(sdkVersion)) {}

  bool isSupported(Feature) const override;

  cfg::AsicType getAsicType() const override {
    return cfg::AsicType::ASIC_TYPE_QUMRAN4D;
  }

  cfg::PortSpeed getMaxPortSpeed() const override {
    return cfg::PortSpeed::EIGHTHUNDREDG;
  }

  uint32_t getNumCores() const override {
    return 8;
  }

  uint32_t getNumDies() const override {
    return 2;
  }

  // ECMP members are FECs in the first FEC hierarchy; there is no separate
  // member table. With the Elastic-Balanced MDB profile (qumran4d.json) that
  // hierarchy holds FECs 32768..196607.
  std::optional<uint32_t> getMaxEcmpMembers() const override {
    return 163840;
  }
  std::optional<uint32_t> getMaxEcmpGroups() const override;

  std::vector<InternalSystemPortConfig> getInternalSystemPortConfig(
      const CpuPortCoreAndPortIndex& cpuPortsCoreAndPortIdx) const override;
};

} // namespace facebook::fboss
