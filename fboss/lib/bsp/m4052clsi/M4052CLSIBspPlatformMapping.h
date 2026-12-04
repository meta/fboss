// Copyright (c) Meta Platforms, Inc. and affiliates.

#pragma once

#include "fboss/lib/bsp/BspPlatformMapping.h"

namespace facebook {
namespace fboss {

class M4052CLSIBspPlatformMapping : public BspPlatformMapping {
 public:
  M4052CLSIBspPlatformMapping();
  explicit M4052CLSIBspPlatformMapping(const std::string& platformMappingStr);
};

} // namespace fboss
} // namespace facebook
