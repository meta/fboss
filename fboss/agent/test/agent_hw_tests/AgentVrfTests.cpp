// Copyright (c) Meta Platforms, Inc. and affiliates.

#include "fboss/agent/test/AgentHwTest.h"

#include "fboss/agent/TxPacket.h"
#include "fboss/agent/packet/EthHdr.h"
#include "fboss/agent/packet/PktFactory.h"
#include "fboss/agent/test/EcmpSetupHelper.h"
#include "fboss/agent/test/ResourceLibUtil.h"
#include "fboss/agent/test/TestUtils.h"
#include "fboss/agent/test/gen-cpp2/production_features_types.h"
#include "fboss/agent/test/utils/AgentTestAddressConstants.h"
#include "fboss/agent/test/utils/ConfigUtils.h"
#include "fboss/agent/test/utils/PortStatsTestUtils.h"
#include "fboss/agent/test/utils/RouteTestUtils.h"
#include "fboss/lib/CommonUtils.h"

#include <folly/IPAddress.h>

namespace facebook::fboss {

namespace {
const RouterID kTestVrf{1001};
const RoutePrefixV6 kTestPrefix{folly::IPAddressV6("2001:db8:100::"), 64};
} // namespace

class AgentVrfTest : public AgentHwTest {
 public:
  std::vector<ProductionFeature> getProductionFeaturesVerified()
      const override {
    return {ProductionFeature::MULTI_VRF};
  }

 protected:
  cfg::SwitchConfig initialConfig(
      const AgentEnsemble& ensemble) const override {
    auto config = AgentHwTest::initialConfig(ensemble);
    const auto mac = ensemble.getLocalMac(getSwitchIdUnderTest(ensemble));
    for (auto& intf : *config.interfaces()) {
      intf.mac() = mac.toString();
    }
    return config;
  }

  enum class PacketSource { FrontPanel, Nos };

  void runMultipleVrfTest(
      bool deleteAndRecreateVrf,
      PacketSource packetSource = PacketSource::FrontPanel);

  static std::vector<PortID> vrfPorts(const std::vector<PortID>& ports) {
    std::vector<PortID> vrfPorts{ports[0], ports[1]};
    if (ports.size() > 3) {
      vrfPorts.push_back(ports[3]);
    }
    return vrfPorts;
  }

  // Add kTestVrf and move the interfaces of vrfPorts() into it. Done in cold
  // boot setup only: the VRF and bindings persist across warm boot.
  void bindVrfPorts() {
    VrfEntry vrf;
    vrf.vrfId() = kTestVrf;
    getSw()->addVrfs({vrf});
    std::map<InterfaceID, RouterID> interfaceVrfs;
    for (const auto& port : vrfPorts(masterLogicalInterfacePortIds())) {
      interfaceVrfs.emplace(interfaceOf(port), kTestVrf);
    }
    getSw()->updateInterfaceVrfs(interfaceVrfs);
  }

  PortID ingressPort() const {
    return masterLogicalInterfacePortIds()[0];
  }
  PortID vrfEgressPort() const {
    return masterLogicalInterfacePortIds()[1];
  }
  PortID defaultVrfEgressPort() const {
    return masterLogicalInterfacePortIds()[2];
  }
  // Second kTestVrf egress port, when there are enough ports
  PortID vrfSecondEgressPort() const {
    return masterLogicalInterfacePortIds()[3];
  }

  utility::EcmpSetupTargetedPorts6 ecmpHelper(RouterID vrf) const {
    return utility::EcmpSetupTargetedPorts6(getProgrammedState(), vrf);
  }

  void programRoute(
      RouterID vrf,
      PortID egressPort,
      const RoutePrefixV6& prefix = kTestPrefix) {
    programRoute(vrf, {PortDescriptor(egressPort)}, prefix);
  }

  void programRoute(
      RouterID vrf,
      const boost::container::flat_set<PortDescriptor>& nhops,
      const RoutePrefixV6& prefix = kTestPrefix) {
    resolveNeighbors(vrf, nhops);
    auto helper = ecmpHelper(vrf);
    auto wrapper = getSw()->getRouteUpdater();
    helper.programRoutes(&wrapper, nhops, {prefix});
  }

  void resolveNeighbors(
      RouterID vrf,
      const boost::container::flat_set<PortDescriptor>& nhops) {
    auto helper = ecmpHelper(vrf);
    applyNewState([&](const std::shared_ptr<SwitchState>& in) {
      return helper.resolveNextHops(in, nhops);
    });
  }

  InterfaceID interfaceOf(PortID port) const {
    return getProgrammedState()->getInterfaceIDForPort(PortDescriptor(port));
  }

