// Copyright (c) Meta Platforms, Inc. and affiliates.
//
// This source code is licensed under the BSD-style license found in the
// LICENSE file in the root directory of this source tree.

#include "fboss/cli/fboss2/commands/show/interface/transceiver/TransceiverLimits.h"

namespace facebook::fboss {

TransceiverLimitsLookup loadTransceiverLimits() {
  return
      [](const TcvrState&) { return std::optional<cli::TransceiverLimits>(); };
}

} // namespace facebook::fboss
