/*
 *  Copyright (c) Meta Platforms, Inc. and affiliates.
 *  All rights reserved.
 *
 *  This source code is licensed under the BSD-style license found in the
 *  LICENSE file in the root directory of this source tree. An additional grant
 *  of patent rights can be found in the PATENTS file in the same directory.
 *
 */

#pragma once

#include <cstdint>
#include <map>
#include <vector>

#include "fboss/agent/gen-cpp2/switch_config_types.h"
#include "fboss/agent/types.h"

namespace facebook::fboss {
class HwAsic;
}

namespace facebook::fboss::utility {

inline constexpr auto kCbfcConfigName = "cbfc_default";
// The two lossless classes SUSWs run today: pg2 rdma, pg6 monitoring.
inline constexpr int16_t kCbfcRdmaVc = 2;
inline constexpr int16_t kCbfcMonitoringVc = 6;
// Broadcom's headroom calculator for a 400G TU1-to-TU1 link with a 5 m cable:
// 200 for each of 2 VCs (a 9,216 B MTU plus 35 cells), 902 shared by both (the
// calculator's VC group) and the 809 overshoot. FBOSS sets no VC groups: both
// VCs share the port limit. The sender may hold at most what the peer receiver
// reserves.
inline constexpr int64_t kCbfcRdmaReservedCredits = 200;
inline constexpr int64_t kCbfcMonitoringReservedCredits = 200;
inline constexpr int64_t kCbfcReceiverCreditLimit = 2111;
inline constexpr int64_t kCbfcSenderCreditLimit = kCbfcReceiverCreditLimit;
// The TU1 receiver's values, so a TU1-to-TU1 link counts credits alike.
inline constexpr int16_t kCbfcSenderCreditSize = 56;
inline constexpr int16_t kCbfcSenderPacketOverhead = 16;

// Traffic class and queue N map to VC N, as on SUSWs.
const std::map<int16_t, int16_t>& cbfcVcMap();

// Adds a CBFC config with both lossless VCs and the Olympic QoS maps with the
// VC maps, and binds the CBFC config to the given ports.
void addCbfcConfig(
    cfg::SwitchConfig& cfg,
    const std::vector<const HwAsic*>& asics,
    const std::vector<PortID>& ports);

} // namespace facebook::fboss::utility
