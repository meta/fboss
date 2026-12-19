// (c) Meta Platforms, Inc. and affiliates. Confidential and proprietary.

#include <folly/io/Cursor.h>
#include <gtest/gtest.h>

#include <vector>

#include "fboss/agent/FbossError.h"
#include "fboss/agent/SwSwitch.h"
#include "fboss/agent/TxPacket.h"
#include "fboss/agent/packet/EthFrame.h"
#include "fboss/agent/packet/EthHdr.h"
#include "fboss/agent/packet/Ethertype.h"
#include "fboss/agent/packet/IPProto.h"
#include "fboss/agent/packet/IPv6Hdr.h"
#include "fboss/agent/packet/UDPHeader.h"
#include "fboss/agent/state/Port.h"
#include "fboss/agent/test/AgentHwTest.h"
#include "fboss/agent/test/EcmpSetupHelper.h"
#include "fboss/agent/test/TestUtils.h"
#include "fboss/agent/test/utils/ConfigUtils.h"
#include "fboss/agent/test/utils/PacketSnooper.h"
#include "fboss/agent/test/utils/TrapPacketUtils.h"
#include "fboss/lib/CommonUtils.h"

namespace facebook::fboss {

namespace {

constexpr auto kAbwcSignal =
    cfg::CsigSignal::AVAILABLE_BANDWIDTH_CAPACITY_PERCENTAGE;
// ABWC bucket 7 with the valid bit (0x10) set.
constexpr uint8_t kAbwcProbeSignal = 0x17;
constexpr uint8_t kProbeLinkLocator = 0x5;
// Link locator programmed on the egress port, stamped by UPDATE.
constexpr uint8_t kEgressLinkLocator = 0x42;
// The legacy Leaba path writes ABWC bucket 0 for an idle egress link.
constexpr uint8_t kIdleLeabaAbwcSignal = 0x10;
// ABWC band for 76-100% available bandwidth (0-24% utilization).
constexpr uint8_t kHighAbwcBandId = 3;
constexpr uint8_t kDefaultProbeHopLimit = 64;
constexpr size_t kProbePayloadSize = 50;

const folly::IPAddressV6 kProbeSrcIp{"1::10"};

// A copy of the probe the ASIC routed to dstIp (hop limit decremented). The
// egress tag action applies only to routed packets, so bridged copies don't
// count.
bool isRoutedProbeCopy(
    const utility::EthFrame& frame,
    const folly::IPAddressV6& dstIp,
    uint8_t initialHopLimit) {
  const auto& v6 = frame.v6PayLoad();
  return v6.has_value() && v6->header().dstAddr == dstIp &&
      v6->header().hopLimit < initialHopLimit;
}

} // namespace

/*
 * A CSIG-tagged IPv6 probe is injected into the pipeline from the CPU and
 * routed to a neighbor on a MAC-loopback egress port. The neighbor MAC is the
 * router MAC, so the frame egresses (where the port's CSIG tag action
 * applies), loops back in, and an ingress ACL on the egress port copies it to
 * the CPU for inspection.
 */
class AgentCsigTest : public AgentHwTest {
 protected:
  // The probe makes one routed pass before its hop limit expires on loopback.
  static constexpr uint8_t kSingleHopProbeHopLimit = 2;

  std::vector<ProductionFeature> getProductionFeaturesVerified()
      const override {
    return {
        ProductionFeature::L3_FORWARDING,
        ProductionFeature::CSIG_STRIP,
        ProductionFeature::CSIG_UPDATE};
  }

  // Legacy leaba CSIG uses per-port SAI extensions on Tajo.
  bool supportsLegacyLeabaCsig() const {
    return isSupportedOnAllAsics(HwAsic::Feature::CSIG) &&
        checkSameAndGetAsicForTesting(getAgentEnsemble()->getL3Asics())
            ->getAsicVendor() == cfg::AsicVendor::ASIC_VENDOR_TAJO;
  }

