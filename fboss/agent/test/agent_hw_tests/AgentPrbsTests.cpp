// (c) Meta Platforms, Inc. and affiliates. Confidential and proprietary.

#include "fboss/agent/test/AgentHwTest.h"

namespace {
constexpr auto kPrbsPolynomial = 9;
constexpr auto kPrbsPolynomial31 = 31;
} // unnamed namespace

namespace facebook::fboss {

class AgentPrbsTest : public AgentHwTest {
 public:
  cfg::SwitchConfig initialConfig(
      const AgentEnsemble& ensemble) const override {
    auto cfg = AgentHwTest::initialConfig(ensemble);
    auto switchId = getSwitchIdUnderTest(ensemble);
    auto asic = ensemble.getSw()->getHwAsicTable()->getHwAsic(switchId);
    if (asic->getAsicType() == cfg::AsicType::ASIC_TYPE_YUBA ||
        asic->getAsicType() == cfg::AsicType::ASIC_TYPE_G202X ||
        asic->getAsicType() == cfg::AsicType::ASIC_TYPE_P200) {
      for (auto& port : *cfg.ports()) {
        port.loopbackMode() = cfg::PortLoopbackMode::PHY;
      }
    }
    return cfg;
  }

  std::vector<ProductionFeature> getProductionFeaturesVerified()
      const override {
    return {ProductionFeature::PRBS};
  }

  std::optional<size_t> maxRequiredInterfacePorts() const override {
    // PRBS is enabled/verified on every interface, fabric, and management port.
    return std::nullopt;
  }

  std::vector<PortID> getTestPortIds() const {
    return masterLogicalPortIds(
        {cfg::PortType::INTERFACE_PORT,
         cfg::PortType::FABRIC_PORT,
         cfg::PortType::MANAGEMENT_PORT},
        getCurrentSwitchIdForTesting());
  }

  uint16_t getPrbsPolynomial() const {
    auto switchId = getCurrentSwitchIdForTesting();
    auto asic = hwAsicForSwitch(switchId);
    if (asic->getAsicVendor() == HwAsic::AsicVendor::ASIC_VENDOR_CHENAB) {
      return kPrbsPolynomial31;
    }
    return kPrbsPolynomial;
  }

 protected:
  void testEnablePortPrbs() {
    auto setup = [=, this]() {
      phy::PortPrbsState prbsState;
      prbsState.enabled() = true;
      prbsState.polynominal() = getPrbsPolynomial();
      applyNewState([&](const std::shared_ptr<SwitchState>& in) {
        auto out = in->clone();
        for (const auto& portId : getTestPortIds()) {
          auto port = out->getPorts()->getNodeIf(portId);
          auto newPort = port->modify(&out);
          newPort->setAsicPrbs(prbsState);
        }
        return out;
      });
    };
    auto verify = [=, this]() {
      for (const auto& portId : getTestPortIds()) {
        auto port = getProgrammedState()->getPorts()->getNodeIf(portId);
        auto asicPrbs = port->getAsicPrbs();
        EXPECT_TRUE(*asicPrbs.enabled());
        EXPECT_EQ(*asicPrbs.polynominal(), getPrbsPolynomial());
      }
    };
    verifyAcrossWarmBoots(setup, verify);
  }

  void testDisablePortPrbs() {
    auto setup = [=, this]() {
      phy::PortPrbsState initialPrbsState;
      initialPrbsState.enabled() = true;
      initialPrbsState.polynominal() = getPrbsPolynomial();
      applyNewState([&](const std::shared_ptr<SwitchState>& in) {
        auto out = in->clone();
        for (const auto& portId : getTestPortIds()) {
          auto port = out->getPorts()->getNodeIf(portId);
          auto newPort = port->modify(&out);
          newPort->setAsicPrbs(initialPrbsState);
        }
        return out;
      });
      phy::PortPrbsState finalPrbsState;
      finalPrbsState.enabled() = false;
      applyNewState([&](const std::shared_ptr<SwitchState>& in) {
        auto out = in->clone();
        for (const auto& portId : getTestPortIds()) {
          auto port = out->getPorts()->getNodeIf(portId);
          auto newPort = port->modify(&out);
          newPort->setAsicPrbs(finalPrbsState);
        }
        return out;
      });
    };
    auto verify = [=, this]() {
      for (const auto& portId : getTestPortIds()) {
        auto port = getProgrammedState()->getPorts()->getNodeIf(portId);
        auto asicPrbs = port->getAsicPrbs();
        EXPECT_FALSE(*asicPrbs.enabled());
        EXPECT_EQ(*asicPrbs.polynominal(), 0);
      }
    };
    verifyAcrossWarmBoots(setup, verify);
  }

  void setCmdLineFlagOverrides() const override {
    AgentHwTest::setCmdLineFlagOverrides();
    FLAGS_hide_fabric_ports = false;
  }
};

TEST_F(AgentPrbsTest, enablePortPrbs) {
  testEnablePortPrbs();
}

TEST_F(AgentPrbsTest, disablePortPrbs) {
  testDisablePortPrbs();
}

} // namespace facebook::fboss
