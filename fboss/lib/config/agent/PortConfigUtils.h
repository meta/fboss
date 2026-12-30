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

#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "fboss/agent/gen-cpp2/switch_config_types.h"
#include "fboss/agent/types.h"
#include "fboss/lib/config/agent/VlanConfigUtils.h"
#include "fboss/lib/if/gen-cpp2/fboss_common_types.h"

namespace facebook::fboss {
class PlatformMapping;
namespace utility {

/*
 * Utilities for generating and editing port-related portions of an agent
 * SwitchConfig. This library is shared by FBOSS hardware tests and the fboss2
 * config CLI so both paths use the same configuration logic.
 */

struct SafeProfileSelectionOptions {
  cfg::AsicType asicType{cfg::AsicType::ASIC_TYPE_FAKE};
  // When true, ports outside requiredPorts may be omitted or subsumed.
  bool supportsAddRemovePort{false};
  bool dualStageRdsw3q2q{false};
  bool preferOpticalProfiles{false};
  // Ports which must coexist in the resulting configuration. When unset,
  // every port in each supplied group is required.
  std::optional<std::set<PortID>> requiredPorts;
};

using PortProfileMap = std::map<PortID, cfg::PortProfileID>;
using PortProfileSupportMap =
    std::map<std::string, std::vector<cfg::PortProfileID>>;

struct PortProfileRequest {
  std::string portName;
  cfg::PortProfileID profileID;
};

struct ResolvedPortProfileRequest {
  std::string portName;
  PortID portID;
  cfg::PortProfileID profileID;
  cfg::PortSpeed speed;
  bool wasPresent;
};

// Selects one compatible profile per controlling-port group and returns that
// profile for every port which must be present in the resulting config. The
// fastest safe profile wins; when requested, equal-speed interface and
// management profiles prefer optical when available.
PortProfileMap getSafeProfileIDs(
    const PlatformMapping& platformMapping,
    const std::map<PortID, std::vector<PortID>>&
        controllingPortToSubsidiaryPorts,
    const SafeProfileSelectionOptions& options);

// Per-NPU portless loopback interfaces on dual-NPU SUSW platforms. These have
// no member ports, so SwitchInfo::loopbackIntfId is what binds each one to
// its owning ASIC. Mirrors FBOSS_LOOPBACKS_INTF / FBOSS_LOOPBACK1_INTF in
// neteng/fboss/coop/defines.py.
auto constexpr kNpu0LoopbackIntfId = 10;
auto constexpr kNpu1LoopbackIntfId = 11;

// Bare port body. Speed derived from PlatformMapping (nullopt ->
// cfg::PortSpeed::DEFAULT). Sets name/portType/scope (from
// mapping->getPlatformPort(id).mapping()), logicalID=id, profileID,
// state=DISABLED, speed, ingressVlan. Does NOT set routable.
cfg::Port createDefaultPortConfig(
    const PlatformMapping* platformMapping,
    PortID id,
    cfg::PortProfileID profileID,
    int32_t ingressVlan);

// Basic building blocks for a routed NPU interface or management port. Callers
// may adjust policy-specific fields before inserting the returned objects into
// a config.
cfg::Port createRoutedPortConfig(
    const PlatformMapping& platformMapping,
    PortID id,
    cfg::PortProfileID profileID,
    VlanID ingressVlan);

// As above, but restricted to INTERFACE_PORT.
cfg::Port createInterfacePortConfig(
    const PlatformMapping& platformMapping,
    PortID id,
    cfg::PortProfileID profileID,
    VlanID ingressVlan);
cfg::VlanPort createVlanPortConfig(PortID portID, VlanID vlanID);

// Routed ports are built in two steps, which callers can compose:
//  - L2: addPortToConfig() appends the Port for the port type in the platform
//    mapping.
//  - L3: addRouterInterfaceToConfig() appends the router interface for that
//    Port, plus its Vlan and VlanPort for a VLAN interface.
// addRoutedPortToConfig() runs both for the common case. More port and
// interface types are meant to be added to these steps so the HW test config
// utilities can share them.

// L2 step: append the Port for platform port id, of the type its platform
// mapping gives, and return it. The Port is routable with the L3 parser, takes
// its speed from profileID, has ingressVlan 0 and stays DISABLED. Only
// INTERFACE_PORT and MANAGEMENT_PORT are supported so far. Throws FbossError,
// leaving config unchanged, for any other port type or a port already in
// config. The returned reference is invalidated by the next append to
// config.ports().
cfg::Port& addPortToConfig(
    cfg::SwitchConfig& config,
    const PlatformMapping& platformMapping,
    PortID id,
    cfg::PortProfileID profileID);

// L3 step: append the router interface for port, which must be an element of
// config.ports() (for example from addPortToConfig()), and return it. A VLAN
// interface also appends its Vlan and VlanPort, using interfaceID as the VLAN
// ID, and sets the port's ingressVlan; a PORT interface binds to the port and
// adds no VLAN. No IP addresses are assigned. The interface of a
// MANAGEMENT_PORT needs platformType: platforms whose COOP templates keep the
// management interface logically up get a virtual interface with state sync
// disabled. Throws FbossError, leaving config unchanged, for another interface
// type, a reserved or used interface ID, or a management port without
// platformType. Does not check whether port already has an interface. The
// returned reference is invalidated by the next append to config.interfaces().
cfg::Interface& addRouterInterfaceToConfig(
    cfg::SwitchConfig& config,
    cfg::Port& port,
    InterfaceID interfaceID,
    cfg::InterfaceType interfaceType,
    std::optional<PlatformType> platformType);

// Lowest ID in [minId, maxId] not used by any vlan id or any interface intfID
// in config, so it is free both as an interface ID and, for a VLAN routed port,
// as the matching VLAN ID. Throws FbossError if none free.
int32_t allocateFreeInterfaceId(
    const cfg::SwitchConfig& config,
    int32_t minId = kInterfaceVlanIdMin,
    int32_t maxId = kInterfaceVlanIdMax);

// Append a routed port: addPortToConfig() followed by
// addRouterInterfaceToConfig(). platformType decides whether a management
// port's interface is virtual. Throws FbossError, leaving config unchanged,
// for any input either step rejects.
void addRoutedPortToConfig(
    cfg::SwitchConfig& config,
    const PlatformMapping& platformMapping,
    PortID id,
    cfg::PortProfileID profileID,
    InterfaceID interfaceID,
    cfg::InterfaceType interfaceType,
    PlatformType platformType);

// How a port is removed from the config.
enum class PortRemovalMode {
  // Drop the port entry (and its vlanPort).
  Erase,
  // Keep the port entry but set its state to DISABLED. Used by platforms that
  // do not support adding/removing ports at runtime.
  Disable,
};

struct PortProfileChangeResult {
  std::vector<ResolvedPortProfileRequest> requestedPorts;
  std::map<PortID, std::string> subsumedPorts;
};

// Applies a batch atomically. Existing ports have profile and speed updated,
// missing interface ports are created with an allocated interface ID (and, for
// interfaceType VLAN, a VLAN of the same ID), and subsumed ports are returned
// for the caller to erase or disable as needed.
// Every requested profile must be supported by the platform mapping. A
// non-empty entry in qsfpSupportedProfiles additionally constrains that port
// to profiles supported by its transceiver; absent or empty entries fall back
// to platform-only validation.
PortProfileChangeResult applyPortProfileChanges(
    cfg::SwitchConfig& config,
    const PlatformMapping& platformMapping,
    const std::vector<PortProfileRequest>& requests,
    const PortProfileSupportMap& qsfpSupportedProfiles = {},
    cfg::InterfaceType interfaceType = cfg::InterfaceType::VLAN);

// Removes `portsToRemove` from `config`. In Erase mode each port and its
// vlanPort are dropped; in Disable mode each port is kept but set to DISABLED
// (vlanPorts/vlans/interfaces untouched). When `pruneEmptyVlansAndInterfaces`
// is set (Erase mode only), vlans left with no member vlanPort are dropped
// along with the VLAN interface on each (originally-empty and default vlans are
// preserved), and the port-router (PORT-type) interface bound to each removed
// port is dropped. Vlan membership is judged by vlanPorts, so tagged/multi-vlan
// members are handled and no vlanPort is left pointing at a dropped vlan.
void removePortsFromConfig(
    cfg::SwitchConfig& config,
    const std::set<PortID>& portsToRemove,
    PortRemovalMode mode = PortRemovalMode::Erase,
    bool pruneEmptyVlansAndInterfaces = true);

} // namespace utility
} // namespace facebook::fboss