  // Broadcom uses switch-bound TAM INT profiles for standard SAI CSIG.
  bool supportsCommonSaiCsig() const {
    return isSupportedOnAllAsics(HwAsic::Feature::CSIG) &&
        checkSameAndGetAsicForTesting(getAgentEnsemble()->getL3Asics())
            ->getAsicVendor() == cfg::AsicVendor::ASIC_VENDOR_BCM;
  }

  PortID egressPort() const {
    return masterLogicalInterfacePortIds()[0];
  }

  utility::EcmpSetupTargetedPorts6 makeEcmpHelper() {
    return utility::EcmpSetupTargetedPorts6(
        getProgrammedState(),
        getMacForFirstInterfaceWithPorts(getProgrammedState()));
  }

  folly::IPAddressV6 probeDstIp() {
    return makeEcmpHelper().ip(PortDescriptor(egressPort()));
  }

  cfg::SwitchConfig legacyLeabaCsigConfig(
      cfg::CsigTagAction tagAction,
      std::optional<uint8_t> linkLocator = std::nullopt) {
    auto config = probeConfig();
    auto portCfg = utility::findCfgPort(config, egressPort());
    portCfg->csigTagAction() = tagAction;
    if (linkLocator.has_value()) {
      portCfg->csigLinkLocator() = *linkLocator;
    }
    return config;
  }

  cfg::SwitchConfig commonSaiCsigConfig(
      cfg::CsigTagAction tagAction,
      cfg::CsigSignal signal) {
    std::vector<int64_t> bandMaxima;
    switch (signal) {
      case cfg::CsigSignal::AVAILABLE_BANDWIDTH_CAPACITY_PERCENTAGE:
        bandMaxima = {25, 50, 75, 100};
        break;
      case cfg::CsigSignal::AVAILABLE_BANDWIDTH: {
        const auto portSpeed =
            getProgrammedState()->getPort(egressPort())->getSpeed();
        const auto bytesPerSecond =
            static_cast<int64_t>(portSpeed) * 1'000'000 / 8;
        if (bytesPerSecond <= 0) {
          throw FbossError("ABW test needs a configured port speed");
        }
        // Band 2 includes the rate expected on an idle port.
        bandMaxima = {
            bytesPerSecond / 4,
            bytesPerSecond / 2,
            bytesPerSecond * 9 / 8,
            bytesPerSecond * 5 / 4};
        break;
      }
      case cfg::CsigSignal::DELAY_NSEC:
        // An idle port should measure a delay in band 1 (128-65,535 ns).
        bandMaxima = {127, 65535, 131071, 262143};
        break;
      default:
        throw FbossError("Unsupported CSIG test signal");
    }

    std::vector<cfg::CsigBand> bands(bandMaxima.size());
    for (size_t i = 0; i < bands.size(); ++i) {
      bands[i].id() = i;
      bands[i].range()->min() = i == 0 ? 0 : bandMaxima[i - 1] + 1;
      bands[i].range()->max() = bandMaxima[i];
    }

    auto config = probeConfig();
    auto& csig = config.csig().ensure();
    csig.tagAction() = tagAction;
    cfg::CsigProfile profile;
    profile.tag()->format() = cfg::CsigTagFormat::COMPACT;
    profile.tag()->etherType() =
        static_cast<uint16_t>(ETHERTYPE::ETHERTYPE_CSIG);
    auto& measurement = *profile.measurement();
    measurement.signal() = signal;
    if (signal == cfg::CsigSignal::AVAILABLE_BANDWIDTH ||
        signal == cfg::CsigSignal::AVAILABLE_BANDWIDTH_CAPACITY_PERCENTAGE) {
      measurement.bandwidthMeasurement().ensure().intervalUsec() = 100;
    }
    measurement.quantization()->set_bands(std::move(bands));
    csig.profiles()->push_back(std::move(profile));
    return config;
  }

