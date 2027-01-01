// Copyright (c) Meta Platforms, Inc. and affiliates.
//
// This source code is licensed under the BSD-style license found in the
// LICENSE file in the root directory of this source tree. An additional grant
// of patent rights can be found in the PATENTS file in the same directory.

#include "fboss/agent/test/utils/TxBacklogPacer.h"

#include "fboss/agent/SwSwitch.h"
#include "fboss/agent/TxPacket.h"
#include "fboss/agent/test/AgentEnsemble.h"

#include <chrono>
#include <thread>

namespace {
constexpr int kTxBacklogCheckInterval = 10'000;
} // namespace

namespace facebook::fboss::utility {

std::pair<uint64_t, uint64_t> getOutPktsAndBytes(
    AgentEnsemble* ensemble,
    const PortID& port) {
  auto stats = ensemble->getLatestPortStats(port);
  return {*stats.outUnicastPkts_(), *stats.outBytes_()};
}

void sendTxPacketsWithBacklogCap(
    AgentEnsemble* ensemble,
    const PortID& port,
    uint64_t outPktsBefore,
    uint64_t maxBacklogPkts,
    const std::atomic<bool>& done,
    const std::function<std::unique_ptr<TxPacket>()>& makePacket) {
  auto swSwitch = ensemble->getSw();
  uint64_t pktsSent = 0;
  while (!done) {
    auto pktsOut = getOutPktsAndBytes(ensemble, port).first - outPktsBefore;
    if (pktsSent > pktsOut + maxBacklogPkts) {
      std::this_thread::sleep_for(std::chrono::milliseconds(10));
      continue;
    }
    for (auto i = 0; i < kTxBacklogCheckInterval; ++i) {
      if (swSwitch->sendPacketSwitchedAsync(makePacket())) {
        ++pktsSent;
      }
    }
  }
}

} // namespace facebook::fboss::utility
