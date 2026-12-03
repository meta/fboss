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

#include <boost/container/flat_map.hpp>
#include <boost/container/flat_set.hpp>
#include <memory>
#include <vector>

#include <folly/IPAddress.h>
#include <folly/MacAddress.h>

#include "fboss/agent/gen-cpp2/switch_config_types.h"
#include "fboss/agent/state/LabelForwardingEntry.h"
#include "fboss/agent/state/PortDescriptor.h"
#include "fboss/agent/state/Route.h"
#include "fboss/agent/types.h"

namespace facebook::fboss {
class Interface;
class SwitchState;
class RouteUpdateWrapper;
class HwAsic;
class SwSwitch;
} // namespace facebook::fboss

namespace facebook::fboss::utility {

template <typename IPAddrT>
std::optional<IPAddrT> getLinkLocalIp() {
  if constexpr (std::is_same_v<folly::IPAddressV6, IPAddrT>) {
    return IPAddrT("fe80:face:b11c::1");
  }
  return std::nullopt;
}
template <typename IPAddrT>
struct EcmpNextHop {
  EcmpNextHop(
      IPAddrT _ip,
      PortDescriptor _portDesc,
      folly::MacAddress _mac,
      InterfaceID _intf)
      : ip(_ip),
        portDesc(_portDesc),
        mac(_mac),
        intf(_intf),
        linkLocalNhopIp(getLinkLocalIp<IPAddrT>()) {}
  IPAddrT ip;
  PortDescriptor portDesc;
  folly::MacAddress mac;
  InterfaceID intf;
  std::optional<IPAddrT> linkLocalNhopIp;
};

template <typename IPAddrT>
struct EcmpMplsNextHop {
  EcmpMplsNextHop(
      IPAddrT _ip,
      PortDescriptor _portDesc,
      folly::MacAddress _mac,
      InterfaceID _intf,
      LabelForwardingAction _action)
      : ip(_ip),
        portDesc(_portDesc),
        mac(_mac),
        intf(_intf),
        action(std::move(_action)),
        linkLocalNhopIp(getLinkLocalIp<IPAddrT>()) {}
  IPAddrT ip;
  PortDescriptor portDesc;
  folly::MacAddress mac;
  InterfaceID intf;
  LabelForwardingAction action;
  std::optional<IPAddrT> linkLocalNhopIp;
};

/*
 * Find ports in VLANS where the port in question is the only port in that
 * VLAN. Useful in setting up ECMP paths with loopbacks, without the risk of
 * creating dataplane floods
 */
boost::container::flat_set<PortDescriptor> getSingleVlanOrRoutedCabledPorts(
    const SwSwitch* sw);

template <typename AddrT, typename NextHopT>
class BaseEcmpSetupHelper {
 public:
  static auto constexpr kIsV6 = std::is_same<AddrT, folly::IPAddressV6>::value;

  explicit BaseEcmpSetupHelper(std::optional<bool> needL2EntryForNeighbor);
  virtual NextHopT nhop(PortDescriptor portDesc) const = 0;
  const std::vector<NextHopT>& getNextHops() const {
    return nhops_;
  }
  virtual ~BaseEcmpSetupHelper() {}
  virtual std::vector<PortDescriptor> ecmpPortDescs(int width) const;
  PortDescriptor ecmpPortDescriptorAt(int index) const {
    return ecmpPortDescs(index + 1)[index];
  }
  AddrT ip(PortDescriptor portDesc) const {
    return nhop(portDesc).ip;
  }
  bool forAggregatePorts() const {
    CHECK(!portDesc2Interface_.empty());
    return ecmpPortDescriptorAt(0).isAggregatePort();
  }

  /*
   * resolveNextHops and unresolveNextHops resolves/unresolves the list
   * of port descriptors. The port descriptors can be a physical port or
   * a trunk.
   */
  std::shared_ptr<SwitchState> resolveNextHops(
      const std::shared_ptr<SwitchState>& inputState,
      const boost::container::flat_set<PortDescriptor>& portDescs,
      bool useLinkLocal = false,
      std::optional<int64_t> encapIdx = std::nullopt) const;

  std::shared_ptr<SwitchState> unresolveNextHops(
      const std::shared_ptr<SwitchState>& inputState,
      const boost::container::flat_set<PortDescriptor>& portDescs,
      bool useLinkLocal = false) const;

