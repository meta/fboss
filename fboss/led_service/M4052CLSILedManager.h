// Copyright (c) Meta Platforms, Inc. and affiliates.
#pragma once

#include "fboss/led_service/BspLedManager.h"

namespace facebook::fboss {

class M4052CLSILedManager : public BspLedManager {
 public:
  M4052CLSILedManager();
};

} // namespace facebook::fboss
