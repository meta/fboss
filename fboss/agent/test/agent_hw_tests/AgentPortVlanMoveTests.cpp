// Copyright (c) Meta Platforms, Inc. and affiliates.

#include <gtest/gtest.h>
#include <netinet/icmp6.h>

#include "fboss/agent/NeighborUpdater.h"
#include "fboss/agent/TxPacket.h"
#include "fboss/agent/packet/PktFactory.h"
#include "fboss/agent/state/Interface.h"
#include "fboss/agent/state/Port.h"
#include "fboss/agent/state/Vlan.h"
#include "fboss/agent/test/AgentHwTest.h"
#include "fboss/agent/test/TestUtils.h"
#include "fboss/agent/test/utils/ConfigUtils.h"
#include "fboss/agent/test/utils/L2LearningUpdateObserverUtil.h"
#include "fboss/agent/test/utils/MacTestUtils.h"
#include "fboss/lib/CommonUtils.h"

namespace facebook::fboss {

namespace {
const folly::MacAddress kLearnedMac{"02:00:00:00:00:01"};
const folly::MacAddress kNeighborMac{"02:00:00:00:00:02"};

template <typename AddrT>
AddrT hostAddr(
    const std::shared_ptr<SwitchState>& state,
    InterfaceID intfID,
    uint8_t host) {
  for (const auto& [addr, _] :
       state->getInterfaces()->getNode(intfID)->getAddressesCopy()) {
    if constexpr (std::is_same_v<AddrT, folly::IPAddressV4>) {
      if (addr.isV4()) {
        auto bytes = addr.asV4().toByteArray();
        bytes[3] = host;
        return folly::IPAddressV4(bytes);
      }
    } else {
      if (addr.isV6() && !addr.isLinkLocal()) {
        auto bytes = addr.asV6().toByteArray();
        bytes[15] = host;
        return folly::IPAddressV6(bytes);
      }
    }
  }
  throw FbossError("No address on interface ", intfID);
}
} // namespace

class AgentPortVlanMoveTest : public AgentHwTest {
 protected:
  void setCmdLineFlagOverrides() const override {
    AgentHwTest::setCmdLineFlagOverrides();
    // Neighbors are resolved and removed through the neighbor cache
    FLAGS_disable_neighbor_updates = false;
  }

  std::vector<ProductionFeature> getProductionFeaturesVerified()
      const override {
    return {ProductionFeature::VLAN, ProductionFeature::MAC_LEARNING};
  }

  cfg::SwitchConfig initialConfig(
      const AgentEnsemble& ensemble) const override {
    auto switchId = getSwitchIdUnderTest(ensemble);
    auto ports = ensemble.masterLogicalPortIds({switchId});
    auto config = utility::onePortPerInterfaceConfig(
        ensemble.getSw(), {ports[0], ports[1]});
    config.switchSettings()->l2LearningMode() = cfg::L2LearningMode::SOFTWARE;
    return config;
  }

  PortID movedPort() const {
    return masterLogicalPortIds()[0];
  }

  VlanID vlanOf(PortID port) const {
    return getProgrammedState()->getPorts()->getNode(port)->getIngressVlan();
  }

  // From the initial config, so it holds across the move and warm boot.
  VlanID initialVlanOf(PortID port) const {
    auto config = initialConfig(*getAgentEnsemble());
    for (const auto& portCfg : *config.ports()) {
      if (PortID(*portCfg.logicalID()) == port) {
        return VlanID(*portCfg.ingressVlan());
      }
    }
    throw FbossError("No config for port ", port);
  }

  InterfaceID intfOf(VlanID vlan) const {
    return getProgrammedState()->getVlans()->getNode(vlan)->getInterfaceID();
  }

  void learnMac(PortID port, folly::MacAddress mac) {
    L2LearningUpdateObserverUtil observer;
    observer.startObserving(getAgentEnsemble());
    auto txPacket = utility::makeEthTxPacket(
        getSw(),
        vlanOf(port),
        mac,
        folly::MacAddress::BROADCAST,
        ETHERTYPE::ETHERTYPE_LLDP);
    getAgentEnsemble()->ensureSendPacketOutOfPort(std::move(txPacket), port);
    observer.waitForLearningUpdates(1, 5);
    observer.stopObserving();
  }

  void resolveNeighbors(InterfaceID intf, PortID port, uint8_t host) {
    auto state = getProgrammedState();
    auto updater = getSw()->getNeighborUpdater();
    updater
        ->receivedArpMineForIntf(
            intf,
            hostAddr<folly::IPAddressV4>(state, intf, host),
            kNeighborMac,
            PortDescriptor(port),
            ArpOpCode::ARP_OP_REPLY)
        .get();
    updater
        ->receivedNdpMineForIntf(
            intf,
            hostAddr<folly::IPAddressV6>(state, intf, host),
            kNeighborMac,
            PortDescriptor(port),
            ICMPv6Type::ICMPV6_TYPE_NDP_NEIGHBOR_ADVERTISEMENT,
            ND_NA_FLAG_SOLICITED | ND_NA_FLAG_OVERRIDE)
        .get();
    waitForStateUpdates(getSw());
  }

