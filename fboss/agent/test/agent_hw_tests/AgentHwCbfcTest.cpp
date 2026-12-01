/*
 *  Copyright (c) 2004-present, Facebook, Inc.
 *  All rights reserved.
 *
 *  This source code is licensed under the BSD-style license found in the
 *  LICENSE file in the root directory of this source tree. An additional grant
 *  of patent rights can be found in the PATENTS file in the same directory.
 *
 */

#include "fboss/agent/hw/switch_asics/HwAsic.h"
#include "fboss/agent/if/gen-cpp2/AgentHwTestCtrl.h"
#include "fboss/agent/test/AgentHwTest.h"
#include "fboss/agent/test/utils/CbfcTestUtils.h"

#include <fmt/core.h>
#include <folly/logging/xlog.h>

namespace facebook::fboss {

class AgentHwCbfcTest : public AgentHwTest {
 public:
  std::vector<ProductionFeature> getProductionFeaturesVerified()
      const override {
    return {ProductionFeature::CREDIT_BASED_FLOW_CONTROL};
  }

 protected:
  utility::PortVcInfo getPortVcInfo(PortID portId) {
    auto switchId =
        getAgentEnsemble()->scopeResolver().scope(portId).switchId();
    auto client = getAgentEnsemble()->getHwAgentTestClient(switchId);
    utility::PortVcInfo vcInfo;
    client->sync_getPortVcInfo(vcInfo, portId);
    return vcInfo;
  }

  cfg::SwitchConfig initialConfig(
      const AgentEnsemble& ensemble) const override {
    auto cfg = AgentHwTest::initialConfig(ensemble);
    if (ensemble.getSw()->getHwAsicTable()->isFeatureSupportedOnAllAsic(
            HwAsic::Feature::CBFC)) {
      utility::addCbfcConfig(
          cfg, ensemble.getL3Asics(), ensemble.masterLogicalInterfacePortIds());
    }
    return cfg;
  }

