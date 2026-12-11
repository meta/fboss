// Copyright (c) Meta Platforms, Inc. and affiliates.

#include <gtest/gtest.h>

#include "fboss/agent/packet/Ethertype.h"
#include "fboss/agent/packet/PktFactory.h"
#include "fboss/agent/test/AgentHwTest.h"
#include "fboss/agent/test/utils/ConfigUtils.h"
#include "fboss/agent/test/utils/MacTestUtils.h"
#include "fboss/lib/CommonUtils.h"

namespace facebook::fboss {

// Hitlessly moves an untagged port to a VLAN with a lower ID than its current
// one, then checks that untagged frames entering the port are still accepted:
// their source MAC must be learned on the port.
class AgentVlanMoveTest : public AgentHwTest {
 protected:
  static constexpr int kLowerVlanId = 100;

  std::vector<ProductionFeature> getProductionFeaturesVerified()
      const override {
    return {ProductionFeature::VLAN, ProductionFeature::MAC_LEARNING};
  }

  cfg::SwitchConfig initialConfig(
      const AgentEnsemble& ensemble) const override {
    auto config = AgentHwTest::initialConfig(ensemble);
    config.switchSettings()->l2LearningMode() = cfg::L2LearningMode::HARDWARE;
    return config;
  }

  PortID testPort() const {
    return masterLogicalInterfacePortIds()[0];
  }

  void sendUntaggedFrame(folly::MacAddress srcMac) {
    auto txPacket = utility::makeEthTxPacket(
        getSw(),
        std::nullopt,
        srcMac,
        folly::MacAddress::BROADCAST,
        ETHERTYPE::ETHERTYPE_LLDP);
    getSw()->sendPacketOutOfPortAsync(std::move(txPacket), testPort());
  }

  bool isLearnedOnTestPort(folly::MacAddress mac) const {
    for (const auto& entry : utility::getL2Table(getSw())) {
      if (*entry.port() == static_cast<int32_t>(testPort()) &&
          *entry.vlanID() == kLowerVlanId &&
          folly::MacAddress(*entry.mac()) == mac) {
        return true;
      }
    }
    return false;
  }
};

TEST_F(AgentVlanMoveTest, moveToLowerVlanKeepsUntaggedIngress) {
  auto setup = [this]() {
    auto config = initialConfig(*getAgentEnsemble());
    auto port = utility::findCfgPort(config, testPort());
    ASSERT_GT(*port->ingressVlan(), kLowerVlanId);
    port->ingressVlan() = kLowerVlanId;
    for (auto& vlanPort : *config.vlanPorts()) {
      if (*vlanPort.logicalPort() == static_cast<int32_t>(testPort())) {
        vlanPort.vlanID() = kLowerVlanId;
      }
    }
    config.vlans()->push_back(utility::createVlanConfig(VlanID(kLowerVlanId)));
    applyNewConfig(config);
  };

  auto verify = [this]() {
    // A MAC per boot, so the warm boot pass cannot pass on an entry learned
    // before the warm boot.
    auto srcMac = getSw()->getBootType() == BootType::WARM_BOOT
        ? folly::MacAddress("02:00:00:00:01:02")
        : folly::MacAddress("02:00:00:00:01:01");
    WITH_RETRIES({
      sendUntaggedFrame(srcMac);
      EXPECT_EVENTUALLY_TRUE(isLearnedOnTestPort(srcMac));
    });
  };

  verifyAcrossWarmBoots(setup, verify);
}

} // namespace facebook::fboss
