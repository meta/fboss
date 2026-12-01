// Copyright (c) Meta Platforms, Inc. and affiliates.

// Micas M2-W6940-64OC (TH5, 64x OSFP + 2x SFP28) BSP mapping for qsfp_service.

#pragma once

#include "fboss/lib/bsp/BspPlatformMapping.h"

namespace facebook::fboss {

class M2w694064ocBspPlatformMapping : public BspPlatformMapping {
 public:
  M2w694064ocBspPlatformMapping();
  explicit M2w694064ocBspPlatformMapping(const std::string& platformMappingStr);
};

} // namespace facebook::fboss