  std::shared_ptr<SwitchState> resolveNextHop(
      const std::shared_ptr<SwitchState>& inputState,
      const NextHopT& nhop,
      bool useLinkLocal = false,
      std::optional<int64_t> encapIdx = std::nullopt) const;

  std::shared_ptr<SwitchState> unresolveNextHop(
      const std::shared_ptr<SwitchState>& inputState,
      const NextHopT& nhop,
      bool useLinkLocal = false) const;

  virtual void computeNextHops(
      const std::shared_ptr<SwitchState>& inputState,
      std::optional<folly::MacAddress> mac,
      bool forProdConfig,
      const std::set<cfg::PortType>& portTypes) = 0;

  std::optional<VlanID> getVlan(
      const PortDescriptor& port,
      const std::shared_ptr<SwitchState>& state) const;

  std::optional<InterfaceID> getInterface(
      const PortDescriptor& port,
      const std::shared_ptr<SwitchState>& state) const;

 private:
  std::shared_ptr<SwitchState> resolveNextHopsImpl(
      const std::shared_ptr<SwitchState>& inputState,
      const boost::container::flat_set<PortDescriptor>& portDescs,
      bool resolve,
      bool useLinkLocal,
      std::optional<int64_t> encapIdx) const;

  std::shared_ptr<SwitchState> resolveVlanRifNextHop(
      const std::shared_ptr<SwitchState>& inputState,
      const NextHopT& nhop,
      const std::shared_ptr<Interface>& intf,
      bool useLinkLocal) const;

  std::shared_ptr<SwitchState> unresolveVlanRifNextHop(
      const std::shared_ptr<SwitchState>& inputState,
      const NextHopT& nhop,
      const std::shared_ptr<Interface>& intf,
      bool useLinkLocal) const;
  std::shared_ptr<SwitchState> resolvePortRifNextHop(
      const std::shared_ptr<SwitchState>& inputState,
      const NextHopT& nhop,
      const std::shared_ptr<Interface>& intf,
      bool useLinkLocal,
      std::optional<int64_t> encapIdx) const;

  std::shared_ptr<SwitchState> unresolvePortRifNextHop(
      const std::shared_ptr<SwitchState>& inputState,
      const NextHopT& nhop,
      const std::shared_ptr<Interface>& intf,
      bool useLinkLocal) const;

  std::optional<bool> needL2EntryForNeighbor_;

 protected:
  boost::container::flat_map<PortDescriptor, InterfaceID>
  computePortDesc2Interface(
      const std::shared_ptr<SwitchState>& inputState,
      const std::set<cfg::PortType>& portTypes) const;

  bool needL2EntryForNeighbor(const Interface& intf) const;

