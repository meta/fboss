// Copyright (c) Meta Platforms, Inc. and affiliates.

#include "fboss/agent/L2ResourceAccountant.h"

#include "fboss/agent/AgentFeatures.h"
#include "fboss/agent/state/DeltaFunctions.h"
#include "fboss/agent/state/MacEntry.h"
#include "fboss/agent/state/StateDelta.h"

#include <folly/logging/xlog.h>

namespace facebook::fboss {

void L2ResourceAccountant::stateChanged(const StateDelta& delta) {
  isValidUpdate(delta);
}

bool L2ResourceAccountant::isValidUpdate(const StateDelta& delta) {
  auto countFor = [this](const auto& mac) -> uint32_t& {
    return mac->getType() == MacEntryType::STATIC_ENTRY ? staticL2Entries_
                                                        : dynamicL2Entries_;
  };
  auto processDelta = [&](const auto& deltaMac) {
    DeltaFunctions::forEachChanged(
        deltaMac,
        [&](const auto& oldMac, const auto& newMac) {
          countFor(oldMac)--;
          countFor(newMac)++;
          return LoopAction::CONTINUE;
        },
        [&](const auto& newMac) {
          countFor(newMac)++;
          return LoopAction::CONTINUE;
        },
        [&](const auto& deletedMac) {
          countFor(deletedMac)--;
          return LoopAction::CONTINUE;
        });
  };

  for (auto& deltaVlan : delta.getVlansDelta()) {
    processDelta(deltaVlan.getMacDelta());
  }
  if (getUsage() > FLAGS_max_l2_entries) {
    XLOG(ERR) << "Total l2 entries in new switchState: " << getUsage()
              << " (dynamic: " << dynamicL2Entries_
              << ", static: " << staticL2Entries_
              << ") exceeds the limit: " << FLAGS_max_l2_entries;
    return false;
  }
  return true;
}

uint32_t L2ResourceAccountant::getUsage() const {
  return dynamicL2Entries_ + staticL2Entries_;
}

} // namespace facebook::fboss
