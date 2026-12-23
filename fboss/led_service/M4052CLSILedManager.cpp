// Copyright (c) Meta Platforms, Inc. and affiliates.

#include "fboss/led_service/M4052CLSILedManager.h"
#include "fboss/lib/bsp/m4052clsi/M4052CLSIBspPlatformMapping.h"

namespace facebook::fboss {

M4052CLSILedManager::M4052CLSILedManager() {
  init<M4052CLSIBspPlatformMapping>(PlatformType::PLATFORM_M4052CLSI);
}

} // namespace facebook::fboss
