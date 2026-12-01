// Copyright (c) Meta Platforms, Inc. and affiliates.

#include "fboss/agent/SwAgentInitializer.h"
#include "fboss/agent/hw/switch_asics/HwAsic.h"
#include "fboss/agent/packet/PktFactory.h"
#include "fboss/agent/test/ResourceLibUtil.h"
#include "fboss/agent/test/link_tests/AgentEnsembleLinkTest.h"
#include "fboss/agent/test/utils/CbfcTestUtils.h"
#include "fboss/agent/test/utils/LoadBalancerTestUtils.h"
#include "fboss/agent/test/utils/OlympicTestUtils.h"

#include <folly/logging/xlog.h>

#include <array>

DECLARE_bool(disable_icmp_error_response);

using namespace facebook::fboss;

namespace {
// Packets sent on each lossless VC. They loop between the cabled ports for the
// rest of the test, so a few suffice.
constexpr int kPacketsPerVc = 100;
constexpr uint16_t kSrcPortBase = 10000;
constexpr uint16_t kDstPort = 20000;
constexpr std::array<int16_t, 2> kLosslessVcs{
    utility::kCbfcRdmaVc,
    utility::kCbfcMonitoringVc};

std::vector<PortID> getInterfacePorts(const cfg::SwitchConfig& config) {
  std::vector<PortID> ports;
  for (const auto& port : *config.ports()) {
    if (*port.portType() == cfg::PortType::INTERFACE_PORT) {
      ports.emplace_back(*port.logicalID());
    }
  }
  return ports;
}

int64_t queueCount(const std::map<int16_t, int64_t>& counts, int16_t queue) {
  auto it = counts.find(queue);
  return it == counts.end() ? 0 : it->second;
}

template <typename OptionalStat>
int64_t delta(OptionalStat before, OptionalStat after) {
  return after.value_or(0) - before.value_or(0);
}
} // namespace

// Credit-based flow control between cabled ports, with the same CBFC config at
// both ends of each link.
class AgentEnsembleCbfcLinkTest : public AgentEnsembleLinkTest {
 private:
  std::vector<link_test_production_features::LinkTestProductionFeature>
  getProductionFeatures() const override {
    return {
        link_test_production_features::LinkTestProductionFeature::L2_LINK_TEST,
        link_test_production_features::LinkTestProductionFeature::
            CREDIT_BASED_FLOW_CONTROL};
  }

  void setCmdLineFlagOverrides() const override {
    AgentEnsembleLinkTest::setCmdLineFlagOverrides();
    // As for the L3 data plane flood: nothing else may resolve the loop's next
    // hops or answer its packets.
    FLAGS_enable_lldp = false;
    FLAGS_tun_intf = false;
    FLAGS_disable_neighbor_updates = true;
    FLAGS_disable_icmp_error_response = true;
  }

 protected:
  cfg::SwitchConfig initialConfig(const AgentEnsemble& ensemble) override {
    setupTtl0ForwardingEnable();
    auto config = AgentEnsembleLinkTest::initialConfig(ensemble);
    if (ensemble.getSw()->getHwAsicTable()->isFeatureSupportedOnAllAsic(
            HwAsic::Feature::CBFC)) {
      utility::addCbfcConfig(
          config, ensemble.getL3Asics(), getInterfacePorts(config));
    }
    return config;
  }

  void SetUp() override {
    AgentEnsembleLinkTest::SetUp();
    if (!IsSkipped() &&
        !getSw()->getHwAsicTable()->isFeatureSupportedOnAllAsic(
            HwAsic::Feature::CBFC)) {
      GTEST_SKIP() << "CBFC is not supported on this ASIC";
    }
  }

  // The CPU port has no VC map, so packets leave the CPU on VC 0. The loop
  // brings them back in on front-panel ports, where the DSCP selects the
  // lossless VC.
  void createLosslessVcFlood() {
    const auto ports = getSingleVlanOrRoutedCabledPorts();
    programL3DataplaneLoop(ports);
    const auto switchId = scope(ports);
    const auto dstMac = getSw()->getLocalMac(switchId);
    const auto srcMac = utility::MacAddressGenerator().get(dstMac.u64HBO() + 1);
    const auto vlan = getAgentEnsemble()->getVlanIDForTx();
    const auto allocateFn = utility::getAllocatePktFn(getSw());
    auto sendFn = utility::getSendPktFunc(getSw(), switchId);
    for (auto vc : kLosslessVcs) {
      const auto dscp = utility::kOlympicQueueToDscp().at(vc).front();
      // Each source port is a flow, so ECMP spreads them over the cabled ports.
      for (int i = 0; i < kPacketsPerVc; ++i) {
        sendFn(
            utility::makeUDPTxPacket(
                allocateFn,
                vlan,
                srcMac,
                dstMac,
                folly::IPAddressV6("2401:db00::1"),
                folly::IPAddressV6("2401:db00::2"),
                kSrcPortBase + i,
                kDstPort,
                dscp << 2, // the low two bits are ECN
                255));
      }
    }
  }
};

// Both lossless VCs carry traffic over the cabled links without drops, and
// every cabled port sends credit updates and gets them from its peer.
TEST_F(AgentEnsembleCbfcLinkTest, losslessVcTraffic) {
  addVerifiedProductionFeatures(
      {link_test_production_features::LinkTestProductionFeature::
           CREDIT_BASED_FLOW_CONTROL,
       link_test_production_features::LinkTestProductionFeature::
           TRAFFIC_FORWARDING});
  const auto ports = getCabledPorts();
  addTestedPorts(ports);
  auto verify = [this, &ports]() {
    const auto before = getPortStats(ports);
    WITH_RETRIES({
      const auto after = getPortStats(ports);
      std::map<int16_t, int64_t> queueTx;
      for (const auto& port : ports) {
        const auto& b = before.at(port);
        const auto& a = after.at(port);
        EXPECT_EVENTUALLY_GT(delta(b.cbfcCcUpdateTx_(), a.cbfcCcUpdateTx_()), 0)
            << "port " << port;
        EXPECT_EVENTUALLY_GT(delta(b.cbfcCfUpdateTx_(), a.cbfcCfUpdateTx_()), 0)
            << "port " << port;
        EXPECT_EVENTUALLY_GT(delta(b.cbfcCfUpdateRx_(), a.cbfcCfUpdateRx_()), 0)
            << "port " << port;
        for (auto queue : kLosslessVcs) {
          queueTx[queue] += queueCount(*a.queueOutPackets_(), queue) -
              queueCount(*b.queueOutPackets_(), queue);
        }
      }
      for (auto queue : kLosslessVcs) {
        EXPECT_EVENTUALLY_GT(queueTx[queue], 0) << "queue " << queue;
      }
    });
    const auto after = getPortStats(ports);
    for (const auto& port : ports) {
      for (auto queue : kLosslessVcs) {
        EXPECT_EQ(
            queueCount(*after.at(port).queueOutDiscardPackets_(), queue),
            queueCount(*before.at(port).queueOutDiscardPackets_(), queue))
            << "port " << port << " queue " << queue;
      }
    }
    assertNoInDiscards();
    // Logged, not checked: on TU1 A0 this is the current fill of the VC's
    // receive buffer, which stays near 0 unless the VC backs up.
    for (const auto& port : ports) {
      for (const auto& [vc, consumed] :
           *after.at(port).cbfcVcReceiverCreditsConsumed_()) {
        XLOG(DBG2) << "Port " << port << " VC " << vc
                   << " receiverCreditsConsumed=" << consumed;
      }
    }
  };
  verifyAcrossWarmBoots([this]() { createLosslessVcFlood(); }, verify);
}
