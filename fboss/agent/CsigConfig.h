// Copyright (c) Meta Platforms, Inc. and affiliates.

#pragma once

#include "fboss/agent/gen-cpp2/switch_config_types.h"

namespace facebook::fboss {

void validateCsigConfig(const cfg::CsigConfig& config);

} // namespace facebook::fboss