  cfg::SwitchConfig probeConfig() {
    auto config = initialConfig(*getAgentEnsemble());
    utility::addTrapPacketAcl(
        checkSameAndGetAsicForTesting(getAgentEnsemble()->getL3Asics()),
        &config,
        egressPort());
    return config;
  }

  void configureProbe(const cfg::SwitchConfig& config) {
    applyNewConfig(config);

    auto ecmpHelper = makeEcmpHelper();
    applyNewState(
        [&](const std::shared_ptr<SwitchState>& in) {
          return ecmpHelper.resolveNextHops(in, {PortDescriptor(egressPort())});
        },
        "resolve CSIG probe neighbor");
  }

  static CsigTag makeCsigProbeTag(
      cfg::CsigSignal signalType,
      uint8_t signalValue) {
    return CsigTag(
        static_cast<uint8_t>(signalType), signalValue, kProbeLinkLocator);
  }

  utility::EthFrame makeCsigProbe(
      const folly::IPAddressV6& dstIp,
      CsigTag probeTag,
      uint8_t hopLimit) {
    const auto intfMac = getMacForFirstInterfaceWithPorts(getProgrammedState());
    EthHdr ethHdr(
        intfMac, intfMac, {}, static_cast<uint16_t>(ETHERTYPE::ETHERTYPE_IPV6));
    ethHdr.setCsigTag(probeTag);
    IPv6Hdr ipHdr(kProbeSrcIp, dstIp);
    ipHdr.setProtocol(static_cast<uint8_t>(IP_PROTO::IP_PROTO_UDP));
    ipHdr.hopLimit = hopLimit;
    UDPHeader udpHdr;
    udpHdr.srcPort = 8000;
    udpHdr.dstPort = 8001;
    return utility::EthFrame(
        ethHdr,
        utility::IPPacket<folly::IPAddressV6>(
            ipHdr,
            utility::UDPDatagram(
                udpHdr, std::vector<uint8_t>(kProbePayloadSize, 0))));
  }

  // Sends a probe and returns the routed copies that loop back on the egress
  // port.
  std::vector<utility::EthFrame> sendProbeAndCollectRoutedCopies(
      CsigTag probeTag,
      uint8_t hopLimit) {
    const auto dstIp = probeDstIp();
    const auto probe = makeCsigProbe(dstIp, probeTag, hopLimit);
    utility::SwSwitchPacketSnooper snooper(
        getSw(), "csigProbeSnooper", egressPort());
    // A probe loops on the MAC-loopback egress port until its hop limit
    // expires, so most captured frames go unclaimed.
    snooper.ignoreUnclaimedRxPkts();
    std::vector<utility::EthFrame> copies;
    WITH_RETRIES({
      sendPacketSwitchedAsync(probe.getTxPacket(
          [sw = getSw()](uint32_t size) { return sw->allocatePacket(size); }));
      while (auto buf = snooper.waitForPacket(1 /* timeout_s */)) {
        folly::io::Cursor cursor(buf->get());
        utility::EthFrame frame(cursor);
        if (isRoutedProbeCopy(frame, dstIp, hopLimit)) {
          copies.push_back(std::move(frame));
        }
      }
      EXPECT_EVENTUALLY_FALSE(copies.empty());
    });
    EXPECT_FALSE(copies.empty()) << "No routed copy of the probe to " << dstIp
                                 << " looped back on port " << egressPort();
    return copies;
  }

  void verifyEgressCsigTag(
      CsigTag probeTag,
      uint8_t expectedSignal,
      std::optional<uint8_t> expectedLocator,
      uint8_t hopLimit = kDefaultProbeHopLimit) {
    for (const auto& copy :
         sendProbeAndCollectRoutedCopies(probeTag, hopLimit)) {
      const auto csigTag = copy.header().getCsigTag();
      ASSERT_TRUE(csigTag.has_value()) << copy;
      EXPECT_EQ(csigTag->signalType(), probeTag.signalType()) << copy;
      EXPECT_EQ(csigTag->signal(), expectedSignal) << copy;
      if (expectedLocator) {
        EXPECT_EQ(csigTag->linkLocator(), *expectedLocator) << copy;
      }
    }
  }