  std::vector<NextHopT> nhops_;
  boost::container::flat_map<PortDescriptor, InterfaceID> portDesc2Interface_;
};

template <typename IPAddrT>
class EcmpSetupTargetedPorts
    : public BaseEcmpSetupHelper<IPAddrT, EcmpNextHop<IPAddrT>> {
 public:
  using BaseEcmpSetupHelperT =
      BaseEcmpSetupHelper<IPAddrT, EcmpNextHop<IPAddrT>>;
  using RouteT = typename Route<IPAddrT>::Prefix;
  using EcmpNextHopT = EcmpNextHop<IPAddrT>;
  explicit EcmpSetupTargetedPorts(
      const std::shared_ptr<SwitchState>& inputState,
      RouterID routerId = RouterID(0),
      const std::set<cfg::PortType>& portTypes =
          {cfg::PortType::INTERFACE_PORT, cfg::PortType::HYPER_PORT},
      std::optional<bool> needL2EntryForNeighbor = std::nullopt)
      : EcmpSetupTargetedPorts(
            inputState,
            std::nullopt,
            routerId,
            false,
            portTypes,
            needL2EntryForNeighbor) {}

  EcmpSetupTargetedPorts(
      const std::shared_ptr<SwitchState>& inputState,
      bool forProdConfig,
      const std::set<cfg::PortType>& portTypes,
      std::optional<bool> needL2EntryForNeighbor = std::nullopt)
      : EcmpSetupTargetedPorts(
            inputState,
            std::nullopt,
            RouterID(0),
            forProdConfig,
            portTypes,
            needL2EntryForNeighbor) {}

  explicit EcmpSetupTargetedPorts(
      const std::shared_ptr<SwitchState>& inputState,
      bool needL2EntryForNeighbor,
      RouterID routerId = RouterID(0))
      : EcmpSetupTargetedPorts(
            inputState,
            needL2EntryForNeighbor,
            std::nullopt,
            routerId,
            false,
            {cfg::PortType::INTERFACE_PORT, cfg::PortType::HYPER_PORT}) {}

  EcmpSetupTargetedPorts(
      const std::shared_ptr<SwitchState>& inputState,
      bool needL2EntryForNeighbor,
      bool forProdConfig,
      const std::set<cfg::PortType>& portTypes)
      : EcmpSetupTargetedPorts(
            inputState,
            needL2EntryForNeighbor,
            std::nullopt,
            RouterID(0),
            forProdConfig,
            portTypes) {}

  EcmpSetupTargetedPorts(
      const std::shared_ptr<SwitchState>& inputState,
      bool needL2EntryForNeighbor,
      std::optional<folly::MacAddress> nextHopMac,
      RouterID routerId = RouterID(0),
      bool forProdConfig = false,
      const std::set<cfg::PortType>& portTypes =
          {cfg::PortType::INTERFACE_PORT, cfg::PortType::HYPER_PORT})
      : EcmpSetupTargetedPorts(
            inputState,
            nextHopMac,
            routerId,
            forProdConfig,
            portTypes,
            needL2EntryForNeighbor) {}

  EcmpSetupTargetedPorts(
      const std::shared_ptr<SwitchState>& inputState,
      std::optional<folly::MacAddress> nextHopMac,
      RouterID routerId = RouterID(0),
      bool forProdConfig = false,
      const std::set<cfg::PortType>& portTypes =
          {cfg::PortType::INTERFACE_PORT, cfg::PortType::HYPER_PORT},
      std::optional<bool> needL2EntryForNeighbor = std::nullopt);

  virtual ~EcmpSetupTargetedPorts() override {}
  EcmpNextHopT nhop(PortDescriptor portDesc) const override;

  RouterID getRouterId() const {
    return routerId_;
  }

  void programRoutes(
      std::unique_ptr<RouteUpdateWrapper> wrapper,
      const boost::container::flat_set<PortDescriptor>& nhops,
      const std::vector<RouteT>& prefixes = {RouteT{IPAddrT(), 0}},
      const std::vector<NextHopWeight>& weights = std::vector<NextHopWeight>(),
      std::optional<RouteCounterID> counterID = std::nullopt,
      const std::optional<bool>& disableTTLDecrement = std::nullopt) const {
    programRoutes(
        wrapper.get(),
        nhops,
        prefixes,
        weights,
        counterID,
        disableTTLDecrement);
  }
  void programRoutes(
      RouteUpdateWrapper* wrapper,
      const boost::container::flat_set<PortDescriptor>& nhops,
      const std::vector<RouteT>& prefixes = {RouteT{IPAddrT(), 0}},
      const std::vector<NextHopWeight>& weights = std::vector<NextHopWeight>(),
      std::optional<RouteCounterID> counterID = std::nullopt,
      const std::optional<bool>& disableTTLDecrement = std::nullopt) const;

  void programRoutes(
      std::unique_ptr<RouteUpdateWrapper> wrapper,
      const std::vector<boost::container::flat_set<PortDescriptor>>& nhops,
      const std::vector<RouteT>& prefixes = {RouteT{IPAddrT(), 0}},
      const std::vector<std::vector<NextHopWeight>>& weights =
          std::vector<std::vector<NextHopWeight>>(),
      std::optional<RouteCounterID> counterID = std::nullopt,
      const std::optional<bool>& disableTTLDecrement = std::nullopt) const {
    programRoutes(
        wrapper.get(),
        nhops,
        prefixes,
        weights,
        counterID,
        disableTTLDecrement);
  }
  void programRoutes(
      RouteUpdateWrapper* wrapper,
      const std::vector<boost::container::flat_set<PortDescriptor>>& nhops,
      const std::vector<RouteT>& prefixes = {RouteT{IPAddrT(), 0}},
      const std::vector<std::vector<NextHopWeight>>& weights =
          std::vector<std::vector<NextHopWeight>>(),
      std::optional<RouteCounterID> counterID = std::nullopt,
      const std::optional<bool>& disableTTLDecrement = std::nullopt) const;

  void programMplsRoutes(
      std::unique_ptr<RouteUpdateWrapper> wrapper,
      const boost::container::flat_set<PortDescriptor>& portDescriptors,
      std::map<PortDescriptor, LabelForwardingAction::LabelStack> stacks,
      const std::vector<LabelID>& labels,
      LabelForwardingAction::LabelForwardingType labelActionType,
      const std::vector<NextHopWeight>& weights = std::vector<NextHopWeight>(),
      std::optional<RouteCounterID> counterID = std::nullopt) const;

  void programIp2MplsRoutes(
      std::unique_ptr<RouteUpdateWrapper> wrapper,
      const boost::container::flat_set<PortDescriptor>& portDescriptors,
      std::map<PortDescriptor, LabelForwardingAction::LabelStack> stacks,
      const std::vector<RouteT>& prefixes = {RouteT{IPAddrT(), 0}},
      const std::vector<NextHopWeight>& weights =
          std::vector<NextHopWeight>()) const;

  void unprogramRoutes(
      std::unique_ptr<RouteUpdateWrapper> wrapper,
      const std::vector<RouteT>& prefixes = {RouteT{IPAddrT(), 0}}) const {
    unprogramRoutes(wrapper.get(), prefixes);
  }
  void unprogramRoutes(
      RouteUpdateWrapper* wrapper,
      const std::vector<RouteT>& prefixes = {RouteT{IPAddrT(), 0}}) const;

 private:
  virtual void computeNextHops(
      const std::shared_ptr<SwitchState>& inputState,
      std::optional<folly::MacAddress> mac = std::nullopt,
      bool forProdConfig = false,
      const std::set<cfg::PortType>& portTypes = {
          cfg::PortType::INTERFACE_PORT,
          cfg::PortType::HYPER_PORT}) override;
  RouteNextHopSet setupMplsNexthops(
      const boost::container::flat_set<PortDescriptor>& portDescriptors,
      std::map<PortDescriptor, LabelForwardingAction::LabelStack>& stacks,
      LabelForwardingAction::LabelForwardingType labelActionType,
      const std::vector<NextHopWeight>& weights) const;
  void addRoutesToUpdater(
      RouteUpdateWrapper* wrapper,
      const boost::container::flat_set<PortDescriptor>& nhops,
      const std::vector<RouteT>& prefixes = {RouteT{IPAddrT(), 0}},
      const std::vector<NextHopWeight>& weights = std::vector<NextHopWeight>(),
      const std::optional<RouteCounterID>& counterID = std::nullopt,
      const std::optional<bool>& disableTTLDecrement = std::nullopt) const;

  RouterID routerId_;
};

using BaseEcmpSetupHelper4L3 =
    BaseEcmpSetupHelper<folly::IPAddressV4, EcmpNextHop<folly::IPAddressV4>>;
using BaseEcmpSetupHelper6L3 =
    BaseEcmpSetupHelper<folly::IPAddressV6, EcmpNextHop<folly::IPAddressV6>>;

using EcmpSetupTargetedPorts4 = EcmpSetupTargetedPorts<folly::IPAddressV4>;
using EcmpSetupTargetedPorts6 = EcmpSetupTargetedPorts<folly::IPAddressV6>;

template <typename IPAddrT>
class MplsEcmpSetupTargetedPorts
    : public BaseEcmpSetupHelper<IPAddrT, EcmpMplsNextHop<IPAddrT>> {
 public:
  using BaseEcmpSetupHelperT =
      BaseEcmpSetupHelper<IPAddrT, EcmpMplsNextHop<IPAddrT>>;

  explicit MplsEcmpSetupTargetedPorts(
      const std::shared_ptr<SwitchState>& inputState,
      bool needL2EntryForNeighbor,
      Label topLabel,
      LabelForwardingAction::LabelForwardingType actionType,
      bool forProdConfig = false,
      const std::set<cfg::PortType>& portTypes =
          {cfg::PortType::INTERFACE_PORT, cfg::PortType::HYPER_PORT})
      : MplsEcmpSetupTargetedPorts(
            inputState,
            topLabel,
            actionType,
            forProdConfig,
            portTypes,
            needL2EntryForNeighbor) {}

  explicit MplsEcmpSetupTargetedPorts(
      const std::shared_ptr<SwitchState>& inputState,
      Label topLabel,
      LabelForwardingAction::LabelForwardingType actionType,
      bool forProdConfig = false,
      const std::set<cfg::PortType>& portTypes =
          {cfg::PortType::INTERFACE_PORT, cfg::PortType::HYPER_PORT},
      std::optional<bool> needL2EntryForNeighbor = std::nullopt)
      : BaseEcmpSetupHelper<IPAddrT, EcmpMplsNextHop<IPAddrT>>(
            needL2EntryForNeighbor),
        topLabel_(topLabel),
        actionType_(actionType) {
    computeNextHops(inputState, std::nullopt, forProdConfig, portTypes);
  }

  virtual EcmpMplsNextHop<IPAddrT> nhop(PortDescriptor portDesc) const override;

  void setupECMPForwarding(
      const std::shared_ptr<SwitchState>& inputState,
      std::unique_ptr<RouteUpdateWrapper> updater,
      const boost::container::flat_set<PortDescriptor>& nhops,
      const std::vector<NextHopWeight>& weights =
          std::vector<NextHopWeight>()) const;

  LabelForwardingAction getLabelForwardingAction(PortDescriptor port) const;

 private:
  virtual void computeNextHops(
      const std::shared_ptr<SwitchState>& inputState,
      std::optional<folly::MacAddress> mac = std::nullopt,
      bool forProdConfig = false,
      const std::set<cfg::PortType>& portTypes = {
          cfg::PortType::INTERFACE_PORT,
          cfg::PortType::HYPER_PORT}) override;

  Label topLabel_;
  LabelForwardingAction::LabelForwardingType actionType_;
};

template <typename IPAddrT>
class EcmpSetupAnyNPorts {
 public:
  using RouteT = typename Route<IPAddrT>::Prefix;
  using EcmpNextHopT = EcmpNextHop<IPAddrT>;
  explicit EcmpSetupAnyNPorts(
      const std::shared_ptr<SwitchState>& inputState,
      RouterID routerId = RouterID(0),
      const std::set<cfg::PortType>& portTypes =
          {cfg::PortType::INTERFACE_PORT, cfg::PortType::HYPER_PORT},
      std::optional<bool> needL2EntryForNeighbor = std::nullopt)
      : EcmpSetupAnyNPorts(
            inputState,
            std::nullopt,
            routerId,
            false,
            portTypes,
            needL2EntryForNeighbor) {}

