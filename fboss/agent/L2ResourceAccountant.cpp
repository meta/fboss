// Copyright (c) Meta Platforms, Inc. and affiliates.

#include "fboss/agent/L2ResourceAccountant.h"

#include "fboss/agent/AgentFeatures.h"
#include "fboss/agent/HwAsicTable.h"
#include "fboss/agent/state/DeltaFunctions.h"
#include "fboss/agent/state/MacEntry.h"
#include "fboss/agent/state/StateDelta.h"
#include "fboss/agent/state/StateUtils.h"
#include "fboss/agent/state/SwitchSettings.h"
#include "fboss/agent/state/SwitchState.h"

#include <folly/logging/xlog.h>

namespace facebook::fboss {

L2ResourceAccountant::L2ResourceAccountant(const HwAsicTable* asicTable)
    : staticFdbEvictDynamicSupported_(asicTable->isFeatureSupportedOnAllAsic(
          HwAsic::Feature::STATIC_FDB_EVICT_DYNAMIC)) {}

void L2ResourceAccountant::stateChanged(const StateDelta& delta) {
  isValidUpdate(delta);
}

bool L2ResourceAccountant::isValidUpdate(const StateDelta& delta) {
  const auto dynamicBefore = dynamicL2Entries_;
  const auto totalBefore = getUsage();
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

  const auto switchSettings =
      utility::getFirstNodeIf(delta.newState()->getSwitchSettings());
  if (staticFdbEvictDynamicSupported_ && switchSettings &&
      switchSettings->isStaticFdbEvictDynamic()) {
    // HW evicts a dynamic entry to make room for a static one, so statics only
    // need to fit on their own. A dynamic add has nothing to evict, so it still
    // has to fit within the total. The total can already be over the limit, so
    // only a delta that grows both the dynamics and the total is checked; a
    // static entry turning dynamic adds no entry.
    if (staticL2Entries_ > FLAGS_max_l2_entries) {
      XLOG(ERR) << "Static l2 entries in new switchState: " << staticL2Entries_
                << " exceed the limit: " << FLAGS_max_l2_entries;
      return false;
    }
    if (dynamicL2Entries_ > dynamicBefore && getUsage() > totalBefore &&
        getUsage() > FLAGS_max_l2_entries) {
      XLOG(ERR) << "Total l2 entries in new switchState: " << getUsage()
                << " (dynamic: " << dynamicL2Entries_
                << ", static: " << staticL2Entries_
                << ") exceeds the limit: " << FLAGS_max_l2_entries
                << " with dynamic entries added";
      return false;
    }
    return true;
  }

  // The total can be over the limit after eviction is turned off; only reject
  // updates that grow it, so the table can drain.
  if (getUsage() > totalBefore && getUsage() > FLAGS_max_l2_entries) {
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
