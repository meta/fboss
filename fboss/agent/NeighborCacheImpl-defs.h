/*
 *  Copyright (c) 2004-present, Facebook, Inc.
 *  All rights reserved.
 *
 *  This source code is licensed under the BSD-style license found in the
 *  LICENSE file in the root directory of this source tree. An additional grant
 *  of patent rights can be found in the PATENTS file in the same directory.
 *
 */
#pragma once

#include <folly/MacAddress.h>
#include <folly/logging/xlog.h>
#include <list>
#include <type_traits>
#include <utility>
#include "fboss/agent/AgentFeatures.h"
#include "fboss/agent/ArpHandler.h"
#include "fboss/agent/EncapIndexAllocator.h"
#include "fboss/agent/FbossError.h"
#include "fboss/agent/FbossHwUpdateError.h"
#include "fboss/agent/HwAsicTable.h"
#include "fboss/agent/HwSwitchMatcher.h"
#include "fboss/agent/IPv6Handler.h"
#include "fboss/agent/MacTableUtils.h"
#include "fboss/agent/NeighborCacheImpl.h"
#include "fboss/agent/NeighborResourceAccountant.h"
#include "fboss/agent/StaticL2ForNeighborSwSwitchUpdater.h"
#include "fboss/agent/SwitchIdScopeResolver.h"
#include "fboss/agent/hw/switch_asics/HwAsic.h"
#include "fboss/agent/state/AggregatePort.h"
#include "fboss/agent/state/NeighborEntry.h"
#include "fboss/agent/state/Port.h"
#include "fboss/agent/state/SwitchState.h"
#include "fboss/agent/state/Vlan.h"
#include "fboss/agent/types.h"