  void verifyCbfcProgrammed();
};

void AgentHwCbfcTest::verifyCbfcProgrammed() {
  auto setup = []() {};
  auto verify = [&]() {
    auto state = getProgrammedState();
    auto portStats = getLatestPortStats(masterLogicalInterfacePortIds());
    for (const auto& portId : masterLogicalInterfacePortIds()) {
      auto port = state->getPorts()->getNodeIf(portId);
      ASSERT_NE(port, nullptr);
      ASSERT_TRUE(port->getCbfcConfigName().has_value());
      EXPECT_EQ(*port->getCbfcConfigName(), utility::kCbfcConfigName);
      EXPECT_EQ(
          port->getCbfcSenderCreditLimit(), utility::kCbfcSenderCreditLimit);
      EXPECT_EQ(
          port->getCbfcReceiverCreditLimit(),
          utility::kCbfcReceiverCreditLimit);

      // Read the virtual channels back from hardware. This confirms the SAI
      // objects still exist, are bound to the port, and carry the last-applied
      // values after the warm boot -- not just that the SwitchState intent
      // survived.
      auto vcInfo = getPortVcInfo(portId);

      // Logged first, before any assertion that could abort the loop. These
      // are read-only and derived by hardware from the MMU carving; capturing
      // them is the main value of a run. Unset means the SDK refused the read,
      // which is a result rather than a failure.
      auto show = [](const auto& opt) {
        return opt.has_value() ? std::to_string(*opt)
                               : std::string("<not readable>");
      };
      XLOG(DBG2) << "Port " << portId << " CBFC native: creditSize="
                 << show(vcInfo.receiverNativeCreditSize()) << " pktOverhead="
                 << show(vcInfo.receiverNativePacketOverhead())
                 << " totalCredits="
                 << show(vcInfo.receiverNativeTotalCredits());
      XLOG(DBG2) << "Port " << portId << " CBFC receiver credit limit: "
                 << show(vcInfo.receiverCreditLimit());
      XLOG(DBG2) << "Port " << portId << " CBFC sender: creditSize="
                 << show(vcInfo.senderCreditSize())
                 << " pktOverhead=" << show(vcInfo.senderPacketOverhead());
      auto showMap = [](const auto& opt) {
        if (!opt.has_value()) {
          return std::string("<not readable>");
        }
        std::string out;
        for (const auto& [from, to] : *opt) {
          out += fmt::format("{}->{} ", from, to);
        }
        return out.empty() ? std::string("<none>") : out;
      };
      XLOG(DBG2) << "Port " << portId << " CBFC qos maps: tcToVc="
                 << showMap(vcInfo.trafficClassToVcId())
                 << " queueToVc=" << showMap(vcInfo.queueToVcId());
      for (const auto& vc : *vcInfo.virtualChannels()) {
        XLOG(DBG2) << "Port " << portId << " VC "
                   << static_cast<int>(*vc.index()) << " nativeCreditLimit="
                   << show(vc.receiverNativeCreditLimit());
      }

      // From the SDK sender table. 32 / 0 means the sender was left at the
      // values the SAI writes for fields it was never given.
      EXPECT_EQ(vcInfo.senderCreditSize(), utility::kCbfcSenderCreditSize);
      EXPECT_EQ(
          vcInfo.senderPacketOverhead(), utility::kCbfcSenderPacketOverhead);
      // The receiver limit as brcm-sai stored it.
      EXPECT_EQ(
          vcInfo.receiverCreditLimit(), utility::kCbfcReceiverCreditLimit);
      EXPECT_EQ(vcInfo.trafficClassToVcId(), utility::cbfcVcMap());
      EXPECT_EQ(vcInfo.queueToVcId(), utility::cbfcVcMap());

      ASSERT_EQ(vcInfo.virtualChannels()->size(), 2);

      std::map<int, utility::VcInfo> byIndex;
      for (const auto& vc : *vcInfo.virtualChannels()) {
        byIndex[*vc.index()] = vc;
      }
      ASSERT_TRUE(byIndex.contains(utility::kCbfcRdmaVc));
      ASSERT_TRUE(byIndex.contains(utility::kCbfcMonitoringVc));

      for (const auto& [index, vc] : byIndex) {
        EXPECT_NE(*vc.vcId(), 0);
        EXPECT_TRUE(*vc.senderEnable());
        EXPECT_TRUE(*vc.receiverEnable());
        EXPECT_TRUE(
            apache::thrift::is_non_optional_field_set_manually_or_by_serializer(
                vc.reservedCreditSize()));
        EXPECT_NE(*vc.creditProfileId(), 0);
      }
      EXPECT_EQ(
          *byIndex[utility::kCbfcRdmaVc].reservedCreditSize(),
          utility::kCbfcRdmaReservedCredits);
      EXPECT_EQ(
          *byIndex[utility::kCbfcMonitoringVc].reservedCreditSize(),
          utility::kCbfcMonitoringReservedCredits);

      // Equal reservations share one credit profile object; distinct ones
      // must not collapse onto one.
      EXPECT_EQ(
          *byIndex[utility::kCbfcRdmaVc].creditProfileId() ==
              *byIndex[utility::kCbfcMonitoringVc].creditProfileId(),
          utility::kCbfcRdmaReservedCredits ==
              utility::kCbfcMonitoringReservedCredits);

      // Counters read 0 without induced traffic, so presence is the assertion.
      // Everything is logged before the first EXPECT so a run still yields
      // readings even when one fails.
      const auto& stats = portStats.at(portId);
      XLOG(DBG2) << "Port " << portId << " CBFC port counters:"
                 << " ccUpdateTx=" << show(stats.cbfcCcUpdateTx_())
                 << " cfUpdateTx=" << show(stats.cbfcCfUpdateTx_())
                 << " cfUpdateRx=" << show(stats.cbfcCfUpdateRx_());
      auto showVcMap = [&](folly::StringPiece name, const auto& vcMap) {
        for (const auto& [vcIndex, value] : vcMap) {
          XLOG(DBG2) << "Port " << portId << " VC " << vcIndex << " " << name
                     << "=" << value;
        }
        if (vcMap.empty()) {
          XLOG(DBG2) << "Port " << portId << " " << name << " <empty>";
        }
      };
      showVcMap("senderCreditsConsumed", *stats.cbfcVcSenderCreditsConsumed_());
      showVcMap("senderCreditsFreed", *stats.cbfcVcSenderCreditsFreed_());
      showVcMap(
          "receiverCreditsConsumed", *stats.cbfcVcReceiverCreditsConsumed_());
      showVcMap("receiverCreditsFreed", *stats.cbfcVcReceiverCreditsFreed_());

      EXPECT_TRUE(stats.cbfcCcUpdateTx_().has_value());
      EXPECT_TRUE(stats.cbfcCfUpdateTx_().has_value());
      EXPECT_TRUE(stats.cbfcCfUpdateRx_().has_value());
      // Only the receiver-consumed map is asserted. The other three virtual
      // channel counters are Tomahawk Ultra 1 B0 stepping only and are not
      // requested (see SaiVirtualChannelTraits::cbfcVcStats), so their maps
      // stay empty on A0 -- the logging above is how we find out if that
      // changes.
      EXPECT_TRUE(stats.cbfcVcReceiverCreditsConsumed_()->contains(
          utility::kCbfcRdmaVc));
      EXPECT_TRUE(stats.cbfcVcReceiverCreditsConsumed_()->contains(
          utility::kCbfcMonitoringVc));
    }
  };
  verifyAcrossWarmBoots(setup, verify);
}

TEST_F(AgentHwCbfcTest, verifyCbfcConfig) {
  verifyCbfcProgrammed();
}

} // namespace facebook::fboss
