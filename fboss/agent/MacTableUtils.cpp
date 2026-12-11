/*
 *  Copyright (c) 2004-present, Facebook, Inc.
 *  All rights reserved.
 *
 *  This source code is licensed under the BSD-style license found in the
 *  LICENSE file in the root directory of this source tree. An additional grant
 *  of patent rights can be found in the PATENTS file in the same directory.
 *
 */
#include "fboss/agent/MacTableUtils.h"

#include "fboss/agent/SwitchIdScopeResolver.h"
#include "fboss/agent/Utils.h"
#include "fboss/agent/state/AggregatePort.h"
#include "fboss/agent/state/AggregatePortMap.h"
#include "fboss/agent/state/Port.h"
#include "fboss/agent/state/SwitchSettings.h"
#include "fboss/agent/state/SwitchState.h"

#include <fmt/format.h>
#include <folly/String.h>
#include <algorithm>

namespace {

using facebook::fboss::ArpTable;
using facebook::fboss::MacEntry;
using facebook::fboss::MacTable;
using facebook::fboss::NdpTable;
using facebook::fboss::PortDescriptor;
using facebook::fboss::SwitchState;
using facebook::fboss::Vlan;
using facebook::fboss::VlanID;
using facebook::fboss::cfg::AclLookupClass;

// A MacEntry must not name an AggregatePort that is absent from state: the hw
// agent has already removed that LAG and cannot program the entry.
bool isMissingAggregatePort(
    const std::shared_ptr<SwitchState>& state,
    const PortDescriptor& port,
    const folly::MacAddress& mac) {
  if (!port.isAggregatePort() ||
      state->getAggregatePorts()->getNodeIf(port.aggPortID())) {
    return false;
  }
  XLOG(ERR) << "AggregatePort: " << port.aggPortID()
            << " does not exist in current state, skipping mac entry for "
            << mac.toString();
  return true;
}

std::shared_ptr<SwitchState> modifyClassIDForEntry(
    const std::shared_ptr<SwitchState>& state,
    VlanID vlanID,
    const std::shared_ptr<MacEntry>& macEntry,
    std::optional<AclLookupClass> classID = std::nullopt) {
  auto classIDStr = classID.has_value()
      ? folly::to<std::string>(static_cast<int>(classID.value()))
      : "None";

  auto mac = macEntry->getMac();
  auto portDescr = macEntry->getPort();
  if (isMissingAggregatePort(state, portDescr, mac)) {
    return state;
  }
  auto vlan = state->getVlans()->getNodeIf(vlanID).get();
  std::shared_ptr<SwitchState> newState{state};
  auto* macTable = vlan->getMacTable().get();
  auto node = macTable->getMacIf(mac);

  if (node) {
    // Mac Entry is present, associate/disassociate classID
    macTable = macTable->modify(&vlan, &newState);
    macTable->updateEntry(mac, portDescr, classID);
  } else {
    // if MAC is not present, if classID is valid, create an entry and
    // associate it, if the classID is null, do nothing.
    if (classID.has_value()) {
      auto newMacEntry = std::make_shared<MacEntry>(mac, portDescr, classID);
      macTable = macTable->modify(&vlan, &newState);
      macTable->addEntry(newMacEntry);
    }
  }

  return newState;
}

std::shared_ptr<MacTable> getMacTable(
    const std::shared_ptr<SwitchState>& state,
    VlanID vlanId) {
  return state->getVlans()->getNode(vlanId)->getMacTable();
}
std::shared_ptr<MacEntry> getMacEntry(
    const std::shared_ptr<SwitchState>& state,
    VlanID vlanId,
    folly::MacAddress mac) {
  auto macTable = getMacTable(state, vlanId);
  return macTable->getMacIf(mac);
}

template <typename Fn>
void forEachUnconfiguredMacOnPort(
    const Vlan& vlan,
    const facebook::fboss::PortDescriptor& port,
    Fn&& fn) {
  for (const auto& [macStr, macEntry] : std::as_const(*vlan.getMacTable())) {
    if (macEntry->getPort() == port &&
        !macEntry->getConfigured().value_or(false)) {
      fn(macEntry->getMac());
    }
  }
}

} // namespace

