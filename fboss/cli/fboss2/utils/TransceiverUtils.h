// (c) Meta Platforms, Inc. and affiliates. Confidential and proprietary.

#pragma once

#include <string>

#include "fboss/qsfp_service/if/gen-cpp2/transceiver_types.h"

namespace facebook::fboss::utils {

// Name of the compliance code set in a MediaInterfaceUnion, or "UNKNOWN".
std::string mediaInterfaceName(const MediaInterfaceUnion& media);

} // namespace facebook::fboss::utils
