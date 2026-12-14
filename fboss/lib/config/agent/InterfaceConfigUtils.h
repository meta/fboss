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

#include "fboss/agent/gen-cpp2/switch_config_types.h"
#include "fboss/agent/types.h"

namespace facebook::fboss {
class HwAsic;
namespace utility {

cfg::Interface createVlanInterfaceConfig(
    InterfaceID interfaceID,
    VlanID vlanID);

// Create a port-router interface, bound to portID instead of a VLAN.
cfg::Interface createPortInterfaceConfig(
    InterfaceID interfaceID,
    PortID portID);

// Interface type for the front-panel router interfaces of a generated config.
// Chenab (NVIDIA Spectrum) configs bind router interfaces to ports and keep
// only the default VLAN; other ASICs use one VLAN interface per port. This is
// separate from the HW test utility getInterfaceType(), which also selects
// PORT for ASICs whose production configs still use VLAN interfaces.
cfg::InterfaceType getDefaultInterfaceType(const HwAsic& asic);

// Add the portless fbossLoopback0 VLAN interface and its backing VLAN for an
// NPU. Classic VLAN-RIF NPUs use VLAN/interface 10. NPUs whose pipeline
// requires a VLAN RIF over the adapter-owned default VLAN use interface 10 on
// the default VLAN previously added by addDefaultVlan(). Non-NPU switch types
// receive no loopback interface.
void addDefaultLoopbackInterface(cfg::SwitchConfig& config, const HwAsic& asic);

} // namespace utility
} // namespace facebook::fboss