namespace facebook::fboss {

namespace ncachehelpers {

/*
 * Helper that we can run to check that the interface and vlan
 * for an entry still exist and are valid.
 */
template <typename NTable>
bool checkVlanAndIntf(
    const std::shared_ptr<SwitchState>& state,
    const typename NeighborCacheEntry<NTable>::EntryFields& fields,
    std::optional<VlanID> vlanID) {
  if (vlanID.has_value()) {
    // Make sure vlan exists
    auto* vlan = state->getVlans()->getNodeIf(vlanID.value()).get();
    if (!vlan) {
      // This VLAN no longer exists.  Just ignore the entry update.
      XLOG(DBG3) << "VLAN " << vlanID.value() << " deleted before entry "
                 << fields.ip << " --> " << fields.mac << " could be updated";
      return false;
    }
  }

  // In case the interface subnets have changed, make sure the IP address
  // is still on a locally attached subnet
  if (!Interface::isIpAttached(fields.ip, fields.interfaceID, state)) {
    XLOG(DBG3) << "interface subnets changed before entry " << fields.ip
               << " --> " << fields.mac << " could be updated";
    return false;
  }

  return true;
}

// Rejects writes queued for a port that has since left the interface.
inline bool isPortOnIntf(
    const std::shared_ptr<SwitchState>& state,
    const PortDescriptor& port,
    InterfaceID intfID) {
  std::vector<int32_t> intfIDs;
  switch (port.type()) {
    case PortDescriptor::PortType::PHYSICAL: {
      if (port.phyPortID() == PortID(0)) {
        // Pending entries point to the CPU port
        return true;
      }
      auto physicalPort = state->getPorts()->getNodeIf(port.phyPortID());
      if (!physicalPort) {
        return false;
      }
      intfIDs = physicalPort->getInterfaceIDs();
      break;
    }
    case PortDescriptor::PortType::AGGREGATE: {
      auto aggPort = state->getAggregatePorts()->getNodeIf(port.aggPortID());
      if (!aggPort) {
        return false;
      }
      intfIDs = aggPort->getInterfaceIDs()->toThrift();
      break;
    }
    case PortDescriptor::PortType::SYSTEM_PORT:
      return true;
  }
  return std::find(
             intfIDs.begin(), intfIDs.end(), static_cast<int32_t>(intfID)) !=
      intfIDs.end();
}

inline cfg::PortDescriptor getNeighborPortDescriptor(
    const PortDescriptor& port) {
  switch (port.type()) {
    case PortDescriptor::PortType::PHYSICAL:
      return PortDescriptor(port.phyPortID()).toThrift();
    case PortDescriptor::PortType::AGGREGATE:
      return PortDescriptor(port.aggPortID()).toThrift();
    case PortDescriptor::PortType::SYSTEM_PORT:
      return PortDescriptor(port.sysPortID()).toThrift();
  }

  throw FbossError("Unnknown port descriptor");
}

template <typename NeighborEntryT>
bool isReachable(const std::shared_ptr<NeighborEntryT>& entry) {
  return entry->isReachable() && !entry->getMac().isBroadcast();
}

template <typename NeighborEntryT>
std::shared_ptr<SwitchState> processChangedNeighborEntry(
    std::shared_ptr<SwitchState> state,
    const std::shared_ptr<NeighborEntryT>& oldEntry,
    const std::shared_ptr<NeighborEntryT>& newEntry,
    VlanID vlanID) {
  if ((isReachable(oldEntry) != isReachable(newEntry)) ||
      (oldEntry->getMac() != newEntry->getMac()) ||
      (oldEntry->getPort() != newEntry->getPort())) {
    if (isReachable(oldEntry)) {
      state = StaticL2ForNeighborSwSwitchUpdater::pruneMacEntry(
          state, vlanID, oldEntry);
    }
    if (isReachable(newEntry)) {
      state = StaticL2ForNeighborSwSwitchUpdater::ensureMacEntry(
          state, vlanID, newEntry);
    }
  }
  return state;
}

} // namespace ncachehelpers

template <typename NTable>
bool NeighborCacheImpl<NTable>::isHwUpdateProtected() {
  // this API return true if the platform supports hw protection,
  // for this we are using transactionsSupported() API
  // and return true for SAI switches, failure protection uses transactions
  // support in HW switch which is available only in SAI switches
  return (
      FLAGS_enable_hw_update_protection &&
      sw_->getHwSwitchHandler()->transactionsSupported());
}

template <typename NTable>
bool NeighborCacheImpl<NTable>::wouldExceedNeighborLimit(AddressType ip) {
  // Count the same state data that the ResourceAccountant checks.
  auto state = sw_->getState();
  auto intf = state->getInterfaces()->getNodeIf(intfID_);
  if (!intf) {
    return false;
  }
  // An entry in the state is replaced in place, so the count does not change.
  if (intf->getTable<NTable>()->getEntryIf(ip)) {
    return false;
  }
  auto* scopeResolver = sw_->getScopeResolver();
  auto switchId = scopeResolver->scope(intf, state).switchId();
  uint32_t ndpCount = 0;
  uint32_t arpCount = 0;
  for (const auto& [matcherKey, intfMap] :
       std::as_const(*state->getInterfaces())) {
    // The key can cover more than one switch, so test membership.
    if (!HwSwitchMatcher(matcherKey).has(switchId)) {
      continue;
    }
    for (const auto& [_, otherIntf] : std::as_const(*intfMap)) {
      ndpCount += otherIntf->getNdpTable()->size();
      arpCount += otherIntf->getArpTable()->size();
    }
  }
  if constexpr (std::is_same_v<NTable, ArpTable>) {
    arpCount++;
  } else {
    ndpCount++;
  }
  return !NeighborResourceAccountant::checkNeighborCounts(
      sw_->getHwAsicTable()->getHwAsicIf(switchId),
      switchId,
      ndpCount,
      arpCount,
      false /* logOverLimit */);
}

template <typename NTable>
bool NeighborCacheImpl<NTable>::skipLearnForFullTable(AddressType ip) {
  // Each update that the ResourceAccountant rejects blocks this event base.
  // So skip a learn from an unknown host when the table is full.
  if (!isHwUpdateProtected() || !wouldExceedNeighborLimit(ip)) {
    return false;
  }
  sw_->stats()->neighborLearnSkippedTableFull();
  XLOG_EVERY_MS(WARNING, 10000) << "Skip learning neighbor " << ip.str()
                                << " because the neighbor table is full";
  return true;
}

template <typename NTable>
bool NeighborCacheImpl<NTable>::programEntry(Entry* entry) {
  SwSwitch::StateUpdateFn updateFn;

  auto switchType = sw_->getSwitchInfoTable().l3SwitchType();
  switch (switchType) {
    case cfg::SwitchType::NPU:
      updateFn = getUpdateFnToProgramEntry(entry, cfg::SwitchType::NPU);
      break;
    case cfg::SwitchType::VOQ:
      updateFn = getUpdateFnToProgramEntry(entry, cfg::SwitchType::VOQ);
      break;
    case cfg::SwitchType::FABRIC:
    case cfg::SwitchType::PHY:
      throw FbossError(
          "Programming entry is not supported for switch type: ", switchType);
  }

  if (isHwUpdateProtected()) {
    try {
      sw_->updateStateWithHwFailureProtection(
          folly::to<std::string>(
              "add neighbor with hw protection failure ",
              entry->getFields().ip),
          std::move(updateFn));
    } catch (const FbossHwUpdateError& e) {
      XLOG(ERR)
          << "Failed to program neighbor entry with hw failure protection "
          << entry->getFields().ip << " with error: " << e.what();
      sw_->stats()->neighborTableUpdateFailure();
      return false;
    }
  } else {
    sw_->updateState(
        folly::to<std::string>("add neighbor ", entry->getFields().ip),
        std::move(updateFn));
  }
  return true;
}

template <typename NTable>
SwSwitch::StateUpdateFn NeighborCacheImpl<NTable>::getUpdateFnToProgramEntry(
    Entry* entry,
    cfg::SwitchType switchType) {
  CHECK(!entry->isPending());

  auto fields = entry->getFields();
  auto updateFn = [this, fields, switchType](
                      const std::shared_ptr<SwitchState>& state) mutable
      -> std::shared_ptr<SwitchState> {
    InterfaceID interfaceID;
    std::optional<SystemPortID> systemPortID;

    if (!ncachehelpers::checkVlanAndIntf<NTable>(
            state, fields, std::nullopt /* vlanID */)) {
      // intf is no longer valid.
      return nullptr;
    }
    auto isAggregatePort = fields.port.isAggregatePort();
    auto switchId = isAggregatePort
        ? sw_->getScopeResolver()->scope(state, fields.port).switchId()
        : sw_->getScopeResolver()->scope(fields.port.phyPortID()).switchId();
    auto asic = sw_->getHwAsicTable()->getHwAsicIf(switchId);
    if (asic->isSupported(HwAsic::Feature::RESERVED_ENCAP_INDEX_RANGE)) {
      fields.encapIndex =
          EncapIndexAllocator::getNextAvailableEncapIdx(state, *asic);
    }

    if (switchType == cfg::SwitchType::VOQ) {
      CHECK(!fields.port.isSystemPort());
      interfaceID = state->getInterfaceIDForPort(fields.port);
      // SystemPortID is always same as the InterfaceID
      systemPortID = SystemPortID(interfaceID);
    } else {
      interfaceID = intfID_;
    }
    if (!ncachehelpers::isPortOnIntf(state, fields.port, interfaceID)) {
      XLOG_EVERY_MS(DBG2, 5000)
          << "Not programming neighbor " << fields.ip << " on interface "
          << interfaceID << ": " << fields.port.str() << " is not on it";
      return nullptr;
    }

    auto newState = state->clone();
    auto intfMap = newState->getInterfaces()->modify(&newState);
    auto intf = intfMap->getNode(interfaceID);
    auto intfNew = intf->clone();
    auto nbrTable = intf->getTable<NTable>();
    auto updatedNbrTable = nbrTable->toThrift();
    auto nbrEntry = state::NeighborEntryFields();
    nbrEntry.ipaddress() = fields.ip.str();
    nbrEntry.mac() = fields.mac.toString();
    nbrEntry.interfaceId() = static_cast<uint32_t>(interfaceID);
    nbrEntry.state() = static_cast<state::NeighborState>(fields.state);
    if (fields.encapIndex.has_value()) {
      nbrEntry.encapIndex() = fields.encapIndex.value();
    }

    if (switchType == cfg::SwitchType::VOQ) {
      // TODO: Support aggregate ports for VOQ switches
      CHECK(fields.port.isPhysicalPort());
      CHECK(systemPortID.has_value());
      nbrEntry.portId() =
          PortDescriptor(SystemPortID(systemPortID.value())).toThrift();
      nbrEntry.isLocal() = fields.isLocal;
    } else {
      nbrEntry.portId() = ncachehelpers::getNeighborPortDescriptor(fields.port);
    }

    if (fields.classID.has_value()) {
      nbrEntry.classID() = fields.classID.value();
    }

    auto node = nbrTable->getEntryIf(fields.ip);
    if (!node) {
      updatedNbrTable.insert({fields.ip.str(), nbrEntry});
      XLOG(DBG2)
          << "Adding entry for: "
          << apache::thrift::SimpleJSONSerializer::serialize<std::string>(
                 nbrEntry);
    } else {
      if (node->getMac() == fields.mac &&
          ((switchType != cfg::SwitchType::VOQ &&
            node->getPort() == fields.port) ||
           (switchType == cfg::SwitchType::VOQ &&
            node->getPort().sysPortIDIf() == systemPortID)) &&
          node->getIntfID() == interfaceID &&
          node->getState() == fields.state && !node->isPending() &&
          node->getClassID() == fields.classID) {
        return nullptr;
      }
      updatedNbrTable.erase(fields.ip.str());
      updatedNbrTable.insert({fields.ip.str(), nbrEntry});
      XLOG(DBG2)
          << "Updating entry for: "
          << apache::thrift::SimpleJSONSerializer::serialize<std::string>(
                 nbrEntry);
    }

    intfNew->setNeighborTable<NTable>(updatedNbrTable);
    intfMap->updateNode(
        intfNew, sw_->getScopeResolver()->scope(intfNew, newState));

    auto newNode = intfNew->getTable<NTable>()->getEntryIf(fields.ip);
    if (intfNew->needL2EntryForNeighbor()) {
      auto vlanID = intfNew->getVlanID();
      if (ncachehelpers::isReachable(newNode) &&
          exceedsMacLimit(state, fields.port, vlanID, fields.mac)) {
        XLOG(ERR) << "Neighbor " << fields.ip.str() << " would take "
                  << MacTableUtils::describePort(state, fields.port)
                  << " over its MAC limit, error-disabling it";
        sw_->stats()->l2LearnPortLimitErrorDisable();
        return MacTableUtils::errorDisablePortForMacLimit(state, fields.port);
      }
      if (!node) {
        if (ncachehelpers::isReachable(newNode)) {
          // Also program static l2 entry in the same update
          newState = StaticL2ForNeighborSwSwitchUpdater::ensureMacEntry(
              newState, vlanID, newNode);
        }
      } else {
        newState = ncachehelpers::processChangedNeighborEntry(
            newState, node, newNode, vlanID);
      }
    }

    return newState;
  };

  return updateFn;
}

template <typename NTable>
bool NeighborCacheImpl<NTable>::programPendingEntry(
    Entry* entry,
    PortDescriptor port,
    bool force) {
  if (port.isPhysicalPort() && port.phyPortID() == PortID(0)) {
    // If the entry is pointing to the CPU port, it is not programmed in the
    // hardware, thus no-op.
    return true;
  }

  SwSwitch::StateUpdateFn updateFn;

  auto switchType = sw_->getSwitchInfoTable().l3SwitchType();
  switch (switchType) {
    case cfg::SwitchType::NPU:
      updateFn = getUpdateFnToProgramPendingEntry(
          entry, port, force, cfg::SwitchType::NPU);
      break;
    case cfg::SwitchType::VOQ:
      updateFn = getUpdateFnToProgramPendingEntry(
          entry, port, force, cfg::SwitchType::VOQ);
      break;
    case cfg::SwitchType::FABRIC:
    case cfg::SwitchType::PHY:
      throw FbossError(
          "Programming entry is not supported for switch type: ", switchType);
  }

  if (isHwUpdateProtected()) {
    try {
      sw_->updateStateWithHwFailureProtection(
          folly::to<std::string>(
              "add pending entry with hw failure protection ",
              entry->getFields().ip),
          std::move(updateFn));
    } catch (const FbossHwUpdateError& e) {
      XLOG(ERR)
          << "Failed to program pending neighbor entry with hw failure protection "
          << entry->getFields().ip << " with error: " << e.what();
      sw_->stats()->neighborTableUpdateFailure();
      return false;
    }
  } else {
    sw_->updateStateNoCoalescing(
        folly::to<std::string>("add pending entry ", entry->getFields().ip),
        std::move(updateFn));
  }
  return true;
}

template <typename NTable>
SwSwitch::StateUpdateFn
NeighborCacheImpl<NTable>::getUpdateFnToProgramPendingEntry(
    Entry* entry,
    PortDescriptor port,
    bool force,
    cfg::SwitchType switchType) {
  auto fields = entry->getFields();
  auto updateFn = [this, fields, port, force, switchType](
                      const std::shared_ptr<SwitchState>& state)
      -> std::shared_ptr<SwitchState> {
    if (!ncachehelpers::checkVlanAndIntf<NTable>(
            state, fields, std::nullopt /* vlanID */)) {
      // intf is no longer valid.
      return nullptr;
    }
    InterfaceID interfaceID;

    if (switchType == cfg::SwitchType::VOQ) {
      CHECK(!fields.port.isSystemPort());
      CHECK(port.isPhysicalPort());
      interfaceID = state->getInterfaceIDForPort(port);
    } else {
      interfaceID = intfID_;
    }
    if (!ncachehelpers::isPortOnIntf(state, port, interfaceID)) {
      XLOG_EVERY_MS(DBG2, 5000) << "Not programming pending neighbor "
                                << fields.ip << " on interface " << interfaceID
                                << ": " << port.str() << " is not on it";
      return nullptr;
    }

    auto newState = state->clone();
    auto intfMap = newState->getInterfaces()->modify(&newState);
    auto intf = intfMap->getNode(interfaceID);
    auto intfNew = intf->clone();

    auto nbrTable = intf->getTable<NTable>();
    auto updatedNbrTable = nbrTable->toThrift();

    auto node = nbrTable->getEntryIf(fields.ip);
    if (node) {
      if (!force) {
        // don't replace an existing entry with a pending one unless
        // explicitly allowed
        return nullptr;
      }

      updatedNbrTable.erase(fields.ip.str());
    }

    auto nbrEntry = state::NeighborEntryFields();
    nbrEntry.ipaddress() = fields.ip.str();
    nbrEntry.mac() = fields.mac.toString();
    nbrEntry.interfaceId() = static_cast<uint32_t>(interfaceID);
    nbrEntry.state() =
        static_cast<state::NeighborState>(state::NeighborState::Pending);

    nbrEntry.portId() = PortDescriptor(PortID(0)).toThrift();

    if (switchType == cfg::SwitchType::VOQ) {
      nbrEntry.isLocal() = fields.isLocal;
    }

    if (fields.classID.has_value()) {
      nbrEntry.classID() = fields.classID.value();
    }

    XLOG(DBG2) << "Adding pending entry for " << fields.ip << " on interface "
               << fields.interfaceID << " entry: "
               << apache::thrift::SimpleJSONSerializer::serialize<std::string>(
                      nbrEntry);

    updatedNbrTable.insert({fields.ip.str(), nbrEntry});
    intfNew->setNeighborTable<NTable>(updatedNbrTable);
    intfMap->updateNode(
        intfNew, sw_->getScopeResolver()->scope(intfNew, newState));

    // Remove MAC for existing entry
    if (intfNew->needL2EntryForNeighbor() && node &&
        ncachehelpers::isReachable(node)) {
      newState = StaticL2ForNeighborSwSwitchUpdater::pruneMacEntry(
          newState, intfNew->getVlanID(), node);
    }

    return newState;
  };

  return updateFn;
}

template <typename NTable>
NeighborCacheImpl<NTable>::~NeighborCacheImpl() {}

template <typename NTable>
void NeighborCacheImpl<NTable>::repopulate(std::shared_ptr<NTable> table) {
  for (auto it = table->cbegin(); it != table->cend(); ++it) {
    auto entry = it->second;
    auto state = entry->isPending() ? NeighborEntryState::INCOMPLETE
                                    : NeighborEntryState::STALE;

    switch (entry->getType()) {
      case state::NeighborEntryType::DYNAMIC_ENTRY: {
        auto port = entry->getPort();
        auto fields = EntryFields::fromThrift(entry->toThrift());
        auto switchType = sw_->getSwitchInfoTable().l3SwitchType();
        // For VOQ switches, the port ID in switchState is system port ID
        // and neighbor cache stores physical port ID. So, we need to
        // convert system port ID to physical port ID
        if (switchType == cfg::SwitchType::VOQ &&
            port.type() == PortDescriptor::PortType::SYSTEM_PORT) {
          auto physPortID =
              getPortID(entry->getPort().sysPortID(), getSw()->getState());

          fields.port = PortDescriptor(physPortID);
        }
        addOrUpdateEntryInternal(
            fields, state, state::NeighborEntryType::DYNAMIC_ENTRY);
        break;
      }
      case state::NeighborEntryType::STATIC_ENTRY:
        // We don't need to run Neighbor entry state machine for static
        // entries. Thus, skip adding to the neighbor cache
        XLOG(DBG2) << "Skip adding static entry to neighbor cache: "
                   << entry->getIP().str();
        break;
    }
  }
}

template <typename NTable>
void NeighborCacheImpl<NTable>::setEntry(
    AddressType ip,
    folly::MacAddress mac,
    PortDescriptor port,
    NeighborEntryState state) {
  // First update switchState and asic, if it succeeds, then update cache.
  // SwitchState update is transaction protected, if HW_FAILURE_PROTECTION flag
  // is set. Thus we want to update cache only if switchState update succeeds,
  // to avoid switchState and neighbor cache inconsistency
  if (isNewEntryOnMacLimitDisabledPort(ip, port) ||
      isNewEntryOverNeighborLimit(ip, port)) {
    return;
  }

  if (skipLearnForFullTable(ip)) {
    return;
  }

  auto entry = addOrUpdateEntryInternal(
      EntryFields(ip, mac, port, intfID_),
      state,
      state::NeighborEntryType::DYNAMIC_ENTRY);

  if (entry && !programEntry(entry)) {
    XLOG(ERR) << "Failed to program entry: " << ip.str();
    removeEntry(ip);
  }
}

template <typename NTable>
void NeighborCacheImpl<NTable>::setExistingEntry(
    AddressType ip,
    folly::MacAddress mac,
    PortDescriptor port,
    NeighborEntryState state) {
  auto entry = getCacheEntry(ip);
  if (entry && !entry->fieldsMatch(EntryFields(ip, mac, port, intfID_))) {
    if (skipLearnForFullTable(ip)) {
      return;
    }
    // only program an entry if one exists and the fields have changed
    // make a copy of the entry to update the fields locally
    auto entryCopy = std::make_unique<Entry>(
        EntryFields(ip, mac, port, intfID_),
        evb_,
        cache_,
        state,
        entry->getType());

    if (programEntry(entryCopy.get())) {
      // update the cache entry with the new fields if hw update succeeds
      updateEntryFields(entry, EntryFields(ip, mac, port, intfID_));
      entry->updateState(state);
    } else {
      XLOG(ERR) << "Failed to set Existing entry: " << ip.str();
    }
  }
}

template <typename NTable>
void NeighborCacheImpl<NTable>::updateEntryState(
    AddressType ip,
    NeighborEntryState state) {
  auto entry = getCacheEntry(ip);
  if (entry) {
    entry->updateState(state);
  }
}

template <typename NTable>
void NeighborCacheImpl<NTable>::updateEntryClassID(
    AddressType ip,
    std::optional<cfg::AclLookupClass> classID) {
  auto entry = getCacheEntry(ip);

  if (entry) {
    entry->updateClassID(classID);

    auto updateClassIDFn =
        [this, ip, classID](const std::shared_ptr<SwitchState>& state) {
          std::shared_ptr<SwitchState> newState{state};

          auto* intf = state->getInterfaces()->getNodeIf(intfID_).get();
          auto* table = intf->template getNeighborTable<NTable>().get();

          auto node = table->getNodeIf(ip.str());
          if (node) {
            auto fields = EntryFields(
                node->getIP(),
                node->getMac(),
                node->getPort(),
                node->getIntfID(),
                node->getState(),
                classID,
                node->getEncapIndex(),
                node->getIsLocal());

            table = table->modify(&intf, &newState);

            table->updateEntry(fields);
          }

          return newState;
        };

    auto classIDStr = classID.has_value()
        ? folly::to<std::string>(static_cast<int>(classID.value()))
        : "None";
    sw_->updateState(
        folly::to<std::string>(
            "NeighborCache configure lookup classID: ",
            classIDStr,
            " for " + ip.str()),
        std::move(updateClassIDFn));
  }
}

template <typename NTable>
NeighborCacheEntry<NTable>* NeighborCacheImpl<NTable>::addOrUpdateEntryInternal(
    const EntryFields& fields,
    NeighborEntryState state,
    state::NeighborEntryType type) {
  auto entry = getCacheEntry(fields.ip);
  if (entry) {
    auto changed = !entry->fieldsMatch(fields);
    if (changed) {
      updateEntryFields(entry, fields);
    }
    entry->updateState(state);
    return changed ? entry : nullptr;
  } else {
    auto to_store = std::make_shared<Entry>(fields, evb_, cache_, state, type);
    entry = to_store.get();
    setCacheEntry(std::move(to_store));
  }
  return entry;
}

template <typename NTable>
bool NeighborCacheImpl<NTable>::exceedsMacLimit(
    const std::shared_ptr<SwitchState>& state,
    const PortDescriptor& port,
    VlanID vlanID,
    folly::MacAddress mac) const {
  auto limit = MacTableUtils::getMaxL2EntriesPerPort(
      state, port, *sw_->getScopeResolver());
  return limit &&
      MacTableUtils::exceedsMacLimit(state, port, vlanID, mac, *limit);
}

// Reads a state snapshot from the neighbor cache thread. If it races with an
// error-disable, the MAC guard in MacTableUtils still keeps the MAC off the
// port.
template <typename NTable>
bool NeighborCacheImpl<NTable>::isNewEntryOnMacLimitDisabledPort(
    AddressType ip,
    const PortDescriptor& port) {
  if (getCacheEntry(ip) ||
      !MacTableUtils::isMacLimitErrorDisabled(sw_->getState(), port)) {
    return false;
  }
  XLOG(DBG2) << "Not adding neighbor " << ip.str() << " on " << port.str()
             << ", error-disabled for exceeding its MAC limit";
  return true;
}

template <typename NTable>
bool NeighborCacheImpl<NTable>::isNewEntryOverNeighborLimit(
    AddressType ip,
    const PortDescriptor& port) {
  // Resolved neighbors, including ones moving between ports, are not new
  auto entry = getCacheEntry(ip);
  if (entry && !entry->isPending()) {
    return false;
  }
  const auto state = sw_->getState();
  const auto switchSettings = MacTableUtils::getSwitchSettingsForPort(
      state, port, *sw_->getScopeResolver());
  const auto limit =
      switchSettings ? switchSettings->getMaxNeighborsPerPort() : std::nullopt;
  if (!limit || *limit <= 0) {
    return false;
  }
  int32_t count{0};
  auto reachesLimit = [&](const auto& nbrTable) {
    for (const auto& [nbrIp, nbrEntry] : std::as_const(*nbrTable)) {
      if (!nbrEntry->isPending() && nbrEntry->getPort() == port &&
          ++count >= *limit) {
        return true;
      }
    }
    return false;
  };
  // A port's neighbors can only be on its own interfaces: its port router
  // interface, or the interfaces of the VLANs it is a member of.
  std::vector<int32_t> intfIds;
  if (port.isPhysicalPort()) {
    if (const auto portNode = state->getPorts()->getNodeIf(port.phyPortID())) {
      intfIds = portNode->getInterfaceIDs();
    }
  } else if (port.isAggregatePort()) {
    if (const auto aggPort =
            state->getAggregatePorts()->getNodeIf(port.aggPortID())) {
      intfIds = aggPort->getInterfaceIDs()->toThrift();
    }
  }
  const bool atLimit = [&] {
    for (auto intfId : intfIds) {
      const auto intf = state->getInterfaces()->getNodeIf(InterfaceID(intfId));
      if (intf &&
          (reachesLimit(intf->getArpTable()) ||
           reachesLimit(intf->getNdpTable()))) {
        return true;
      }
    }
    return false;
  }();
  if (!atLimit) {
    return false;
  }
  XLOG_EVERY_MS(ERR, 5000) << "Not adding neighbor " << ip.str() << ", "
                           << port.str() << " is at its limit of " << *limit
                           << " neighbors";
  sw_->stats()->neighborPortLimitDrop();
  return true;
}

template <typename NTable>
bool NeighborCacheImpl<NTable>::setPendingEntry(
    AddressType ip,
    PortDescriptor port,
    bool force) {
  if (!force && getCacheEntry(ip)) {
    // only overwrite an existing entry with a pending entry if we say it is
    // ok with the 'force' parameter
    return false;
  }
  if (isNewEntryOnMacLimitDisabledPort(ip, port)) {
    return false;
  }
  auto entry = addOrUpdateEntryInternal(
      EntryFields(ip, intfID_, NeighborState::PENDING),
      NeighborEntryState::INCOMPLETE,
      state::NeighborEntryType::DYNAMIC_ENTRY);

  if (entry && !programPendingEntry(entry, std::move(port), force)) {
    XLOG(ERR) << "Failed to program pending entry: " << ip.str();
    removeEntry(ip);
    return false;
  }
  return entry != nullptr;
}

template <typename NTable>
bool NeighborCacheImpl<NTable>::setPuntPendingEntry(
    AddressType ip,
    PortID ingressPort) {
  if (getCacheEntry(ip)) {
    return false;
  }
  if (FLAGS_max_punt_pending_neighbor_entries_per_port > 0 &&
      ingressPortToNumPuntPendingEntries_[ingressPort] >=
          FLAGS_max_punt_pending_neighbor_entries_per_port) {
    sw_->stats()->pendingNeighborLimitDrop();
    return false;
  }
  if (!setPendingEntry(ip, PortDescriptor(PortID(0)))) {
    return false;
  }
  ++ingressPortToNumPuntPendingEntries_[ingressPort];
  puntPendingIpToIngressPort_[ip] = ingressPort;
  if (FLAGS_max_punt_neighbor_probes > 0) {
    getCacheEntry(ip)->limitProbes(FLAGS_max_punt_neighbor_probes);
  }
  return true;
}

template <typename NTable>
void NeighborCacheImpl<NTable>::processEntry(AddressType ip) {
  auto entry = getCacheEntry(ip);
  if (!entry) {
    return;
  }
  entry->process();
  if (entry->getState() == NeighborEntryState::EXPIRED) {
    flushEntry(ip);
    return;
  }
  if constexpr (std::is_same_v<AddressType, folly::IPAddressV6>) {
    // A resolved desired peer never expires: once its probes are exhausted it
    // stays in PROBE with slow retries, and PROBE does not touch SwitchState,
    // so it would stay programmed as reachable with a stale MAC/port. Mark it
    // pending (as on port down) so we stop forwarding to it, and keep probing
    // with multicast solicitations until the peer answers.
    if (FLAGS_ndp_demote_unresponsive_desired_peer &&
        FLAGS_ndp_static_neighbor &&
        (entry->getState() == NeighborEntryState::PROBE) &&
        entry->isSlowRetrying() && !entry->isPending() &&
        entry->getPort().isPhysicalPort() &&
        sw_->hasQualifiedConfiguredDesiredPeer(entry->getIntfID(), ip)) {
      auto port = entry->getPort();
      XLOG(WARN) << "Desired peer " << ip.str() << " on interface " << intfID_
                 << " did not answer probes on " << port.str()
                 << ", marking neighbor pending";
      setPendingEntry(ip, port, true /* force */);
    }
  }
}

template <typename NTable>
NeighborCacheEntry<NTable>* NeighborCacheImpl<NTable>::getCacheEntry(
    AddressType ip) const {
  auto it = entries_.find(ip);
  if (it != entries_.end()) {
    return it->second.get();
  }
  return nullptr;
}

template <typename NTable>
void NeighborCacheImpl<NTable>::setCacheEntry(std::shared_ptr<Entry> entry) {
  const auto& ip = entry->getIP();
  entries_[ip] = std::move(entry);
}

template <typename NTable>
void NeighborCacheImpl<NTable>::updateEntryFields(
    Entry* entry,
    const EntryFields& fields) {
  entry->updateFields(fields);
  if (!entry->isPending()) {
    releasePuntPendingEntry(entry->getIP());
  }
}

template <typename NTable>
void NeighborCacheImpl<NTable>::releasePuntPendingEntry(AddressType ip) {
  auto it = puntPendingIpToIngressPort_.find(ip);
  if (it == puntPendingIpToIngressPort_.end()) {
    return;
  }
  --ingressPortToNumPuntPendingEntries_[it->second];
  puntPendingIpToIngressPort_.erase(it);
}

template <typename NTable>
bool NeighborCacheImpl<NTable>::removeEntry(AddressType ip) {
  auto it = entries_.find(ip);
  if (it == entries_.end()) {
    return false;
  }
  releasePuntPendingEntry(ip);

  entries_.erase(it);

  return true;
}

template <typename NTable>
template <typename VlanOrIntfT>
bool NeighborCacheImpl<NTable>::flushEntryFromSwitchState(
    std::shared_ptr<SwitchState>* state,
    AddressType ip,
    VlanOrIntfT* vlanOrIntf) {
  auto* table = vlanOrIntf->template getNeighborTable<NTable>().get();
  const auto& entry = table->getNodeIf(ip.str());
  if (!entry) {
    return false;
  }

  table = table->modify(&vlanOrIntf, state);
  table->removeNode(ip.str());
  return true;
}

template <typename NTable>
bool NeighborCacheImpl<NTable>::flushEntryBlocking(AddressType ip) {
  bool flushed{false};
  flushEntry(ip, &flushed);
  return flushed;
}

template <typename NTable>
void NeighborCacheImpl<NTable>::flushEntry(AddressType ip, bool* flushed) {
  // remove from cache
  if (!removeEntry(ip)) {
    if (flushed) {
      *flushed = false;
    }
    return;
  }

  // flush from SwitchState
  auto updateFn = [this, ip, flushed](const std::shared_ptr<SwitchState>& state)
      -> std::shared_ptr<SwitchState> {
    std::shared_ptr<SwitchState> newState{state};

    auto* intf = newState->getInterfaces()->getNode(intfID_).get();
    bool flushedEntry = flushEntryFromSwitchState(&newState, ip, intf);

    auto oldEntry = intf->getNeighborTable<NTable>()->getNodeIf(ip.str());
    if (intf->needL2EntryForNeighbor() && oldEntry &&
        ncachehelpers::isReachable(oldEntry)) {
      newState = StaticL2ForNeighborSwSwitchUpdater::pruneMacEntry(
          newState, intf->getVlanID(), oldEntry);
    }

    if (flushedEntry) {
      if (flushed) {
        *flushed = true;
      }
      return newState;
    }
    return nullptr;
  };

  if (flushed) {
    // need a blocking state update if the caller wants to know if an entry
    // was actually flushed
    if (isHwUpdateProtected()) {
      try {
        sw_->updateStateWithHwFailureProtection(
            "flush neighbor entry with hw failure protection",
            std::move(updateFn));
      } catch (const FbossHwUpdateError& e) {
        XLOG(ERR) << "Failed to program flush neighbor entry: " << e.what();
        sw_->stats()->neighborTableUpdateFailure();
      }
    } else {
      sw_->updateStateBlocking("flush neighbor entry", std::move(updateFn));
    }
  } else {
    sw_->updateState("remove neighbor entry: " + ip.str(), std::move(updateFn));
  }
}

template <typename NTable>
std::unique_ptr<typename NeighborCacheImpl<NTable>::EntryFields>
NeighborCacheImpl<NTable>::cloneEntryFields(AddressType ip) {
  auto entry = getCacheEntry(ip);
  if (entry) {
    return std::make_unique<EntryFields>(entry->getFields());
  }
  return nullptr;
}

template <typename NTable>
void NeighborCacheImpl<NTable>::portDown(PortDescriptor port) {
  for (auto item : entries_) {
    if (item.second->getPort() != port) {
      continue;
    }

    // TODO(aeckert): It would be nicer if we could just mark this
    // entry stale on port down so we don't need to unprogram the
    // entry (for fast port flaps).  However, we have seen packet
    // losses if we start forwarding packets on a port up event before
    // we receive a neighbor reply so it may not be worth leaving it
    // programmed. Also we need to notify the HwSwitch for ECMP expand
    // when the port comes back up and changing an entry from pending
    // to reachable is how we currently do this.
    setPendingEntry(item.second->getIP(), port, true);
  }
}

template <typename NTable>
void NeighborCacheImpl<NTable>::portFlushEntries(PortDescriptor port) {
  std::vector<AddressType> entriesToFlush;
  for (auto item : entries_) {
    if (item.second->getPort() != port) {
      continue;
    }
    entriesToFlush.push_back(item.second->getIP());
  }

  for (const auto& ip : entriesToFlush) {
    XLOG(DBG2) << "Flush neighbor entry " << ip.str() << " on port " << port;
    flushEntry(ip);
  }
}

template <typename NTable>
void NeighborCacheImpl<NTable>::removeEntriesOnPort(
    const PortDescriptor& port) {
  std::vector<AddressType> entriesToRemove;
  for (const auto& item : entries_) {
    if (item.second->getPort() == port) {
      entriesToRemove.push_back(item.first);
    }
  }
  for (const auto& ip : entriesToRemove) {
    removeEntry(ip);
  }
}

template <typename NTable>
void NeighborCacheImpl<NTable>::clearEntries() {
  entries_.clear();
  puntPendingIpToIngressPort_.clear();
  ingressPortToNumPuntPendingEntries_.clear();
}

template <typename NTable>
template <typename NeighborEntryThrift>
std::list<NeighborEntryThrift> NeighborCacheImpl<NTable>::getCacheData() const {
  std::list<NeighborEntryThrift> thriftEntries;
  for (const auto& item : entries_) {
    NeighborEntryThrift thriftEntry;
    item.second->populateThriftEntry(thriftEntry);
    thriftEntries.push_back(thriftEntry);
  }
  return thriftEntries;
}

template <typename NTable>
template <typename NeighborEntryThrift>
std::optional<NeighborEntryThrift> NeighborCacheImpl<NTable>::getCacheData(
    AddressType ip) const {
  std::optional<NeighborEntryThrift> cachedNeighborEntry;
  auto entry = getCacheEntry(ip);
  if (entry) {
    NeighborEntryThrift thriftEntry;
    entry->populateThriftEntry(thriftEntry);
    cachedNeighborEntry = std::move(thriftEntry);
  }
  return cachedNeighborEntry;
}

} // namespace facebook::fboss