  explicit EcmpSetupAnyNPorts(
      const std::shared_ptr<SwitchState>& inputState,
      bool needL2EntryForNeighbor,
      RouterID routerId = RouterID(0),
      const std::set<cfg::PortType>& portTypes =
          {cfg::PortType::INTERFACE_PORT, cfg::PortType::HYPER_PORT})
      : EcmpSetupAnyNPorts(
            inputState,
            needL2EntryForNeighbor,
            std::nullopt,
            routerId,
            false,
            portTypes) {}

  EcmpSetupAnyNPorts(
      const std::shared_ptr<SwitchState>& inputState,
      bool needL2EntryForNeighbor,
      const std::optional<folly::MacAddress>& nextHopMac,
      RouterID routerId = RouterID(0),
      bool forProdConfig = false,
      const std::set<cfg::PortType>& portTypes =
          {cfg::PortType::INTERFACE_PORT, cfg::PortType::HYPER_PORT})
      : EcmpSetupAnyNPorts(
            inputState,
            nextHopMac,
            routerId,
            forProdConfig,
            portTypes,
            needL2EntryForNeighbor) {}

  EcmpSetupAnyNPorts(
      const std::shared_ptr<SwitchState>& inputState,
      const std::optional<folly::MacAddress>& nextHopMac,
      RouterID routerId = RouterID(0),
      bool forProdConfig = false,
      const std::set<cfg::PortType>& portTypes =
          {cfg::PortType::INTERFACE_PORT, cfg::PortType::HYPER_PORT},
      std::optional<bool> needL2EntryForNeighbor = std::nullopt)
      : ecmpSetupTargetedPorts_(
            inputState,
            nextHopMac,
            routerId,
            forProdConfig,
            portTypes,
            needL2EntryForNeighbor) {}