  void movePortToVlan(PortID port, VlanID vlan) {
    auto config = initialConfig(*getAgentEnsemble());
    for (auto& vlanPort : *config.vlanPorts()) {
      if (PortID(*vlanPort.logicalPort()) == port) {
        vlanPort.vlanID() = vlan;
      }
    }
    for (auto& portCfg : *config.ports()) {
      if (PortID(*portCfg.logicalID()) == port) {
        portCfg.ingressVlan() = vlan;
      }
    }
    applyNewConfig(config);
  }

  void verifyNeighbors(InterfaceID intf, uint8_t host, bool programmed) {
    auto state = getProgrammedState();
    for (const auto& ip :
         {folly::IPAddress(hostAddr<folly::IPAddressV4>(state, intf, host)),
          folly::IPAddress(hostAddr<folly::IPAddressV6>(state, intf, host))}) {
      WITH_RETRIES({
        auto intfNode = getProgrammedState()->getInterfaces()->getNode(intf);
        bool inState = ip.isV4()
            ? intfNode->getArpTable()->getEntryIf(ip.asV4()) != nullptr
            : intfNode->getNdpTable()->getEntryIf(ip.asV6()) != nullptr;
        EXPECT_EVENTUALLY_EQ(inState, programmed);
        auto neighborInfo = getNeighborInfo(intf, ip);
        EXPECT_EVENTUALLY_EQ(*neighborInfo.exists(), programmed);
        if (programmed) {
          EXPECT_EVENTUALLY_FALSE(*neighborInfo.isProgrammedToCpu());
        }
      });
    }
  }

  void verifyNoMacsOnPort(VlanID vlan, PortID port) {
    WITH_RETRIES({
      for (const auto& [_, macEntry] : std::as_const(*getProgrammedState()
                                                          ->getVlans()
                                                          ->getNode(vlan)
                                                          ->getMacTable())) {
        EXPECT_EVENTUALLY_NE(macEntry->getPort(), PortDescriptor(port));
      }
      for (const auto& l2Entry : utility::getL2Table(getSw(), true)) {
        bool onPortInVlan = *l2Entry.vlanID() == static_cast<int32_t>(vlan) &&
            *l2Entry.port() == static_cast<int32_t>(port);
        EXPECT_EVENTUALLY_FALSE(onPortInVlan)
            << "L2 entry " << *l2Entry.mac() << " type "
            << apache::thrift::util::enumNameSafe(*l2Entry.l2EntryType());
      }
    });
  }

 private:
  utility::NeighborInfo getNeighborInfo(
      InterfaceID intfID,
      const folly::IPAddress& ip) {
    auto state = getProgrammedState();
    auto intf = state->getInterfaces()->getNode(intfID);
    auto switchId = getSw()->getScopeResolver()->scope(intf, state).switchId();
    IfAndIP neighbor;
    neighbor.interfaceID() = intfID;
    neighbor.ip() = facebook::network::toBinaryAddress(ip);
    utility::NeighborInfo neighborInfo;
    getAgentEnsemble()->getHwAgentTestClient(switchId)->sync_getNeighborInfo(
        neighborInfo, neighbor);
    return neighborInfo;
  }
};

TEST_F(AgentPortVlanMoveTest, flushesMacsAndNeighborsOfMovedPort) {
  constexpr uint8_t kOldHost = 10;
  constexpr uint8_t kNewHost = 11;
  const auto oldVlan = initialVlanOf(movedPort());
  const auto newVlan = initialVlanOf(masterLogicalPortIds()[1]);

  auto setup = [&]() {
    // Keep learnt MACs from aging out, so only the move removes them.
    utility::setMacAgeTimerSeconds(getAgentEnsemble(), 0);

    learnMac(movedPort(), kLearnedMac);
    resolveNeighbors(intfOf(oldVlan), movedPort(), kOldHost);
    verifyNeighbors(intfOf(oldVlan), kOldHost, true);

    movePortToVlan(movedPort(), newVlan);
    resolveNeighbors(intfOf(newVlan), movedPort(), kNewHost);
  };
  auto verify = [&]() {
    verifyNeighbors(intfOf(oldVlan), kOldHost, false);
    verifyNoMacsOnPort(oldVlan, movedPort());
    verifyNeighbors(intfOf(newVlan), kNewHost, true);
  };
  verifyAcrossWarmBoots(setup, verify);
}

} // namespace facebook::fboss