  folly::MacAddress packetSrcMac() const {
    auto intfMac =
        getMacForFirstInterfaceWithPortsForTesting(getProgrammedState());
    return utility::MacAddressGenerator().get(intfMac.u64HBO() + 1);
  }

  // Sent out of port and looped back, so routed in port's VRF
  std::unique_ptr<TxPacket> makePacket(
      PortID port,
      const folly::IPAddressV6& dstIp =
          folly::IPAddressV6("2001:db8:100::1")) const {
    auto intfMac =
        getMacForFirstInterfaceWithPortsForTesting(getProgrammedState());
    std::optional<VlanID> vlan;
    if (getVlanIDForTx()) {
      vlan =
          getProgrammedState()->getPorts()->getNodeIf(port)->getIngressVlan();
    }
    return utility::makeUDPTxPacket(
        getSw(),
        vlan,
        packetSrcMac(),
        intfMac,
        folly::IPAddressV6(kTestSrcIpV6),
        dstIp,
        kTestSrcPort,
        kTestDstPort);
  }

  std::unique_ptr<TxPacket> makeL3Packet(
      PortID port,
      const folly::IPAddressV6& dstIp) const {
    auto pkt = makePacket(port, dstIp);
    folly::io::Cursor cursor(pkt->buf());
    const EthHdr ethHeader(cursor);
    pkt->buf()->trimStart(ethHeader.size());
    return pkt;
  }
};

TEST_F(AgentVrfTest, RouteInVrf) {
  auto setup = [this]() {
    bindVrfPorts();
    programRoute(kTestVrf, vrfEgressPort());
    programRoute(RouterID(0), defaultVrfEgressPort());
  };

  auto verify = [this]() {
    EXPECT_TRUE(
        utility::isRouteToNexthop(
            kTestPrefix.network(),
            kTestPrefix.mask(),
            ecmpHelper(kTestVrf).ip(PortDescriptor(vrfEgressPort())),
            *getAgentEnsemble(),
            kTestVrf));
    EXPECT_TRUE(
        utility::isRouteToNexthop(
            kTestPrefix.network(),
            kTestPrefix.mask(),
            ecmpHelper(RouterID(0)).ip(PortDescriptor(defaultVrfEgressPort())),
            *getAgentEnsemble()));

    learnL2EntryIfPending(packetSrcMac(), ingressPort());
    auto vrfOutBefore =
        utility::getPortOutPkts(getLatestPortStats(vrfEgressPort()));
    auto defaultVrfOutBefore =
        utility::getPortOutPkts(getLatestPortStats(defaultVrfEgressPort()));
    // Looped back into ingressPort, so routed in kTestVrf
    getSw()->sendPacketOutOfPortAsync(makePacket(ingressPort()), ingressPort());
    WITH_RETRIES({
      EXPECT_EVENTUALLY_EQ(
          utility::getPortOutPkts(getLatestPortStats(vrfEgressPort())),
          vrfOutBefore + 1);
    });
    EXPECT_EQ(
        utility::getPortOutPkts(getLatestPortStats(defaultVrfEgressPort())),
        defaultVrfOutBefore);

    // Without a route in kTestVrf, the packet is dropped rather than routed
    // by the default VRF route
    auto vrfHelper = ecmpHelper(kTestVrf);
    {
      auto wrapper = getSw()->getRouteUpdater();
      vrfHelper.unprogramRoutes(&wrapper, {kTestPrefix});
    }
    // Loopback ingress is not counted, so wait for the packet to be sent
    auto sentBefore =
        utility::getPortOutPkts(getLatestPortStats(ingressPort()));
    vrfOutBefore = utility::getPortOutPkts(getLatestPortStats(vrfEgressPort()));
    defaultVrfOutBefore =
        utility::getPortOutPkts(getLatestPortStats(defaultVrfEgressPort()));
    getSw()->sendPacketOutOfPortAsync(makePacket(ingressPort()), ingressPort());
    WITH_RETRIES({
      EXPECT_EVENTUALLY_GT(
          utility::getPortOutPkts(getLatestPortStats(ingressPort())),
          sentBefore);
    });
    EXPECT_EQ(
        utility::getPortOutPkts(getLatestPortStats(vrfEgressPort())),
        vrfOutBefore);
    EXPECT_EQ(
        utility::getPortOutPkts(getLatestPortStats(defaultVrfEgressPort())),
        defaultVrfOutBefore);

    // Restore the route for the next verify
    auto wrapper = getSw()->getRouteUpdater();
    vrfHelper.programRoutes(
        &wrapper, {PortDescriptor(vrfEgressPort())}, {kTestPrefix});
  };

  verifyAcrossWarmBoots(setup, verify);
}

TEST_F(AgentVrfTest, MoveInterfaceAtRuntime) {
  if (masterLogicalInterfacePortIds().size() < 4) {
    GTEST_SKIP() << "Needs 4 interface ports";
  }
  auto setup = [this]() {
    bindVrfPorts();
    programRoute(
        kTestVrf,
        {PortDescriptor(vrfEgressPort()),
         PortDescriptor(vrfSecondEgressPort())});
    programRoute(RouterID(0), defaultVrfEgressPort());
  };

  auto verify = [this]() {
    auto outPkts = [this](PortID port) {
      return utility::getPortOutPkts(getLatestPortStats(port));
    };
    auto movingIntf = interfaceOf(vrfSecondEgressPort());

    // The kTestVrf ECMP route keeps its next hop on the other interface
    getSw()->updateInterfaceVrfs({{movingIntf, RouterID(0)}});
    learnL2EntryIfPending(packetSrcMac(), ingressPort());
    auto vrfBefore = outPkts(vrfEgressPort());
    auto movedBefore = outPkts(vrfSecondEgressPort());
    for (int i = 0; i < 10; ++i) {
      getSw()->sendPacketOutOfPortAsync(
          makePacket(ingressPort()), ingressPort());
    }
    WITH_RETRIES(
        { EXPECT_EVENTUALLY_EQ(outPkts(vrfEgressPort()), vrfBefore + 10); });
    EXPECT_EQ(outPkts(vrfSecondEgressPort()), movedBefore);

    // The moved interface routes in the default VRF
    learnL2EntryIfPending(packetSrcMac(), vrfSecondEgressPort());
    auto defaultBefore = outPkts(defaultVrfEgressPort());
    getSw()->sendPacketOutOfPortAsync(
        makePacket(vrfSecondEgressPort()), vrfSecondEgressPort());
    WITH_RETRIES({
      EXPECT_EVENTUALLY_EQ(outPkts(defaultVrfEgressPort()), defaultBefore + 1);
    });

    // Move it back for the next verify
    getSw()->updateInterfaceVrfs({{movingIntf, kTestVrf}});
    resolveNeighbors(kTestVrf, {PortDescriptor(vrfSecondEgressPort())});
    EXPECT_EQ(
        getProgrammedState()->getInterfaceVrfs()->getVrf(movingIntf), kTestVrf);
  };

  verifyAcrossWarmBoots(setup, verify);
}

void AgentVrfTest::runMultipleVrfTest(
    bool deleteAndRecreateVrf,
    PacketSource packetSource) {
  const auto ports = masterLogicalInterfacePortIds();
  if (ports.size() < 6) {
    GTEST_SKIP() << "Needs 6 interface ports";
  }
  const std::vector<RouterID> vrfs{kTestVrf, RouterID(1002), RouterID(0)};
  const std::vector<PortID> ingressPorts{ports[0], ports[2], ports[4]};
  const std::vector<PortID> egressPorts{ports[1], ports[3], ports[5]};
  const std::vector<RoutePrefixV6> prefixes{
      kTestPrefix,
      {folly::IPAddressV6("2001:db8:200::"), 64},
      {folly::IPAddressV6("2001:db8:300::"), 64}};
  const std::vector<folly::IPAddressV6> destinations{
      folly::IPAddressV6("2001:db8:100::1"),
      folly::IPAddressV6("2001:db8:200::1"),
      folly::IPAddressV6("2001:db8:300::1")};

  auto setup = [&]() {
    std::vector<VrfEntry> entries;
    std::map<InterfaceID, RouterID> interfaceVrfs;
    for (size_t i = 0; i < 2; ++i) {
      VrfEntry vrf;
      vrf.vrfId() = vrfs[i];
      entries.push_back(vrf);
      interfaceVrfs.emplace(interfaceOf(ingressPorts[i]), vrfs[i]);
      interfaceVrfs.emplace(interfaceOf(egressPorts[i]), vrfs[i]);
    }
    getSw()->addVrfs(entries);
    getSw()->updateInterfaceVrfs(interfaceVrfs);
    for (size_t i = 0; i < vrfs.size(); ++i) {
      programRoute(vrfs[i], egressPorts[i], prefixes[i]);
    }
  };

  auto verify = [&]() {
    for (size_t i = 0; i < vrfs.size(); ++i) {
      EXPECT_TRUE(
          utility::isRouteToNexthop(
              prefixes[i].network(),
              prefixes[i].mask(),
              ecmpHelper(vrfs[i]).ip(PortDescriptor(egressPorts[i])),
              *getAgentEnsemble(),
              vrfs[i]));
    }
    auto outPkts = [&]() {
      std::vector<uint64_t> counts;
      for (const auto& port : egressPorts) {
        counts.push_back(utility::getPortOutPkts(getLatestPortStats(port)));
      }
      return counts;
    };
    auto verifyTraffic = [&](size_t ingress, size_t destination, bool forward) {
      SCOPED_TRACE(ingress);
      SCOPED_TRACE(destination);
      const auto ingressPort = ingressPorts[ingress];
      if (packetSource == PacketSource::FrontPanel) {
        learnL2EntryIfPending(packetSrcMac(), ingressPort);
      }
      const auto sentBefore =
          utility::getPortOutPkts(getLatestPortStats(ingressPort));
      auto expectedOnEgressPorts = outPkts();
      if (forward) {
        ++expectedOnEgressPorts[destination];
      }
      if (packetSource == PacketSource::Nos) {
        getSw()->sendL3Packet(
            makeL3Packet(ingressPort, destinations[destination]),
            interfaceOf(ingressPort));
        getSw()->sendL3Packet(
            makeL3Packet(ingressPorts[1], destinations[1]),
            interfaceOf(ingressPorts[1]));
        ++expectedOnEgressPorts[1];
      } else {
        getSw()->sendPacketOutOfPortAsync(
            makePacket(ingressPort, destinations[destination]), ingressPort);
      }
      WITH_RETRIES({
        if (packetSource == PacketSource::FrontPanel) {
          EXPECT_EVENTUALLY_GT(
              utility::getPortOutPkts(getLatestPortStats(ingressPort)),
              sentBefore);
        }
        EXPECT_EVENTUALLY_EQ(outPkts(), expectedOnEgressPorts);
      });
    };
    for (size_t i = 0; i < vrfs.size(); ++i) {
      for (size_t j = 0; j < vrfs.size(); ++j) {
        verifyTraffic(i, j, i == j);
      }
    }
    auto helper = ecmpHelper(vrfs[0]);
    {
      auto wrapper = getSw()->getRouteUpdater();
      helper.unprogramRoutes(&wrapper, {prefixes[0]});
    }
    const auto ingressIntf = interfaceOf(ingressPorts[0]);
    const auto egressIntf = interfaceOf(egressPorts[0]);
    if (deleteAndRecreateVrf) {
      getSw()->updateInterfaceVrfs(
          {{ingressIntf, RouterID(0)}, {egressIntf, RouterID(0)}});
      getSw()->deleteVrfs({vrfs[0]});
      EXPECT_EQ(getProgrammedState()->getVrfs()->getNodeIf(vrfs[0]), nullptr);
      EXPECT_EQ(
          getProgrammedState()->getFibsInfoMap()->getFibContainerIf(vrfs[0]),
          nullptr);
      EXPECT_EQ(
          getProgrammedState()->getInterfaceVrfs()->getVrf(ingressIntf),
          RouterID(0));
      EXPECT_EQ(
          getProgrammedState()->getInterfaceVrfs()->getVrf(egressIntf),
          RouterID(0));
    }
    verifyTraffic(0, 0, false);
    verifyTraffic(1, 1, true);
    verifyTraffic(2, 2, true);
    if (deleteAndRecreateVrf) {
      VrfEntry vrf;
      vrf.vrfId() = vrfs[0];
      getSw()->addVrfs({vrf});
      EXPECT_NE(getProgrammedState()->getVrfs()->getNodeIf(vrfs[0]), nullptr);
      EXPECT_NE(
          getProgrammedState()->getFibsInfoMap()->getFibContainerIf(vrfs[0]),
          nullptr);
      getSw()->updateInterfaceVrfs(
          {{ingressIntf, vrfs[0]}, {egressIntf, vrfs[0]}});
      EXPECT_EQ(
          getProgrammedState()->getInterfaceVrfs()->getVrf(ingressIntf),
          vrfs[0]);
      EXPECT_EQ(
          getProgrammedState()->getInterfaceVrfs()->getVrf(egressIntf),
          vrfs[0]);
      verifyTraffic(0, 0, false);
      verifyTraffic(1, 1, true);
      verifyTraffic(2, 2, true);
    }
    programRoute(vrfs[0], egressPorts[0], prefixes[0]);
    verifyTraffic(0, 0, true);
    verifyTraffic(1, 1, true);
    verifyTraffic(2, 2, true);
  };

  verifyAcrossWarmBoots(setup, verify);
}

TEST_F(AgentVrfTest, MultipleNonDefaultVrfs) {
  runMultipleVrfTest(false);
}

TEST_F(AgentVrfTest, DeleteAndRecreateVrf) {
  runMultipleVrfTest(true);
}

TEST_F(AgentVrfTest, FromNosPackets) {
  runMultipleVrfTest(false, PacketSource::Nos);
}

} // namespace facebook::fboss
