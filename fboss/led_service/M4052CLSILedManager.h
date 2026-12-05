// Copyright (c) Meta Platforms, Inc. and affiliates.
#pragma once

#include "fboss/led_service/M4052ACTMLedManager.h"

namespace facebook::fboss {

class M4052CLSILedManager : public M4052ACTMLedManager {
 public:
  M4052CLSILedManager();
};

} // namespace facebook::fboss