  EcmpNextHopT nhop(size_t id) const {
    return getNextHops()[id];
  }
  const std::vector<EcmpNextHopT>& getNextHops() const {
    return ecmpSetupTargetedPorts_.getNextHops();
  }
  IPAddrT ip(size_t id) const {
    return nhop(id).ip;
  }
  IPAddrT ip(PortDescriptor port) const {
    return ecmpSetupTargetedPorts_.ip(port);
  }
  std::optional<IPAddrT> linkLocalIp(size_t id) const {
    return getLinkLocalIp<IPAddrT>();
  }
  std::optional<IPAddrT> linkLocalIp(PortDescriptor port) const {
    return getLinkLocalIp<IPAddrT>();
  }

  RouterID getRouterId() const {
    return ecmpSetupTargetedPorts_.getRouterId();
  }
  std::vector<PortDescriptor> ecmpPortDescs(int width) const;
  PortDescriptor ecmpPortDescriptorAt(int index) const {
    return ecmpPortDescs(index + 1)[index];
  }

  /*
   * resolveNextHops and unresolveNextHops resolves/unresolves the first
   * numNextHops stored in setup helper created during the setup.
   */
  std::shared_ptr<SwitchState> resolveNextHops(
      const std::shared_ptr<SwitchState>& inputState,
      size_t numNextHops,
      bool useLinkLocal = false,
      std::optional<int64_t> encapIdx = std::nullopt) const;
  std::shared_ptr<SwitchState> unresolveNextHops(
      const std::shared_ptr<SwitchState>& inputState,
      size_t numNextHops,
      bool useLinkLocal = false) const;

