// Copyright (c) Meta Platforms, Inc. and affiliates.
//
// This source code is licensed under the BSD-style license found in the
// LICENSE file in the root directory of this source tree. An additional grant
// of patent rights can be found in the PATENTS file in the same directory.

#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <utility>

#include "fboss/agent/types.h"

namespace facebook::fboss {

class AgentEnsemble;
class TxPacket;

namespace utility {

std::pair<uint64_t, uint64_t> getOutPktsAndBytes(
    AgentEnsemble* ensemble,
    const PortID& port);

// Sends makePacket() packets from the SwSwitch until done is set, pausing
// while accepted sends exceed packets out on port (counted from outPktsBefore)
// by more than maxBacklogPkts. In multi_switch mode the sw->hw TX stream is
// unbounded, so an unpaced flood can grow it by tens of GB.
void sendTxPacketsWithBacklogCap(
    AgentEnsemble* ensemble,
    const PortID& port,
    uint64_t outPktsBefore,
    uint64_t maxBacklogPkts,
    const std::atomic<bool>& done,
    const std::function<std::unique_ptr<TxPacket>()>& makePacket);

} // namespace utility
} // namespace facebook::fboss
