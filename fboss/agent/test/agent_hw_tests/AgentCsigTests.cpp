// (c) Meta Platforms, Inc. and affiliates. Confidential and proprietary.

#include <folly/io/Cursor.h>
#include <gtest/gtest.h>

#include <vector>

#include "fboss/agent/SwSwitch.h"
#include "fboss/agent/TxPacket.h"
#include "fboss/agent/packet/EthFrame.h"
#include "fboss/agent/packet/EthHdr.h"
#include "fboss/agent/packet/Ethertype.h"
#include "fboss/agent/packet/IPProto.h"
#include "fboss/agent/packet/IPv6Hdr.h"
#include "fboss/agent/packet/UDPHeader.h"
#include "fboss/agent/test/AgentHwTest.h"
#include "fboss/agent/test/EcmpSetupHelper.h"
#include "fboss/agent/test/TestUtils.h"
#include "fboss/agent/test/utils/ConfigUtils.h"
#include "fboss/agent/test/utils/PacketSnooper.h"
#include "fboss/agent/test/utils/TrapPacketUtils.h"
#include "fboss/lib/CommonUtils.h"

namespace facebook::fboss {

namespace {

constexpr uint8_t kAbwcSignalType = 1;
// Probe tag: ABWC bucket 7 with the valid bit (0x10) set, link locator 0x5.
constexpr uint8_t kProbeSignal = 0x17;
constexpr uint8_t kProbeLinkLocator = 0x5;
// Link locator programmed on the egress port, stamped by UPDATE.
constexpr uint8_t kEgressLinkLocator = 0x42;
// The legacy Leaba path writes ABWC bucket 0 for an idle egress link.
constexpr uint8_t kIdleUpdateSignal = 0x10;
// ABWC band for 76-100% available bandwidth (0-24% utilization).
constexpr uint8_t kHighAvailableBandwidthBandId = 3;
constexpr uint8_t kProbeHopLimit = 64;
constexpr size_t kProbePayloadSize = 50;

const folly::IPAddressV6 kProbeSrcIp{"1::10"};

// A copy of the probe the ASIC routed to dstIp (hop limit decremented). The
// egress tag action applies only to routed packets, so bridged copies don't
// count.
bool isRoutedProbeCopy(
    const utility::EthFrame& frame,
    const folly::IPAddressV6& dstIp) {
  const auto& v6 = frame.v6PayLoad();
  return v6.has_value() && v6->header().dstAddr == dstIp &&
      v6->header().hopLimit < kProbeHopLimit;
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
  std::vector<ProductionFeature> getProductionFeaturesVerified()
      const override {
    return {ProductionFeature::L3_FORWARDING};
  }

  // Legacy leaba CSIG uses per-port SAI extensions on Tajo.
  bool supportsLegacyLeabaCsig() const {
    return isSupportedOnAllAsics(HwAsic::Feature::CSIG) &&
        checkSameAndGetAsicForTesting(getAgentEnsemble()->getL3Asics())
            ->getAsicVendor() == HwAsic::AsicVendor::ASIC_VENDOR_TAJO;
  }

  // Broadcom uses switch-bound TAM INT profiles for standard SAI CSIG.
  bool supportsCommonSaiCsig() const {
    return isSupportedOnAllAsics(HwAsic::Feature::CSIG) &&
        checkSameAndGetAsicForTesting(getAgentEnsemble()->getL3Asics())
            ->getAsicVendor() == HwAsic::AsicVendor::ASIC_VENDOR_BCM;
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

  cfg::SwitchConfig commonSaiCsigConfig(cfg::CsigTagAction tagAction) {
    auto config = probeConfig();
    auto& csig = config.csig().ensure();
    csig.tagAction() = tagAction;
    cfg::CsigProfile profile;
    profile.tag()->format() = cfg::CsigTagFormat::COMPACT;
    profile.tag()->etherType() =
        static_cast<uint16_t>(ETHERTYPE::ETHERTYPE_CSIG);
    profile.measurement()->signal() =
        cfg::CsigSignal::AVAILABLE_BANDWIDTH_CAPACITY_PERCENTAGE;
    profile.measurement()->bandwidthMeasurement().ensure().intervalUsec() = 100;
    std::vector<cfg::CsigBand> bands(4);
    for (size_t i = 0; i < bands.size(); ++i) {
      bands[i].id() = i;
      bands[i].range()->min() = i == 0 ? 0 : i * 25 + 1;
      bands[i].range()->max() = (i + 1) * 25;
    }
    profile.measurement()->quantization()->set_bands(bands);
    csig.profiles()->push_back(profile);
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

  utility::EthFrame makeCsigProbe(const folly::IPAddressV6& dstIp) {
    const auto intfMac = getMacForFirstInterfaceWithPorts(getProgrammedState());
    EthHdr ethHdr(
        intfMac, intfMac, {}, static_cast<uint16_t>(ETHERTYPE::ETHERTYPE_IPV6));
    ethHdr.setCsigTag(
        CsigTag(kAbwcSignalType, kProbeSignal, kProbeLinkLocator));
    IPv6Hdr ipHdr(kProbeSrcIp, dstIp);
    ipHdr.setProtocol(static_cast<uint8_t>(IP_PROTO::IP_PROTO_UDP));
    ipHdr.hopLimit = kProbeHopLimit;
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
  std::vector<utility::EthFrame> sendProbeAndCollectRoutedCopies() {
    const auto dstIp = probeDstIp();
    const auto probe = makeCsigProbe(dstIp);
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
        if (isRoutedProbeCopy(frame, dstIp)) {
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
      uint8_t expectedSignal,
      std::optional<uint8_t> expectedLocator) {
    for (const auto& copy : sendProbeAndCollectRoutedCopies()) {
      const auto csigTag = copy.header().getCsigTag();
      ASSERT_TRUE(csigTag.has_value()) << copy;
      EXPECT_EQ(csigTag->signalType(), kAbwcSignalType) << copy;
      EXPECT_EQ(csigTag->signal(), expectedSignal) << copy;
      if (expectedLocator) {
        EXPECT_EQ(csigTag->linkLocator(), *expectedLocator) << copy;
      }
    }
  }

  void verifyEgressCsigTagStripped() {
    for (const auto& copy : sendProbeAndCollectRoutedCopies()) {
      EXPECT_FALSE(copy.header().getCsigTag().has_value()) << copy;
    }
  }
};

// STRIP egress removes the tag. The SDK default is PASSTHROUGH.
TEST_F(AgentCsigTest, strip) {
  const bool legacy = supportsLegacyLeabaCsig();
  if (!legacy && !supportsCommonSaiCsig()) {
    GTEST_SKIP() << "CSIG STRIP is unsupported";
  }
  auto setup = [this, legacy]() {
    configureProbe(
        legacy ? legacyLeabaCsigConfig(cfg::CsigTagAction::STRIP)
               : commonSaiCsigConfig(cfg::CsigTagAction::STRIP));
  };
  auto verify = [this]() { verifyEgressCsigTagStripped(); };
  verifyAcrossWarmBoots(setup, verify);
}

TEST_F(AgentCsigTest, update) {
  const bool legacy = supportsLegacyLeabaCsig();
  if (!legacy && !supportsCommonSaiCsig()) {
    GTEST_SKIP() << "CSIG UPDATE is unsupported";
  }
  auto setup = [this, legacy]() {
    configureProbe(
        legacy ? legacyLeabaCsigConfig(
                     cfg::CsigTagAction::UPDATE, kEgressLinkLocator)
               : commonSaiCsigConfig(cfg::CsigTagAction::UPDATE));
  };
  auto verify = [this, legacy]() {
    verifyEgressCsigTag(
        legacy ? kIdleUpdateSignal : kHighAvailableBandwidthBandId,
        legacy ? std::optional<uint8_t>{kEgressLinkLocator} : std::nullopt);
  };
  verifyAcrossWarmBoots(setup, verify);
}

TEST_F(AgentCsigTest, passthrough) {
  if (!supportsCommonSaiCsig()) {
    GTEST_SKIP() << "Broadcom SAI CSIG is unsupported";
  }
  auto setup = [this]() {
    auto config = commonSaiCsigConfig(cfg::CsigTagAction::UPDATE);
    configureProbe(config);
    config.csig()->tagAction() = cfg::CsigTagAction::PASSTHROUGH;
    applyNewConfig(config);
  };
  auto verify = [this]() {
    verifyEgressCsigTag(kProbeSignal, kProbeLinkLocator);
  };
  verifyAcrossWarmBoots(setup, verify);
}

TEST_F(AgentCsigTest, portMetadata) {
  if (!supportsCommonSaiCsig()) {
    GTEST_SKIP() << "Common SAI CSIG is unsupported";
  }
  auto setup = [this]() {
    auto config = commonSaiCsigConfig(cfg::CsigTagAction::UPDATE);
    utility::findCfgPort(config, egressPort())->csigLinkLocator() =
        kEgressLinkLocator;
    configureProbe(config);
  };
  auto verify = [this]() {
    verifyEgressCsigTag(kHighAvailableBandwidthBandId, kEgressLinkLocator);
  };
  verifyAcrossWarmBoots(setup, verify);
}

} // namespace facebook::fboss