  void verifyEgressCsigTagStripped(CsigTag probeTag) {
    for (const auto& copy :
         sendProbeAndCollectRoutedCopies(probeTag, kDefaultProbeHopLimit)) {
      EXPECT_FALSE(copy.header().getCsigTag().has_value()) << copy;
    }
  }
};

// STRIP egress removes the tag. The SDK default is PASSTHROUGH.
TEST_F(AgentCsigTest, stripsCsigTagOnEgress) {
  const bool legacy = supportsLegacyLeabaCsig();
  if (!legacy && !supportsCommonSaiCsig()) {
    GTEST_SKIP() << "CSIG STRIP is unsupported";
  }
  auto setup = [this, legacy]() {
    configureProbe(
        legacy ? legacyLeabaCsigConfig(cfg::CsigTagAction::STRIP)
               : commonSaiCsigConfig(cfg::CsigTagAction::STRIP, kAbwcSignal));
  };
  auto verify = [this]() {
    verifyEgressCsigTagStripped(
        makeCsigProbeTag(kAbwcSignal, kAbwcProbeSignal));
  };
  verifyAcrossWarmBoots(setup, verify);
}

TEST_F(AgentCsigTest, updatesAbwcSignalOnEgress) {
  const bool legacy = supportsLegacyLeabaCsig();
  if (!legacy && !supportsCommonSaiCsig()) {
    GTEST_SKIP() << "CSIG UPDATE is unsupported";
  }
  auto setup = [this, legacy]() {
    configureProbe(
        legacy ? legacyLeabaCsigConfig(
                     cfg::CsigTagAction::UPDATE, kEgressLinkLocator)
               : commonSaiCsigConfig(cfg::CsigTagAction::UPDATE, kAbwcSignal));
  };
  auto verify = [this, legacy]() {
    verifyEgressCsigTag(
        makeCsigProbeTag(kAbwcSignal, kAbwcProbeSignal),
        legacy ? kIdleLeabaAbwcSignal : kHighAbwcBandId,
        legacy ? std::optional<uint8_t>{kEgressLinkLocator} : std::nullopt);
  };
  verifyAcrossWarmBoots(setup, verify);
}

TEST_F(AgentCsigTest, preservesSignalAndLocatorInPassthrough) {
  if (!supportsCommonSaiCsig()) {
    GTEST_SKIP() << "Broadcom SAI CSIG is unsupported";
  }
  auto setup = [this]() {
    auto config = commonSaiCsigConfig(cfg::CsigTagAction::UPDATE, kAbwcSignal);
    configureProbe(config);
    config.csig()->tagAction() = cfg::CsigTagAction::PASSTHROUGH;
    applyNewConfig(config);
  };
  auto verify = [this]() {
    verifyEgressCsigTag(
        makeCsigProbeTag(kAbwcSignal, kAbwcProbeSignal),
        kAbwcProbeSignal,
        kProbeLinkLocator);
  };
  verifyAcrossWarmBoots(setup, verify);
}

TEST_F(AgentCsigTest, updatesAbwSignalOnEgress) {
  if (!supportsCommonSaiCsig()) {
    GTEST_SKIP() << "Common SAI CSIG is unsupported";
  }
  constexpr auto kAbwSignal = cfg::CsigSignal::AVAILABLE_BANDWIDTH;
  constexpr uint8_t kLowerAbwBandId = 1;
  constexpr uint8_t kIdleAbwBandId = 2;
  constexpr uint8_t kHigherAbwBandId = 3;

  auto setup = [this]() {
    // The helper builds bands from the port speed and uses a 100-microsecond
    // sample. We expect the idle port's reading to fall in band 2.
    auto config = commonSaiCsigConfig(cfg::CsigTagAction::UPDATE, kAbwSignal);
    // The port's locator labels the bandwidth reading from this switch.
    utility::findCfgPort(config, egressPort())->csigLinkLocator() =
        kEgressLinkLocator;
    // Apply the capture ACL and resolve the IPv6 neighbor on the loopback port.
    configureProbe(config);
  };
  auto verify = [this]() {
    // Send band 3 in the tag. The switch's lower band 2 should win and carry
    // its own locator into the outgoing tag.
    verifyEgressCsigTag(
        makeCsigProbeTag(kAbwSignal, kHigherAbwBandId),
        kIdleAbwBandId,
        kEgressLinkLocator,
        kSingleHopProbeHopLimit);
    // Send band 1 in the tag. It is lower than band 2, so the packet should
    // keep both its incoming band and its original locator.
    verifyEgressCsigTag(
        makeCsigProbeTag(kAbwSignal, kLowerAbwBandId),
        kLowerAbwBandId,
        kProbeLinkLocator,
        kSingleHopProbeHopLimit);
  };
  // After warm boot, the test sends both probes with the restored settings.
  verifyAcrossWarmBoots(setup, verify);
}

TEST_F(AgentCsigTest, updatesMaximumPerHopDelayWithItsLocator) {
  if (!supportsCommonSaiCsig()) {
    GTEST_SKIP() << "Common SAI CSIG is unsupported";
  }
  constexpr auto kDelaySignal = cfg::CsigSignal::DELAY_NSEC;
  constexpr uint8_t kLocalDelayBandId = 1;
  constexpr uint8_t kHigherDelayBandId = 3;

  auto setup = [this]() {
    auto config = commonSaiCsigConfig(cfg::CsigTagAction::UPDATE, kDelaySignal);
    // A distinct egress locator identifies the local hop when its band wins.
    utility::findCfgPort(config, egressPort())->csigLinkLocator() =
        kEgressLinkLocator;
    // Resolve the neighbor on the loopback port so the probe is routed and the
    // capture ACL can copy the resulting packet to the CPU.
    configureProbe(config);
  };
  auto verify = [this]() {
    // Encode band 0 in the incoming tag. The expected local band 1 wins, so
    // the outgoing tag should carry band 1 and the local egress locator.
    verifyEgressCsigTag(
        makeCsigProbeTag(kDelaySignal, 0),
        kLocalDelayBandId,
        kEgressLinkLocator,
        kSingleHopProbeHopLimit);
    // Encode band 3 in the incoming tag. That band wins, so the outgoing tag
    // should carry band 3 and its original locator.
    verifyEgressCsigTag(
        makeCsigProbeTag(kDelaySignal, kHigherDelayBandId),
        kHigherDelayBandId,
        kProbeLinkLocator,
        kSingleHopProbeHopLimit);
  };
  // The warm-boot run sends both probes using the restored switch state.
  verifyAcrossWarmBoots(setup, verify);
}

TEST_F(AgentCsigTest, updatesEgressLocator) {
  if (!supportsCommonSaiCsig()) {
    GTEST_SKIP() << "Common SAI CSIG is unsupported";
  }
  auto setup = [this]() {
    auto config = commonSaiCsigConfig(cfg::CsigTagAction::UPDATE, kAbwcSignal);
    utility::findCfgPort(config, egressPort())->csigLinkLocator() =
        kEgressLinkLocator;
    configureProbe(config);
  };
  auto verify = [this]() {
    verifyEgressCsigTag(
        makeCsigProbeTag(kAbwcSignal, kAbwcProbeSignal),
        kHighAbwcBandId,
        kEgressLinkLocator);
  };
  verifyAcrossWarmBoots(setup, verify);
}

} // namespace facebook::fboss
