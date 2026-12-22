// Copyright (c) Meta Platforms, Inc. and affiliates.

#pragma once

#include <functional>
#include <optional>

#include <folly/json/dynamic.h>

#include "fboss/cli/fboss2/commands/show/interface/transceiver/gen-cpp2/model_types.h"
#include "fboss/qsfp_service/if/gen-cpp2/transceiver_types.h"

namespace facebook::fboss {

using TransceiverLimitsLookup =
    std::function<std::optional<cli::TransceiverLimits>(const TcvrState&)>;

// Selects the limits of a transceiver from a LinkParametersMap config read as
// JSON, the way NGT does: by module media interface, then by module connection
// (PLUGGABLE when the module identifier isn't listed, else the first one the
// media interface has). Unlike NGT, an unlisted media interface has no limits.
std::optional<cli::TransceiverLimits> selectTransceiverLimits(
    const folly::dynamic& linkParametersMap,
    const TcvrState& tcvrState);

// Uses the copy of the thresholds config compiled into the binary. The open
// source build has no copy, so its lookup finds nothing.
TransceiverLimitsLookup loadTransceiverLimits();

} // namespace facebook::fboss
