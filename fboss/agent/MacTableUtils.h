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

#include <set>

#include "fboss/agent/L2Entry.h"
#include "fboss/agent/state/SwitchState.h"

namespace facebook::fboss {

class SwitchIdScopeResolver;
class SwitchSettings;
class SwitchState;
class Vlan;

class MacTableUtils {
 public:
  static std::shared_ptr<SwitchState> updateMacTable(
      const std::shared_ptr<SwitchState>& state,
      L2Entry l2Entry,
      L2EntryUpdateType l2EntryUpdateType);

  static std::shared_ptr<SwitchState> updateOrAddEntryWithClassID(
      const std::shared_ptr<SwitchState>& state,
      VlanID vlanID,
      const std::shared_ptr<MacEntry>& macEntry,
      cfg::AclLookupClass classID);

  static std::shared_ptr<SwitchState> removeClassIDForEntry(
      const std::shared_ptr<SwitchState>& state,
      VlanID vlanID,
      const std::shared_ptr<MacEntry>& macEntry);

  static std::shared_ptr<SwitchState> updateOrAddStaticEntry(
      const std::shared_ptr<SwitchState>& state,
      const PortDescriptor& port,
      VlanID vlan,
      folly::MacAddress mac,
      std::optional<bool> configured = std::nullopt);

  static std::shared_ptr<SwitchState> removeEntry(
      const std::shared_ptr<SwitchState>& state,
      VlanID vlan,
      folly::MacAddress mac);

  // Removes learned and neighbor-created MACs; static MACs from config stay.
  static std::shared_ptr<SwitchState> removeUnconfiguredEntriesForPort(
      const std::shared_ptr<SwitchState>& state,
      const PortDescriptor& port);

  // An aggregate port is error-disabled when every member port is.
  static bool isMacLimitErrorDisabled(
      const std::shared_ptr<SwitchState>& state,
      const PortDescriptor& port);

  // VLANs the port is in; for an aggregate port, its member ports' VLANs.
  static std::set<VlanID> getPortVlans(
      const std::shared_ptr<SwitchState>& state,
      const PortDescriptor& port);

  // Physical ports error-disabled for exceeding their MAC limit
  static int numMacLimitErrorDisabledPorts(
      const std::shared_ptr<SwitchState>& state);

  // Port name and ID for logs; an aggregate port also lists its members.
  static std::string describePort(
      const std::shared_ptr<SwitchState>& state,
      const PortDescriptor& port);

  // Learned and neighbor-created MACs; static MACs from config don't count.
  static uint32_t countUnconfiguredEntriesForPort(
      const std::shared_ptr<SwitchState>& state,
      const PortDescriptor& port);

  // Settings of the switch a physical or aggregate port belongs to, or null.
  static std::shared_ptr<SwitchSettings> getSwitchSettingsForPort(
      const std::shared_ptr<SwitchState>& state,
      const PortDescriptor& port,
      const SwitchIdScopeResolver& scopeResolver);

  static std::optional<int32_t> getMaxL2EntriesPerPort(
      const std::shared_ptr<SwitchState>& state,
      const PortDescriptor& port,
      const SwitchIdScopeResolver& scopeResolver);

  // Whether adding `mac` on `port` would take the port over `limit` MACs. A MAC
  // already on the port doesn't add to the count.
  static bool exceedsMacLimit(
      const std::shared_ptr<SwitchState>& state,
      const PortDescriptor& port,
      VlanID vlan,
      folly::MacAddress mac,
      int32_t limit);

  // For an aggregate port, every member port is error-disabled.
  static std::shared_ptr<SwitchState> errorDisablePortForMacLimit(
      const std::shared_ptr<SwitchState>& state,
      const PortDescriptor& port);

  static std::shared_ptr<SwitchState> updateOrAddStaticEntryIfNbrExists(
      const std::shared_ptr<SwitchState>& state,
      VlanID vlan,
      folly::MacAddress mac,
      std::optional<cfg::AclLookupClass> classID = std::nullopt);
};

} // namespace facebook::fboss