  /*
   * Targeted resolve. Resolve only a subset of next hops.
   * This is useful, in cases where we don't care which
   * N ports get picked for ECMP group, but later want to
   * selectively control which of the next hops want have
   * their ARP/NDP resolved
   */
  std::shared_ptr<SwitchState> resolveNextHops(
      const std::shared_ptr<SwitchState>& inputState,
      const boost::container::flat_set<PortDescriptor>& portDescs,
      bool useLinkLocal = false,
      std::optional<int64_t> encapIdx = std::nullopt) const;

  // targeted unresolve
  std::shared_ptr<SwitchState> unresolveNextHops(
      const std::shared_ptr<SwitchState>& inputState,
      const boost::container::flat_set<PortDescriptor>& portDescs,
      bool useLinkLocal = false) const;

  void programRoutes(
      std::unique_ptr<RouteUpdateWrapper> wrapper,
      size_t width,
      const std::vector<RouteT>& prefixes = {RouteT{IPAddrT(), 0}},
      const std::vector<NextHopWeight>& weights = std::vector<NextHopWeight>(),
      const std::optional<bool>& disableTTLDecrement = std::nullopt) const {
    programRoutes(wrapper.get(), width, prefixes, weights, disableTTLDecrement);
  }

  void programRoutes(
      RouteUpdateWrapper* wrapper,
      size_t width,
      const std::vector<RouteT>& prefixes = {RouteT{IPAddrT(), 0}},
      const std::vector<NextHopWeight>& weights = std::vector<NextHopWeight>(),
      const std::optional<bool>& disableTTLDecrement = std::nullopt) const;

  void programRoutes(
      std::unique_ptr<RouteUpdateWrapper> updater,
      const boost::container::flat_set<PortDescriptor>& portDescs,
      const std::vector<RouteT>& prefixes,
      const std::vector<NextHopWeight>& weights = std::vector<NextHopWeight>(),
      const std::optional<bool>& disableTTLDecrement = std::nullopt) const {
    programRoutes(
        updater.get(), portDescs, prefixes, weights, disableTTLDecrement);
  }

  void programRoutes(
      RouteUpdateWrapper* updater,
      const boost::container::flat_set<PortDescriptor>& portDescs,
      const std::vector<RouteT>& prefixes,
      const std::vector<NextHopWeight>& weights = std::vector<NextHopWeight>(),
      const std::optional<bool>& disableTTLDecrement = std::nullopt) const;

  void programIp2MplsRoutes(
      std::unique_ptr<RouteUpdateWrapper> wrapper,
      size_t width,
      const std::vector<RouteT>& prefixes = {RouteT{IPAddrT(), 0}},
      std::vector<LabelForwardingAction::LabelStack> stacks = {{10010}},
      const std::vector<NextHopWeight>& weights =
          std::vector<NextHopWeight>()) const;