namespace facebook::fboss {

std::shared_ptr<SwitchState> MacTableUtils::updateMacTable(
    const std::shared_ptr<SwitchState>& state,
    L2Entry l2Entry,
    L2EntryUpdateType l2EntryUpdateType) {
  auto vlanID = l2Entry.getVlanID();
  auto mac = l2Entry.getMac();
  auto portDescr = l2Entry.getPort();
  auto vlan = state->getVlans()->getNodeIf(vlanID).get();
  std::shared_ptr<SwitchState> newState{state};
  auto* macTable = vlan->getMacTable().get();
  auto node = macTable->getMacIf(mac);

  // Delete if the entry to delete exists, otherwise do nothing.
  // The 'exists' check needs to verify that both MAC address and classID are
  // identical. For example, consider following sequence:
  //    - MAC address gets learned (has no ClassID).
  //    - MacTableUtils programs the MAC on ASIC.
  //    - LookupClassUpdater may reprogram the MAC with classID.
  //    - This could cause the ASIC to generate another MAC remove callback.
  //      for MAC (without classID) that just got removed.
  //    - We don't want the callback processing to remove the 'MAC with
  //      classID' we just programmed. Checking if both MAC and classID are
  //      identical achieves that.
  if (node && node->getClassID() == l2Entry.getClassID() &&
      l2EntryUpdateType == L2EntryUpdateType::L2_ENTRY_UPDATE_TYPE_DELETE) {
    macTable = macTable->modify(&vlan, &newState);
    macTable->removeEntry(mac);
  }

  if (l2EntryUpdateType == L2EntryUpdateType::L2_ENTRY_UPDATE_TYPE_ADD) {
    // Drop learn events for an AggregatePort that no longer exists; the MAC is
    // re-learned on the member port.
    if (isMissingAggregatePort(state, portDescr, mac)) {
      return newState;
    }
    if (!node || node->getPort() != portDescr) {
      // If the node deos not exist we need to add it. OTOH if node does
      // exist we update it only if the port association changed. The latter
      // happens in the following scenario
      // - We get a learn event and are programming it down to HW
      // - Before we are fully done, the MAC moves and we get another
      // learn event on a different port.
      macTable = macTable->modify(&vlan, &newState);
      if (!node) {
        auto macEntry = std::make_shared<MacEntry>(mac, portDescr);
        macTable->addEntry(macEntry);
      } else {
        // Note that in the second scenario we don't get inherit the classid
        // since that should not get recomputed for the the new port
        macTable->updateEntry(mac, portDescr, std::nullopt);
      }
    }
  }
  return newState;
}

std::shared_ptr<SwitchState> MacTableUtils::updateOrAddEntryWithClassID(
    const std::shared_ptr<SwitchState>& state,
    VlanID vlanID,
    const std::shared_ptr<MacEntry>& macEntry,
    cfg::AclLookupClass classID) {
  return modifyClassIDForEntry(state, vlanID, macEntry, classID);
}

std::shared_ptr<SwitchState> MacTableUtils::removeClassIDForEntry(
    const std::shared_ptr<SwitchState>& state,
    VlanID vlanID,
    const std::shared_ptr<MacEntry>& macEntry) {
  return modifyClassIDForEntry(state, vlanID, macEntry);
}

std::shared_ptr<SwitchState> MacTableUtils::updateOrAddStaticEntry(
    const std::shared_ptr<SwitchState>& state,
    const PortDescriptor& port,
    VlanID vlanId,
    folly::MacAddress mac,
    std::optional<bool> configured) {
  if (isMissingAggregatePort(state, port, mac)) {
    return state;
  }
  // Neighbor-created MACs stay off a port error-disabled for its MAC limit
  // until the error is cleared.
  if (!configured.value_or(false) && isMacLimitErrorDisabled(state, port)) {
    return state;
  }
  auto existingMacEntry = getMacEntry(state, vlanId, mac);
  if (existingMacEntry &&
      existingMacEntry->getType() == MacEntryType::STATIC_ENTRY &&
      existingMacEntry->getPort() == port) {
    XLOG(DBG2) << "no change to static mac entry, do nothing";
    return state;
  }
  auto newState = state->clone();
  auto macTable = getMacTable(state, vlanId).get();
  auto vlan = state->getVlans()->getNode(vlanId).get();
  macTable = macTable->modify(&vlan, &newState);
  if (existingMacEntry) {
    macTable->updateEntry(
        mac, port, existingMacEntry->getClassID(), MacEntryType::STATIC_ENTRY);
  } else {
    auto newEntry = std::make_shared<MacEntry>(
        mac,
        port,
        std::optional<cfg::AclLookupClass>(std::nullopt),
        MacEntryType::STATIC_ENTRY,
        configured);
    macTable->addEntry(newEntry);
  }

  return newState;
}

std::shared_ptr<SwitchState> MacTableUtils::removeEntry(
    const std::shared_ptr<SwitchState>& state,
    VlanID vlanId,
    folly::MacAddress mac) {
  auto existingMacEntry = getMacEntry(state, vlanId, mac);
  if (!existingMacEntry) {
    return state;
  }
  auto newState = state->clone();
  auto macTable = getMacTable(state, vlanId).get();
  auto vlan = state->getVlans()->getNode(vlanId).get();
  macTable = macTable->modify(&vlan, &newState);
  macTable->removeEntry(mac);
  return newState;
}

std::shared_ptr<SwitchState> MacTableUtils::removeUnconfiguredEntriesForPort(
    const std::shared_ptr<SwitchState>& state,
    const PortDescriptor& port) {
  std::shared_ptr<SwitchState> newState{state};
  for (const auto& vlanMap : std::as_const(*state->getVlans())) {
    for (const auto& [_, vlan] : std::as_const(*vlanMap.second)) {
      std::vector<folly::MacAddress> macs;
      forEachUnconfiguredMacOnPort(
          *vlan, port, [&](const auto& mac) { macs.push_back(mac); });
      if (macs.empty()) {
        continue;
      }
      auto* vlanPtr = vlan.get();
      auto* macTable = vlan->getMacTable()->modify(&vlanPtr, &newState);
      for (const auto& mac : macs) {
        macTable->removeEntry(mac);
      }
    }
  }
  return newState;
}

namespace {

// The physical port, or an aggregate port's members, present in the state.
std::vector<PortID> getPortIds(
    const std::shared_ptr<SwitchState>& state,
    const PortDescriptor& port) {
  std::vector<PortID> portIds;
  auto addIfPresent = [&](PortID portId) {
    if (state->getPorts()->getNodeIf(portId)) {
      portIds.push_back(portId);
    }
  };
  if (port.isPhysicalPort()) {
    addIfPresent(port.phyPortID());
  } else if (port.isAggregatePort()) {
    if (auto aggPort =
            state->getAggregatePorts()->getNodeIf(port.aggPortID())) {
      for (const auto& subport : aggPort->sortedSubports()) {
        addIfPresent(subport.portID);
      }
    }
  }
  return portIds;
}

} // namespace

std::set<VlanID> MacTableUtils::getPortVlans(
    const std::shared_ptr<SwitchState>& state,
    const PortDescriptor& port) {
  std::set<VlanID> vlans;
  for (auto portId : getPortIds(state, port)) {
    auto portNode = state->getPorts()->getNodeIf(portId);
    if (!portNode) {
      continue;
    }
    for (const auto& [vlanId, _] : portNode->getVlans()) {
      vlans.insert(vlanId);
    }
  }
  return vlans;
}

bool MacTableUtils::isMacLimitErrorDisabled(
    const std::shared_ptr<SwitchState>& state,
    const PortDescriptor& port) {
  const auto portIds = getPortIds(state, port);
  return !portIds.empty() &&
      std::all_of(portIds.begin(), portIds.end(), [&](PortID portId) {
        return state->getPorts()->getNode(portId)->hasError(
            PortError::ERROR_DISABLE_MAC_LIMIT_EXCEEDED);
      });
}

int MacTableUtils::numMacLimitErrorDisabledPorts(
    const std::shared_ptr<SwitchState>& state) {
  int numPorts{0};
  for (const auto& [_, ports] : std::as_const(*state->getPorts())) {
    for (const auto& [_, port] : std::as_const(*ports)) {
      if (port->hasError(PortError::ERROR_DISABLE_MAC_LIMIT_EXCEEDED)) {
        ++numPorts;
      }
    }
  }
  return numPorts;
}

std::string MacTableUtils::describePort(
    const std::shared_ptr<SwitchState>& state,
    const PortDescriptor& port) {
  auto portName = [&](PortID portId) {
    return fmt::format(
        "{} ({})",
        state->getPorts()->getNode(portId)->getName(),
        static_cast<int>(portId));
  };
  if (port.isAggregatePort()) {
    const auto aggPort =
        state->getAggregatePorts()->getNodeIf(port.aggPortID());
    std::vector<std::string> members;
    for (const auto& portId : getPortIds(state, port)) {
      members.push_back(portName(portId));
    }
    return fmt::format(
        "Aggregate port {} ({}) with members {}",
        aggPort ? aggPort->getName() : "",
        static_cast<int>(port.aggPortID()),
        folly::join(", ", members));
  }
  if (port.isPhysicalPort() && state->getPorts()->getNodeIf(port.phyPortID())) {
    return "Port " + portName(port.phyPortID());
  }
  return port.str();
}

uint32_t MacTableUtils::countUnconfiguredEntriesForPort(
    const std::shared_ptr<SwitchState>& state,
    const PortDescriptor& port) {
  uint32_t count{0};
  for (const auto& vlanMap : std::as_const(*state->getVlans())) {
    for (const auto& [_, vlan] : std::as_const(*vlanMap.second)) {
      forEachUnconfiguredMacOnPort(*vlan, port, [&](const auto&) { ++count; });
    }
  }
  return count;
}

std::shared_ptr<SwitchSettings> MacTableUtils::getSwitchSettingsForPort(
    const std::shared_ptr<SwitchState>& state,
    const PortDescriptor& port,
    const SwitchIdScopeResolver& scopeResolver) {
  const auto portIds = getPortIds(state, port);
  if (portIds.empty()) {
    return nullptr;
  }
  return state->getSwitchSettings()->getSwitchSettings(
      scopeResolver.scope(portIds));
}

std::optional<int32_t> MacTableUtils::getMaxL2EntriesPerPort(
    const std::shared_ptr<SwitchState>& state,
    const PortDescriptor& port,
    const SwitchIdScopeResolver& scopeResolver) {
  const auto switchSettings =
      getSwitchSettingsForPort(state, port, scopeResolver);
  if (!switchSettings) {
    return std::nullopt;
  }
  const auto limit = switchSettings->getMaxL2EntriesPerPort();
  if (limit && *limit > 0) {
    return limit;
  }
  return std::nullopt;
}

bool MacTableUtils::exceedsMacLimit(
    const std::shared_ptr<SwitchState>& state,
    const PortDescriptor& port,
    VlanID vlanId,
    folly::MacAddress mac,
    int32_t limit) {
  if (auto vlan = state->getVlans()->getNodeIf(vlanId)) {
    auto existing = vlan->getMacTable()->getMacIf(mac);
    if (existing && existing->getPort() == port) {
      return false;
    }
  }
  return countUnconfiguredEntriesForPort(state, port) >=
      static_cast<uint32_t>(limit);
}

std::shared_ptr<SwitchState> MacTableUtils::errorDisablePortForMacLimit(
    const std::shared_ptr<SwitchState>& state,
    const PortDescriptor& port) {
  const auto portIds = getPortIds(state, port);
  if (portIds.empty()) {
    XLOG(ERR) << "Can't error-disable " << port.str()
              << ", it has no ports in the switch state";
    return state;
  }
  auto newState = removeUnconfiguredEntriesForPort(state, port);
  for (const auto& portId : portIds) {
    auto portNode = newState->getPorts()->getNodeIf(portId)->modify(&newState);
    portNode->setAdminState(cfg::PortState::DISABLED);
    portNode->addError(PortError::ERROR_DISABLE_MAC_LIMIT_EXCEEDED);
  }
  return newState;
}

std::shared_ptr<SwitchState> MacTableUtils::updateOrAddStaticEntryIfNbrExists(
    const std::shared_ptr<SwitchState>& state,
    VlanID vlanId,
    folly::MacAddress mac,
    std::optional<cfg::AclLookupClass> classID) {
  auto findNeighbor = [mac](const auto& nbrTable) {
    return std::find_if(
        nbrTable.begin(), nbrTable.end(), [mac](const auto& iter) {
          auto nbrEntry = iter.second;
          return nbrEntry->isReachable() && nbrEntry->getMac() == mac;
        });
  };
  auto vlan = state->getVlans()->getNode(vlanId).get();
  const auto& arpTable = *getNeighborTableForVlan<ArpTable>(state, vlanId);
  const auto& ndpTable = *getNeighborTableForVlan<NdpTable>(state, vlanId);
  auto arpItr = findNeighbor(arpTable);
  auto ndpItr = findNeighbor(ndpTable);
  if (arpItr != arpTable.end() || ndpItr != ndpTable.end()) {
    // For Static MAC entry, we miror the port neighbor was resolved on
    auto port = arpItr != arpTable.end() ? (arpItr->second)->getPort()
                                         : (ndpItr->second)->getPort();
    // The neighbor outlives its aggregate until NeighborUpdater flushes it.
    if (isMissingAggregatePort(state, port, mac)) {
      return state;
    }
    if (isMacLimitErrorDisabled(state, port)) {
      return state;
    }
    auto macTable = getMacTable(state, vlanId).get();
    auto existingMacEntry = macTable->getMacIf(mac);
    if (existingMacEntry) {
      if (existingMacEntry->getType() == MacEntryType::STATIC_ENTRY &&
          existingMacEntry->getPort() == port) {
        // Already have a desired static entry nothing to do
        return state;
      }
      auto newState = state->clone();
      macTable = macTable->modify(&vlan, &newState);
      macTable->updateEntry(
          mac,
          port,
          existingMacEntry->getClassID(),
          MacEntryType::STATIC_ENTRY);
      return newState;
    } else {
      auto newState = state->clone();
      macTable = macTable->modify(&vlan, &newState);
      auto newEntry = std::make_shared<MacEntry>(
          mac, port, classID, MacEntryType::STATIC_ENTRY);
      macTable->addEntry(newEntry);
      return newState;
    }
  }
  return state;
}
} // namespace facebook::fboss