  void unprogramRoutes(
      std::unique_ptr<RouteUpdateWrapper> wrapper,
      const std::vector<RouteT>& prefixes = {RouteT{IPAddrT(), 0}}) const {
    unprogramRoutes(wrapper.get(), prefixes);
  }

  void unprogramRoutes(
      RouteUpdateWrapper* wrapper,
      const std::vector<RouteT>& prefixes = {RouteT{IPAddrT(), 0}}) const;

  std::optional<VlanID> getVlan(
      const PortDescriptor& port,
      const std::shared_ptr<SwitchState>& state) const {
    return ecmpSetupTargetedPorts_.getVlan(port, state);
  }

  boost::container::flat_set<PortDescriptor> getPortDescs(int width) const;

 private:
  EcmpSetupTargetedPorts<IPAddrT> ecmpSetupTargetedPorts_;
};

template <typename IPAddrT>
class MplsEcmpSetupAnyNPorts {
 public:
  using EcmpNextHopT = EcmpMplsNextHop<IPAddrT>;
  MplsEcmpSetupAnyNPorts(
      const std::shared_ptr<SwitchState>& inputState,
      bool needL2EntryForNeighbor,
      Label topLabel,
      LabelForwardingAction::LabelForwardingType actionType)
      : MplsEcmpSetupAnyNPorts(
            inputState,
            topLabel,
            actionType,
            needL2EntryForNeighbor) {}

  MplsEcmpSetupAnyNPorts(
      const std::shared_ptr<SwitchState>& inputState,
      Label topLabel,
      LabelForwardingAction::LabelForwardingType actionType,
      std::optional<bool> needL2EntryForNeighbor = std::nullopt)
      : mplsEcmpSetupTargetedPorts_(
            inputState,
            topLabel,
            actionType,
            false,
            {cfg::PortType::INTERFACE_PORT, cfg::PortType::HYPER_PORT},
            needL2EntryForNeighbor) {}

  void setupECMPForwarding(
      const std::shared_ptr<SwitchState>& inputState,
      std::unique_ptr<RouteUpdateWrapper> updater,
      size_t width,
      const std::vector<NextHopWeight>& weights =
          std::vector<NextHopWeight>()) const;

  EcmpNextHopT nhop(size_t id) const {
    return getNextHops()[id];
  }
  const std::vector<EcmpNextHopT>& getNextHops() const {
    return mplsEcmpSetupTargetedPorts_.getNextHops();
  }
  IPAddrT ip(size_t id) const {
    return nhop(id).ip;
  }

  std::vector<PortDescriptor> ecmpPortDescs(int width) const;
  PortDescriptor ecmpPortDescriptorAt(int index) const {
    return ecmpPortDescs(index + 1)[index];
  }

  /*
   * resolveNextHops and unresolveNextHops resolves/unresolves the first
   * numNextHops stored in setup helper created during the setup.
   */
  std::shared_ptr<SwitchState> resolveNextHops(
      const std::shared_ptr<SwitchState>& inputState,
      size_t numNextHops,
      bool useLinkLocal = false) const;
  std::shared_ptr<SwitchState> unresolveNextHops(
      const std::shared_ptr<SwitchState>& inputState,
      size_t numNextHops,
      bool useLinkLocal = false) const;

  /*
   * Targeted resolve. Resolve only a subset of next hops.
   * This is useful, in cases where we don't care which
   * N ports get picked for ECMP group, but later want to
   * selectively control which of the next hops want have
   * their ARP/NDP resolved
   */
  std::shared_ptr<SwitchState> resolveNextHops(
      const std::shared_ptr<SwitchState>& inputState,
      const boost::container::flat_set<PortDescriptor>& portDescs,
      bool useLinkLocal = false) const;

  // targeted unresolve
  std::shared_ptr<SwitchState> unresolveNextHops(
      const std::shared_ptr<SwitchState>& inputState,
      const boost::container::flat_set<PortDescriptor>& portDescs,
      bool useLinkLocal = false) const;

  boost::container::flat_set<PortDescriptor> getPortDescs(int width) const;

 private:
  MplsEcmpSetupTargetedPorts<IPAddrT> mplsEcmpSetupTargetedPorts_;
};

using EcmpSetupAnyNPorts4 = EcmpSetupAnyNPorts<folly::IPAddressV4>;
using EcmpSetupAnyNPorts6 = EcmpSetupAnyNPorts<folly::IPAddressV6>;

} // namespace facebook::fboss::utility
