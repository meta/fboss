/*
 *  Copyright (c) Meta Platforms, Inc. and affiliates.
 *  All rights reserved.
 *
 *  This source code is licensed under the BSD-style license found in the
 *  LICENSE file in the root directory of this source tree. An additional grant
 *  of patent rights can be found in the PATENTS file in the same directory.
 *
 */

#include <fmt/core.h>
#include "fboss/agent/AddressUtil.h"
#include "fboss/agent/AgentFeatures.h"
#include "fboss/agent/HwAsicTable.h"
#include "fboss/agent/SwSwitchRouteUpdateWrapper.h"
#include "fboss/agent/ThriftHandler.h"
#include "fboss/agent/gen-cpp2/switch_config_constants.h"
#include "fboss/agent/if/gen-cpp2/common_types.h"
#include "fboss/agent/if/gen-cpp2/ctrl_types.h"
#include "fboss/agent/packet/PktFactory.h"
#include "fboss/agent/state/AclEntry.h"
#include "fboss/agent/state/AclMap.h"
#include "fboss/agent/state/MatchAction.h"
#include "fboss/agent/state/PbrUtils.h"
#include "fboss/agent/state/RouteNextHop.h"
#include "fboss/agent/state/RouteNextHopEntry.h"
#include "fboss/agent/state/SwitchState.h"
#include "fboss/agent/test/AgentHwTest.h"
#include "fboss/agent/test/EcmpSetupHelper.h"
#include "fboss/agent/test/ResourceLibUtil.h"
#include "fboss/agent/test/TestUtils.h"
#include "fboss/agent/test/utils/AclTestUtils.h"
#include "fboss/agent/test/utils/ConfigUtils.h"
#include "fboss/agent/test/utils/OlympicTestUtils.h"
#include "fboss/agent/test/utils/Srv6TestUtils.h"

DECLARE_bool(enable_nexthop_id_manager);

namespace facebook::fboss {

namespace {
constexpr uint8_t kDscp = 10;
constexpr uint8_t kDscp2 = 20;
constexpr uint8_t kDscp3 = 30;
// DSCP left unmapped -> internal traffic class 0, which the PBR ACL (TC 1) does
// not match, so traffic follows the route to the default NHG.
constexpr uint8_t kNoMatchDscp = 0;
constexpr auto kSrv6TunnelId = "srv6Tunnel0";
constexpr uint16_t kL4SrcPort = 10000;
constexpr uint16_t kL4DstPort = 20000;
constexpr int kNumPkts = 10;
constexpr uint64_t kVariance = 2;
// 802.1Q tag size carried by the TxPacket (P200 strips it before the ACL).
constexpr uint64_t kVlanTagBytes = 4;
constexpr auto kPbrRoutePrefix = "2222::";
constexpr auto kPbrDstIp = "2222::1";
constexpr auto kAnchorPrefix = "3333::";
constexpr auto kAnchorNextHop = "3333::1";
constexpr auto kPbrSrcIp = "2001::1";
constexpr auto kPbrSrcIpV4 = "10.0.0.1";
constexpr auto kSrv6DecapCounter = "srv6_decap_counter";
constexpr auto kSrv6TransitCounter = "srv6_transit_counter";
constexpr auto kPlainIpv6Counter = "plain_ipv6";
constexpr auto kPlainIpv4Counter = "plain_ipv4";
constexpr int64_t kLocatorWord3 = 0xfdadff00;
constexpr int64_t kSrv6DecapWord2 = 0x7fff0000;
constexpr auto kSrv6DecapDstIp = "fdad:ff00:7fff::1";
constexpr auto kSrv6TransitDstIp = "fdad:ff00:1234::1";
constexpr auto kPlainIpv4DstIp = "100.100.100.1";

// Keyed off the physical port so a next hop keeps its SID across warm boot and
// across the member-change sequence.
std::vector<folly::IPAddressV6> makeSidList(PortID port) {
  auto index = static_cast<int>(port);
  return {folly::IPAddressV6(
      fmt::format("3001:db8:{:x}:{:x}::", (index >> 8) + 1, index & 0xFF))};
}

template <typename NextHopT, typename... Args>
NextHopT makeSrv6NextHop(PortID port, Args&&... args) {
  return NextHopT(
      std::forward<Args>(args)...,
      ECMP_WEIGHT,
      std::nullopt,
      std::nullopt,
      std::nullopt,
      std::nullopt,
      makeSidList(port),
      TunnelType::SRV6_ENCAP,
      std::string(kSrv6TunnelId));
}

enum class NhgShape { SRV6, SINGLE_SRV6, IPV6, SINGLE_IPV6, MIXED };

std::vector<PortDescriptor> nhgPorts(
    const std::vector<PortDescriptor>& ports,
    NhgShape shape) {
  if (shape == NhgShape::SINGLE_SRV6 || shape == NhgShape::SINGLE_IPV6) {
    return {ports[0]};
  }
  return ports;
}

std::vector<PortID> nhgMembers(
    const std::vector<PortDescriptor>& ports,
    NhgShape shape) {
  std::vector<PortID> members;
  for (const auto& port : nhgPorts(ports, shape)) {
    members.push_back(port.phyPortID());
  }
  return members;
}

bool isSrv6Member(NhgShape shape, size_t index) {
  return shape == NhgShape::SRV6 || shape == NhgShape::SINGLE_SRV6 ||
      (shape == NhgShape::MIXED && index == 0);
}
} // namespace

class AgentPbrTest : public AgentHwTest {
 public:
  std::vector<ProductionFeature> getProductionFeaturesVerified()
      const override {
    return {
        ProductionFeature::PBR_ACL,
        ProductionFeature::SRV6_ENCAP,
        ProductionFeature::ACL_COUNTERS_EXTENDED_LABEL};
  }

 protected:
  void setCmdLineFlagOverrides() const override {
    AgentHwTest::setCmdLineFlagOverrides();
    FLAGS_enable_nexthop_id_manager = true;
  }

  cfg::SwitchConfig initialConfig(
      const AgentEnsemble& ensemble) const override {
    auto cfg = utility::onePortPerInterfaceConfig(
        ensemble.getSw(),
        ensemble.masterLogicalPortIds(),
        true /*interfaceHasSubnet*/);
    utility::addAclTable(
        &cfg,
        cfg::switch_config_constants::DEFAULT_PBR_ACL_TABLE(),
        1 /*priority*/,
        {cfg::AclTableActionType::COUNTER, cfg::AclTableActionType::REDIRECT},
        {cfg::AclTableQualifier::TC,
         cfg::AclTableQualifier::NEXT_HOP_GROUP_ID});
    utility::addQosMapsHelper(
        cfg,
        {{1 /*TC==CLASS_1*/, {kDscp}},
         {2 /*TC==CLASS_2*/, {kDscp2}},
         {3 /*TC==CLASS_3*/, {kDscp3}}},
        "pbrQos",
        ensemble.getSw()->getHwAsicTable()->getL3Asics());
    cfg.srv6Tunnels() = {utility::makeSrv6TunnelConfig(
        kSrv6TunnelId, InterfaceID(cfg.interfaces()[0].intfID().value()))};
    return cfg;
  }

  utility::EcmpSetupTargetedPorts6 ecmpHelper() const {
    return utility::EcmpSetupTargetedPorts6(getProgrammedState());
  }

  RouteNextHopSet makeNamedNhgSet(
      const std::vector<PortDescriptor>& ports,
      NhgShape shape = NhgShape::SRV6) const {
    auto helper = ecmpHelper();
    RouteNextHopSet nhops;
    auto members = nhgPorts(ports, shape);
    for (size_t i = 0; i < members.size(); ++i) {
      folly::IPAddress ip(helper.nhop(members[i]).ip);
      if (isSrv6Member(shape, i)) {
        nhops.insert(
            makeSrv6NextHop<UnresolvedNextHop>(members[i].phyPortID(), ip));
      } else {
        nhops.insert(UnresolvedNextHop(ip, ECMP_WEIGHT));
      }
    }
    return nhops;
  }

  void programPbrRoute(
      const std::string& nhgName,
      const std::string& prefix = kPbrRoutePrefix) {
    UnicastRoute route;
    route.dest()->ip() =
        facebook::network::toBinaryAddress(folly::IPAddress(prefix));
    route.dest()->prefixLength() = 64;
    NamedRouteDestination namedDest;
    namedDest.nextHopGroup() = nhgName;
    route.namedRouteDestination() = namedDest;
    auto updater = getSw()->getRouteUpdater();
    updater.addRoute(RouterID(0), ClientID::BGPD, route);
    updater.program();
  }

  void programPbrRouteVia(const std::string& nextHop) {
    UnicastRoute route;
    route.dest()->ip() =
        facebook::network::toBinaryAddress(folly::IPAddress(kPbrRoutePrefix));
    route.dest()->prefixLength() = 64;
    NextHopThrift nhop;
    nhop.address() =
        facebook::network::toBinaryAddress(folly::IPAddress(nextHop));
    route.nextHops() = {nhop};
    auto updater = getSw()->getRouteUpdater();
    updater.addRoute(RouterID(0), ClientID::BGPD, route);
    updater.program();
  }

  void addOrUpdateNamedNhgs(
      const std::vector<std::pair<std::string, RouteNextHopSet>>& groups) {
    auto nhgs = std::make_unique<std::vector<NextHopGroup>>();
    for (const auto& [name, nhops] : groups) {
      NextHopGroup group;
      group.name() = name;
      group.counterName() = name + "_cnt";
      group.nexthops() = {};
      for (const auto& nhop : nhops) {
        group.nexthops()->push_back(nhop.toThrift());
      }
      nhgs->push_back(std::move(group));
    }
    ThriftHandler handler(getSw());
    handler.addOrUpdateNamedNextHopGroups(std::move(nhgs));
  }

  NextHopGroup makeLinkLocalNhgGroup(
      const std::string& name,
      const std::vector<PortDescriptor>& ports) const {
    NextHopGroup group;
    group.name() = name;
    group.counterName() = name + "_cnt";
    group.nexthops() = {};
    auto helper = ecmpHelper();
    for (const auto& port : ports) {
      auto ecmpNhop = helper.nhop(port);
      CHECK(ecmpNhop.linkLocalNhopIp.has_value());
      NextHop nh = makeSrv6NextHop<ResolvedNextHop>(
          port.phyPortID(),
          folly::IPAddress(*ecmpNhop.linkLocalNhopIp),
          ecmpNhop.intf);
      group.nexthops()->push_back(nh.toThrift());
    }
    return group;
  }

  std::string kDefaultNhg() const {
    return "lspgrp_rb001-01-qxt1-qxs-default";
  }
  std::string kClassNhg() const {
    return "lspgrp_rb001-01-qxt1-qxs-bronze-class";
  }
  std::string kClass2Nhg() const {
    return "lspgrp_rb001-01-qxt1-qxs-silver-class";
  }
  std::string kClass3Nhg() const {
    return "lspgrp_rb001-01-qxt1-qxs-gold-class";
  }
  std::string kPolicy() const {
    return "pbrPolicy";
  }

  void addClassBasedPolicy(
      const std::string& policyName,
      const std::string& defaultNhg,
      const std::map<ForwardingClass, std::string>& class2Nhg) {
    ThriftHandler handler(getSw());
    ClassBasedPolicy cbfPolicy;
    cbfPolicy.name() = policyName;
    cbfPolicy.defaultNexthopGroup() = defaultNhg;
    cbfPolicy.class2NamedNextHopGroup() = class2Nhg;
    Policy policy;
    policy.cbfPolicy() = cbfPolicy;
    auto policies = std::make_unique<std::vector<Policy>>();
    policies->push_back(std::move(policy));
    handler.addPolicies(std::move(policies));
  }

  void addClassBasedPolicy(
      const std::map<ForwardingClass, std::string>& class2Nhg) {
    addClassBasedPolicy(kPolicy(), kDefaultNhg(), class2Nhg);
  }

  void addClassBasedPolicy() {
    addClassBasedPolicy({{ForwardingClass::CLASS_1, kClassNhg()}});
  }

  void setClassNhgMembers(const std::vector<PortDescriptor>& members) {
    addOrUpdateNamedNhgs({{kClassNhg(), makeNamedNhgSet(members)}});
  }

  void setDefaultNhgMembers(const std::vector<PortDescriptor>& members) {
    addOrUpdateNamedNhgs({{kDefaultNhg(), makeNamedNhgSet(members)}});
  }

  uint64_t sumOutPkts(const std::vector<PortID>& members) {
    uint64_t sum = 0;
    for (const auto& port : members) {
      sum += *getNextUpdatedPortStats(port).outUnicastPkts_();
    }
    return sum;
  }

  // Inject kNumPkts probes at the given DSCP, varying the L4 source port so
  // they spread across the egress group's members.
  uint64_t sendPbrBurst(uint8_t dscp, PortID injectPort) {
    return sendPbrBurst(dscp, injectPort, kPbrDstIp);
  }

  uint64_t
  sendPbrBurst(uint8_t dscp, PortID injectPort, const std::string& dstIp) {
    auto intfMac =
        getMacForFirstInterfaceWithPortsForTesting(getProgrammedState());
    auto srcMac = utility::MacAddressGenerator().get(intfMac.u64HBO() + 1);
    auto dst = folly::IPAddress(dstIp);
    auto src = folly::IPAddress(dst.isV6() ? kPbrSrcIp : kPbrSrcIpV4);
    uint64_t bytesSent = 0;
    for (int i = 0; i < kNumPkts; ++i) {
      auto pkt = utility::makeUDPTxPacket(
          getSw(),
          getVlanIDForTx(),
          srcMac,
          intfMac,
          src,
          dst,
          kL4SrcPort + i,
          kL4DstPort,
          dscp << 2 /*trafficClass byte*/,
          255 /*hopLimit*/);
      bytesSent += pkt->buf()->computeChainDataLength();
      getAgentEnsemble()->ensureSendPacketOutOfPort(std::move(pkt), injectPort);
    }
    return bytesSent;
  }

  uint64_t verifyBurst(
      uint8_t dscp,
      PortID injectPort,
      const std::vector<PortID>& expect,
      const std::vector<PortID>& notExpect) {
    return verifyBurst(dscp, injectPort, kPbrDstIp, expect, notExpect);
  }

  uint64_t verifyBurst(
      uint8_t dscp,
      PortID injectPort,
      const std::string& dstIp,
      const std::vector<PortID>& expect,
      const std::vector<PortID>& notExpect) {
    auto expectBefore = sumOutPkts(expect);
    auto notExpectBefore = sumOutPkts(notExpect);
    auto bytesSent = sendPbrBurst(dscp, injectPort, dstIp);
    WITH_RETRIES({
      EXPECT_EVENTUALLY_GE(sumOutPkts(expect) - expectBefore, kNumPkts);
      // A redirect that only partly works leaks probes here in bulk, so the
      // bound has to stay well under kNumPkts. It is not zero because
      // control-plane traffic also egresses these ports.
      EXPECT_EVENTUALLY_LE(sumOutPkts(notExpect) - notExpectBefore, kVariance);
    });
    return bytesSent;
  }

  // Stats come from the last collection, which can predate the entry or, after
  // warm boot, the counter's retained hardware value; only trust a baseline two
  // successive ticks agree on.
  uint64_t settledPbrCounter(
      const std::string& counterName,
      PortID injectPort) {
    uint64_t settled = utility::getAclInOutPackets(getSw(), counterName);
    WITH_RETRIES({
      getNextUpdatedPortStats(injectPort);
      auto pkts = utility::getAclInOutPackets(getSw(), counterName);
      EXPECT_EVENTUALLY_EQ(pkts, settled);
      settled = pkts;
    });
    return settled;
  }

  void verifyRedirectAndCounter(
      const std::vector<PortID>& classMembers,
      const std::vector<PortID>& defaultMembers,
      PortID injectPort) {
    auto state = getProgrammedState();
    auto aclMap = state->getAclsForTable(
        cfg::AclStage::INGRESS,
        cfg::switch_config_constants::DEFAULT_PBR_ACL_TABLE());
    ASSERT_NE(aclMap, nullptr);
    int pbrEntries = 0;
    int entriesWithCounter = 0;
    std::optional<std::string> counterName;
    std::vector<cfg::CounterType> counterTypes;
    for (const auto& [_, entry] : std::as_const(*aclMap)) {
      if (entry->getNextHopGroupId().has_value()) {
        ++pbrEntries;
        if (auto aclAction = entry->getAclAction()) {
          auto matchAction = MatchAction::fromThrift(aclAction->toThrift());
          if (auto trafficCounter = matchAction.getTrafficCounter()) {
            ++entriesWithCounter;
            counterName = *trafficCounter->name();
            counterTypes = *trafficCounter->types();
          }
        }
      }
    }
    // The fixture programs one policy with one traffic class, so a second
    // entry means a swap left its temporary copy behind.
    EXPECT_EQ(pbrEntries, 1);

    if (!isSupportedOnAllAsics(HwAsic::Feature::PBR_ACL)) {
      return;
    }
    EXPECT_EQ(entriesWithCounter, pbrEntries);
    ASSERT_TRUE(counterName.has_value());

    auto byteCounters =
        isSupportedOnAllAsics(HwAsic::Feature::ACL_BYTE_COUNTER) ||
        isSupportedOnAllAsics(HwAsic::Feature::PBR_ACL_BYTE_COUNTER);
    EXPECT_EQ(
        std::count(
            counterTypes.begin(), counterTypes.end(), cfg::CounterType::BYTES),
        1);
    auto pktsBefore = settledPbrCounter(*counterName, injectPort);
    auto bytesBefore =
        utility::getAclInOutPackets(getSw(), *counterName, true /*bytes*/);
    auto bytesSent =
        verifyBurst(kDscp, injectPort, classMembers, defaultMembers);
    WITH_RETRIES({
      EXPECT_EVENTUALLY_GE(
          utility::getAclInOutPackets(getSw(), *counterName),
          pktsBefore + kNumPkts);
      if (byteCounters) {
        // On P200 the ACL counts the untagged frame: the TxPacket carries a
        // 4-byte VLAN tag per packet that is stripped before the ACL, so allow
        // that much slack per packet. Other ASICs keep the exact expectation.
        uint64_t expectedBytes = bytesBefore + bytesSent;
        if (checkSameAndGetAsicForTesting(getAgentEnsemble()->getL3Asics())
                ->getAsicType() == cfg::AsicType::ASIC_TYPE_P200) {
          expectedBytes -= kVlanTagBytes * kNumPkts;
        }
        EXPECT_EVENTUALLY_GE(
            utility::getAclInOutPackets(getSw(), *counterName, true /*bytes*/),
            expectedBytes);
      }
    });
  }

  void verifyNhgShapes(NhgShape defaultShape, NhgShape classShape) {
    auto setup = [&, this]() {
      auto helper = ecmpHelper();
      auto ports = helper.ecmpPortDescs(5);
      applyNewState([&](const std::shared_ptr<SwitchState>& in) {
        return helper.resolveNextHops(
            in, {ports[0], ports[1], ports[2], ports[3]});
      });
      addOrUpdateNamedNhgs(
          {{kDefaultNhg(), makeNamedNhgSet({ports[0], ports[1]}, defaultShape)},
           {kClassNhg(), makeNamedNhgSet({ports[2], ports[3]}, classShape)}});
      addClassBasedPolicy();
      programPbrRoute(kDefaultNhg());
    };

    auto verify = [&, this]() {
      verifyPbrForwarding(defaultShape, classShape);
    };

    verifyAcrossWarmBoots(setup, verify);
  }

  void verifyPbrForwarding(NhgShape defaultShape, NhgShape classShape) {
    auto ports = ecmpHelper().ecmpPortDescs(5);
    auto classMembers = nhgMembers({ports[2], ports[3]}, classShape);
    auto defaultMembers = nhgMembers({ports[0], ports[1]}, defaultShape);
    auto injectPort = ports[4].phyPortID();
    verifyRedirectAndCounter(classMembers, defaultMembers, injectPort);
    if (!isSupportedOnAllAsics(HwAsic::Feature::PBR_ACL)) {
      return;
    }
    verifyBurst(kNoMatchDscp, injectPort, defaultMembers, classMembers);
  }

  void verifyRecursiveRouteOnSingleMemberDefaultNhg(bool policyLast) {
    auto setup = [&, this]() {
      auto helper = ecmpHelper();
      auto ports = helper.ecmpPortDescs(5);
      applyNewState([&](const std::shared_ptr<SwitchState>& in) {
        return helper.resolveNextHops(
            in, {ports[0], ports[1], ports[2], ports[3]});
      });
      addOrUpdateNamedNhgs(
          {{kDefaultNhg(),
            makeNamedNhgSet({ports[0], ports[1]}, NhgShape::SINGLE_SRV6)},
           {kClassNhg(), makeNamedNhgSet({ports[2], ports[3]})}});
      if (!policyLast) {
        addClassBasedPolicy();
      }
      programPbrRoute(kDefaultNhg(), kAnchorPrefix);
      programPbrRouteVia(kAnchorNextHop);
      if (policyLast) {
        addClassBasedPolicy();
      }
    };

    auto verify = [this]() {
      verifyPbrForwarding(NhgShape::SINGLE_SRV6, NhgShape::SRV6);
    };

    verifyAcrossWarmBoots(setup, verify);
  }
};

class AgentPbrCountingAclTest : public AgentPbrTest {
 public:
  std::vector<ProductionFeature> getProductionFeaturesVerified()
      const override {
    auto features = AgentPbrTest::getProductionFeaturesVerified();
    features.push_back(ProductionFeature::DST_IPV6_WORD_ACL_QUALIFIERS);
    return features;
  }

 protected:
  cfg::SwitchConfig initialConfig(
      const AgentEnsemble& ensemble) const override {
    auto cfg = AgentPbrTest::initialConfig(ensemble);
    const auto& pbrTable =
        cfg::switch_config_constants::DEFAULT_PBR_ACL_TABLE();
    auto table = utility::getAclTable(cfg, cfg::AclStage::INGRESS, pbrTable);
    table->actionTypes()->push_back(cfg::AclTableActionType::PACKET_ACTION);
    table->qualifiers()->push_back(cfg::AclTableQualifier::DST_IPV6_WORD3);
    table->qualifiers()->push_back(cfg::AclTableQualifier::DST_IPV6_WORD2);
    table->qualifiers()->push_back(cfg::AclTableQualifier::ETHER_TYPE);
    table->qualifiers()->push_back(cfg::AclTableQualifier::DST_IPV4);

    auto makeAcl = [](const std::string& name) {
      cfg::AclEntry acl;
      acl.name() = name;
      acl.actionType() = cfg::AclActionType::PERMIT;
      return acl;
    };
    auto decap = makeAcl(kSrv6DecapCounter);
    decap.dstIpV6Word3() = kLocatorWord3;
    decap.dstIpV6Word2() = kSrv6DecapWord2;
    auto transit = makeAcl(kSrv6TransitCounter);
    transit.dstIpV6Word3() = kLocatorWord3;
    auto plainV6 = makeAcl(kPlainIpv6Counter);
    plainV6.etherType() = cfg::EtherType::IPv6;
    auto plainV4 = makeAcl(kPlainIpv4Counter);
    plainV4.etherType() = cfg::EtherType::IPv4;
    for (const auto& acl : {decap, transit, plainV6, plainV4}) {
      utility::addAclEntry(&cfg, acl, pbrTable);
      utility::addAclStat(
          &cfg,
          *acl.name(),
          *acl.name(),
          {cfg::CounterType::PACKETS, cfg::CounterType::BYTES});
    }
    return cfg;
  }

  void verifyProbeCountedBy(
      uint8_t dscp,
      const std::string& dstIp,
      const std::string& counter,
      PortID injectPort) {
    const std::vector<std::string> counters = {
        makePbrCounterName(ForwardingClass::CLASS_1, kClassNhg()),
        kSrv6DecapCounter,
        kSrv6TransitCounter,
        kPlainIpv6Counter,
        kPlainIpv4Counter};
    auto pktsBefore = utility::getAclInOutPacketsMap(getSw(), counters);
    WITH_RETRIES({
      getNextUpdatedPortStats(injectPort);
      auto pktsNow = utility::getAclInOutPacketsMap(getSw(), counters);
      EXPECT_EVENTUALLY_EQ(pktsNow, pktsBefore);
      pktsBefore = pktsNow;
    });
    const auto loopbackCounter =
        folly::IPAddress(dstIp).isV6() ? kPlainIpv6Counter : kPlainIpv4Counter;
    sendPbrBurst(dscp, injectPort, dstIp);
    WITH_RETRIES({
      auto pktsAfter = utility::getAclInOutPacketsMap(getSw(), counters);
      for (const auto& name : counters) {
        uint64_t maxHits = kVariance + (name == counter ? kNumPkts : 0) +
            (name == loopbackCounter ? kNumPkts : 0);
        if (name == counter) {
          EXPECT_EVENTUALLY_GE(pktsAfter[name], pktsBefore[name] + kNumPkts);
        }
        EXPECT_EVENTUALLY_LE(pktsAfter[name], pktsBefore[name] + maxHits);
      }
    });
  }
};

class AgentPbrMixedNhgTest : public AgentPbrTest {
 public:
  std::vector<ProductionFeature> getProductionFeaturesVerified()
      const override {
    auto features = AgentPbrTest::getProductionFeaturesVerified();
    features.push_back(ProductionFeature::MIXED_IP_SRV6_NEXT_HOP_GROUPS);
    return features;
  }

 protected:
  void setCmdLineFlagOverrides() const override {
    AgentPbrTest::setCmdLineFlagOverrides();
    FLAGS_allow_mixed_ip_srv6_nhop_groups = true;
  }
};

TEST_F(AgentPbrTest, ProgramPolicyAcl) {
  auto setup = [this]() {
    auto helper = ecmpHelper();
    auto ports = helper.ecmpPortDescs(5);

    // 1. Resolve nexthops on the default + class NHG member ports.
    applyNewState([&](const std::shared_ptr<SwitchState>& in) {
      return helper.resolveNextHops(
          in, {ports[0], ports[1], ports[2], ports[3]});
    });

    // 2. Create the named next-hop groups the policy references. Both are
    // multi-member so the default resolves to a SAI next-hop-group (matching
    // the ACL's ROUTE_DST) and the class exercises ECMP redirect.
    addOrUpdateNamedNhgs(
        {{kDefaultNhg(), makeNamedNhgSet({ports[0], ports[1]})},
         {kClassNhg(), makeNamedNhgSet({ports[2], ports[3]})}});

    // 3. Add a class-based policy: default NHG + CLASS_1 -> class NHG.
    addClassBasedPolicy();

    // 4. Bind a route to the default NHG by name. Nothing is synthesized until
    // a route references the policy.
    programPbrRoute(kDefaultNhg());
  };

  auto verify = [this]() {
    auto ports = ecmpHelper().ecmpPortDescs(5);
    verifyRedirectAndCounter(
        {ports[2].phyPortID(), ports[3].phyPortID()},
        {ports[0].phyPortID(), ports[1].phyPortID()},
        ports[4].phyPortID());
  };

  verifyAcrossWarmBoots(setup, verify);
}

TEST_F(AgentPbrTest, ProgramPolicyAclViaPolicyRoute) {
  auto setup = [this]() {
    auto helper = ecmpHelper();
    auto ports = helper.ecmpPortDescs(5);

    // 1. Resolve neighbors at link-local so the link-local named-NHG members
    // resolve to programmable SAI next hops.
    applyNewState([&](const std::shared_ptr<SwitchState>& in) {
      return helper.resolveNextHops(
          in, {ports[0], ports[1], ports[2], ports[3]}, true /*useLinkLocal*/);
    });

    // 2. Create the named next-hop groups via Thrift (link-local next hops pass
    // validateLinkLocalNextHopInterfaces).
    ThriftHandler handler(getSw());
    auto nhgs = std::make_unique<std::vector<NextHopGroup>>();
    nhgs->push_back(makeLinkLocalNhgGroup(kDefaultNhg(), {ports[0], ports[1]}));
    nhgs->push_back(makeLinkLocalNhgGroup(kClassNhg(), {ports[2], ports[3]}));
    handler.addOrUpdateNamedNextHopGroups(std::move(nhgs));

    // 3. Add a class-based policy: default NHG + CLASS_1 -> class NHG.
    addClassBasedPolicy();

    // 4. Bind a route to the policy via policyName; the RIB resolves it to the
    // policy's default NHG.
    UnicastRoute route;
    route.dest()->ip() =
        facebook::network::toBinaryAddress(folly::IPAddress(kPbrRoutePrefix));
    route.dest()->prefixLength() = 64;
    NamedRouteDestination namedDest;
    namedDest.policyName() = kPolicy();
    route.namedRouteDestination() = namedDest;
    auto updater = getSw()->getRouteUpdater();
    updater.addRoute(RouterID(0), ClientID::BGPD, route);
    updater.program();
  };

  auto verify = [this]() {
    auto ports = ecmpHelper().ecmpPortDescs(5);
    verifyRedirectAndCounter(
        {ports[2].phyPortID(), ports[3].phyPortID()},
        {ports[0].phyPortID(), ports[1].phyPortID()},
        ports[4].phyPortID());
  };

  verifyAcrossWarmBoots(setup, verify);
}

TEST_F(AgentPbrTest, ClassNhgSingleSrv6Nexthop) {
  verifyNhgShapes(NhgShape::SRV6, NhgShape::SINGLE_SRV6);
}

TEST_F(AgentPbrTest, ClassNhgIpv6Nexthops) {
  verifyNhgShapes(NhgShape::SRV6, NhgShape::IPV6);
}

TEST_F(AgentPbrTest, ClassNhgSingleIpv6Nexthop) {
  verifyNhgShapes(NhgShape::SRV6, NhgShape::SINGLE_IPV6);
}

TEST_F(AgentPbrTest, DefaultNhgSingleSrv6Nexthop) {
  verifyNhgShapes(NhgShape::SINGLE_SRV6, NhgShape::SRV6);
}

TEST_F(AgentPbrTest, DefaultNhgIpv6Nexthops) {
  verifyNhgShapes(NhgShape::IPV6, NhgShape::SRV6);
}

TEST_F(AgentPbrTest, DefaultNhgSingleIpv6Nexthop) {
  verifyNhgShapes(NhgShape::SINGLE_IPV6, NhgShape::SRV6);
}

TEST_F(AgentPbrTest, RecursiveRouteOnSingleMemberDefaultNhg) {
  verifyRecursiveRouteOnSingleMemberDefaultNhg(false /*policyLast*/);
}

TEST_F(AgentPbrTest, RecursiveRouteOnSingleMemberDefaultNhgPolicyLast) {
  verifyRecursiveRouteOnSingleMemberDefaultNhg(true /*policyLast*/);
}

TEST_F(AgentPbrMixedNhgTest, ClassNhgMixedNexthops) {
  verifyNhgShapes(NhgShape::SRV6, NhgShape::MIXED);
}

TEST_F(AgentPbrMixedNhgTest, DefaultNhgMixedNexthops) {
  verifyNhgShapes(NhgShape::MIXED, NhgShape::SRV6);
}

TEST_F(AgentPbrTest, PbrRedirectNhgMemberChange) {
  auto setup = [this]() {
    auto helper = ecmpHelper();
    auto ports = helper.ecmpPortDescs(8);

    applyNewState([&](const std::shared_ptr<SwitchState>& in) {
      return helper.resolveNextHops(
          in,
          {ports[0],
           ports[1],
           ports[2],
           ports[3],
           ports[4],
           ports[5],
           ports[6]});
    });

    // default NHG = ports[0..1]; CLASS_2 NHG initial members = ports[2..3];
    // CLASS_3 NHG = ports[4..5].
    addOrUpdateNamedNhgs(
        {{kDefaultNhg(), makeNamedNhgSet({ports[0], ports[1]})},
         {kClass2Nhg(), makeNamedNhgSet({ports[2], ports[3]})},
         {kClass3Nhg(), makeNamedNhgSet({ports[4], ports[5]})}});

    // CLASS_1 redirects to the default NHG, so its entry must be programmed
    // even though the redirect is a no-op on the wire.
    addClassBasedPolicy(
        {{ForwardingClass::CLASS_1, kDefaultNhg()},
         {ForwardingClass::CLASS_2, kClass2Nhg()},
         {ForwardingClass::CLASS_3, kClass3Nhg()}});

    programPbrRoute(kDefaultNhg());
  };

  auto verify = [this]() {
    if (!isSupportedOnAllAsics(HwAsic::Feature::PBR_ACL)) {
      return;
    }
    auto helper = ecmpHelper();
    auto ports = helper.ecmpPortDescs(8);
    const std::vector<PortID> defaultMembers = {
        ports[0].phyPortID(), ports[1].phyPortID()};
    const std::vector<PortID> class2InitialMembers = {
        ports[2].phyPortID(), ports[3].phyPortID()};
    const std::vector<PortID> class3Members = {
        ports[4].phyPortID(), ports[5].phyPortID()};
    const std::vector<PortID> class2NewMembers = {ports[6].phyPortID()};
    const auto injectPort = ports[7].phyPortID();

    auto setClass2NhgMembers = [&](const std::vector<PortDescriptor>& members) {
      addOrUpdateNamedNhgs({{kClass2Nhg(), makeNamedNhgSet(members)}});
    };

    // Re-establish the initial CLASS_2 members so the sequence is idempotent
    // across warm boots (a prior verify pass may have left the new members).
    setClass2NhgMembers({ports[2], ports[3]});

    // 1. Non-matching traffic follows the route to the default NHG.
    verifyBurst(kNoMatchDscp, injectPort, defaultMembers, class2InitialMembers);
    // 2. CLASS_1 redirects to the default NHG, so matching traffic lands where
    // the route would have sent it anyway.
    verifyBurst(kDscp, injectPort, defaultMembers, class2InitialMembers);
    // 3. CLASS_2 and CLASS_3 each redirect to their own group.
    verifyBurst(kDscp2, injectPort, class2InitialMembers, class3Members);
    verifyBurst(kDscp3, injectPort, class3Members, class2InitialMembers);

    // 4. Change only CLASS_2's members.
    setClass2NhgMembers({ports[6]});

    // 5. CLASS_2 egresses the new members, and CLASS_3 is undisturbed.
    verifyBurst(kDscp2, injectPort, class2NewMembers, class2InitialMembers);
    verifyBurst(kDscp3, injectPort, class3Members, class2NewMembers);
  };

  verifyAcrossWarmBoots(setup, verify);
}

// The redirect group's members change, so its normalized id changes and the
// rule is reprogrammed. Under break-before-make the SAI counter object is
// destroyed and recreated and the count restarts at zero; under
// make-before-break the rule and its temporary copy name the one counter, its
// refcount never reaches zero, and the count carries over.
TEST_F(AgentPbrTest, RedirectNhgMemberChangeKeepsCounter) {
  auto setup = [this]() {
    auto helper = ecmpHelper();
    auto ports = helper.ecmpPortDescs(7);
    applyNewState([&](const std::shared_ptr<SwitchState>& in) {
      return helper.resolveNextHops(
          in, {ports[0], ports[1], ports[2], ports[3], ports[4], ports[5]});
    });
    addOrUpdateNamedNhgs(
        {{kDefaultNhg(), makeNamedNhgSet({ports[0], ports[1]})},
         {kClassNhg(), makeNamedNhgSet({ports[2], ports[3]})}});
    addClassBasedPolicy();
    programPbrRoute(kDefaultNhg());
  };

  auto verify = [this]() {
    if (!isSupportedOnAllAsics(HwAsic::Feature::PBR_ACL)) {
      return;
    }
    auto helper = ecmpHelper();
    auto ports = helper.ecmpPortDescs(7);
    const std::vector<PortID> initialMembers = {
        ports[2].phyPortID(), ports[3].phyPortID()};
    const std::vector<PortID> newMembers = {
        ports[4].phyPortID(), ports[5].phyPortID()};
    const auto injectPort = ports[6].phyPortID();

    // 1. Re-establish the initial members so the sequence is idempotent across
    // the warm boot pass.
    setClassNhgMembers({ports[2], ports[3]});
    auto counter = makePbrCounterName(ForwardingClass::CLASS_1, kClassNhg());
    auto base = settledPbrCounter(counter, injectPort);

    // 2. Traffic redirects to the initial members and is counted.
    verifyBurst(kDscp, injectPort, initialMembers, newMembers);
    WITH_RETRIES({
      EXPECT_EVENTUALLY_GE(
          utility::getAclInOutPackets(getSw(), counter), base + kNumPkts);
    });
    auto afterFirstBurst = utility::getAclInOutPackets(getSw(), counter);

    // 3. The swap under test.
    setClassNhgMembers({ports[4], ports[5]});

    // 4. Traffic redirects to the new members, and the counter picks up where
    // it left off rather than restarting.
    verifyBurst(kDscp, injectPort, newMembers, initialMembers);
    WITH_RETRIES({
      EXPECT_EVENTUALLY_GE(
          utility::getAclInOutPackets(getSw(), counter),
          afterFirstBurst + kNumPkts);
    });
  };

  verifyAcrossWarmBoots(setup, verify);
}

// Bursts bracket the swap rather than spanning it, so this covers the end
// state, not the width of the transition. The delta ordering is unit tested.
TEST_F(AgentPbrTest, DefaultNhgMemberChangeReprogramsMatch) {
  auto setup = [this]() {
    auto helper = ecmpHelper();
    auto ports = helper.ecmpPortDescs(7);
    applyNewState([&](const std::shared_ptr<SwitchState>& in) {
      return helper.resolveNextHops(
          in, {ports[0], ports[1], ports[2], ports[3], ports[4], ports[5]});
    });
    addOrUpdateNamedNhgs(
        {{kDefaultNhg(), makeNamedNhgSet({ports[0], ports[1]})},
         {kClassNhg(), makeNamedNhgSet({ports[2], ports[3]})}});
    addClassBasedPolicy();
    programPbrRoute(kDefaultNhg());
  };

  auto verify = [this]() {
    if (!isSupportedOnAllAsics(HwAsic::Feature::PBR_ACL)) {
      return;
    }
    auto helper = ecmpHelper();
    auto ports = helper.ecmpPortDescs(7);
    const std::vector<PortID> classMembers = {
        ports[2].phyPortID(), ports[3].phyPortID()};
    const std::vector<PortID> newDefaultMembers = {
        ports[4].phyPortID(), ports[5].phyPortID()};
    const auto injectPort = ports[6].phyPortID();

    // 1. Re-establish the initial default members so the sequence is idempotent
    // across the warm boot pass.
    setDefaultNhgMembers({ports[0], ports[1]});
    auto counter = makePbrCounterName(ForwardingClass::CLASS_1, kClassNhg());
    auto base = settledPbrCounter(counter, injectPort);

    // 2. Class traffic redirects away from the default group and is counted.
    verifyBurst(kDscp, injectPort, classMembers, newDefaultMembers);
    WITH_RETRIES({
      EXPECT_EVENTUALLY_GE(
          utility::getAclInOutPackets(getSw(), counter), base + kNumPkts);
    });
    auto afterFirstBurst = utility::getAclInOutPackets(getSw(), counter);

    // 3. The match swap under test.
    setDefaultNhgMembers({ports[4], ports[5]});

    // 4. The rule re-matched the new id, so class traffic still redirects while
    // unmatched traffic follows the route to the new default members.
    verifyBurst(kDscp, injectPort, classMembers, newDefaultMembers);
    verifyBurst(kNoMatchDscp, injectPort, newDefaultMembers, classMembers);
    WITH_RETRIES({
      EXPECT_EVENTUALLY_GE(
          utility::getAclInOutPackets(getSw(), counter),
          afterFirstBurst + kNumPkts);
    });
  };

  verifyAcrossWarmBoots(setup, verify);
}

// Two policies, so two ACL entries at the one shared PBR priority. They are
// told apart in hardware only by the SAI ACL entry label, so this is the
// real-SDK proof that a shared priority programs and survives warm boot.
TEST_F(AgentPbrTest, TwoPoliciesShareOnePriority) {
  const std::string kPolicyB = "pbrPolicyB";
  const std::string kDefaultNhgB = "lspgrp_rb001-01-qxt1-qxs-defaultB";
  const std::string kClassNhgB = "lspgrp_rb001-01-qxt1-qxs-bronze-classB";
  constexpr auto kPbrRoutePrefixB = "4444::";
  constexpr auto kPbrDstIpB = "4444::1";

  auto setup = [&, this]() {
    auto helper = ecmpHelper();
    auto ports = helper.ecmpPortDescs(5);

    applyNewState([&](const std::shared_ptr<SwitchState>& in) {
      return helper.resolveNextHops(
          in, {ports[0], ports[1], ports[2], ports[3]});
    });

    // A matches the NHG on {0,1} and redirects to {2,3}; B matches the NHG on
    // {2,3} and redirects to {0,1}. Crossing them keeps both match NHGs
    // multi-member (so each resolves to a SAI next-hop-group that the ACL's
    // ROUTE_DST can equal) without needing more ports.
    addOrUpdateNamedNhgs(
        {{kDefaultNhg(), makeNamedNhgSet({ports[0], ports[1]})},
         {kClassNhg(), makeNamedNhgSet({ports[2], ports[3]})},
         {kDefaultNhgB, makeNamedNhgSet({ports[2], ports[3]})},
         {kClassNhgB, makeNamedNhgSet({ports[0], ports[1]})}});

    addClassBasedPolicy();
    addClassBasedPolicy(
        kPolicyB, kDefaultNhgB, {{ForwardingClass::CLASS_1, kClassNhgB}});

    programPbrRoute(kDefaultNhg());
    programPbrRoute(kDefaultNhgB, kPbrRoutePrefixB);
  };

  auto verify = [&, this]() {
    auto aclMap = getProgrammedState()->getAclsForTable(
        cfg::AclStage::INGRESS,
        cfg::switch_config_constants::DEFAULT_PBR_ACL_TABLE());
    ASSERT_NE(aclMap, nullptr);

    // 1. Both rules are present, at one priority, distinguished by name.
    auto entryA = aclMap->getEntryIf(makePbrAclEntryName(
        kPolicy(), ForwardingClass::CLASS_1, false /*temporary*/));
    auto entryB = aclMap->getEntryIf(makePbrAclEntryName(
        kPolicyB, ForwardingClass::CLASS_1, false /*temporary*/));
    ASSERT_NE(entryA, nullptr);
    ASSERT_NE(entryB, nullptr);
    EXPECT_EQ(entryA->getPriority(), FLAGS_pbr_acl_priority);
    EXPECT_EQ(entryB->getPriority(), FLAGS_pbr_acl_priority);

    if (!isSupportedOnAllAsics(HwAsic::Feature::PBR_ACL)) {
      return;
    }

    auto helper = ecmpHelper();
    auto ports = helper.ecmpPortDescs(5);
    const std::vector<PortID> groupA = {
        ports[0].phyPortID(), ports[1].phyPortID()};
    const std::vector<PortID> groupB = {
        ports[2].phyPortID(), ports[3].phyPortID()};
    const auto injectPort = ports[4].phyPortID();

    auto counterA = makePbrCounterName(ForwardingClass::CLASS_1, kClassNhg());
    auto counterB = makePbrCounterName(ForwardingClass::CLASS_1, kClassNhgB);
    auto pktsA = settledPbrCounter(counterA, injectPort);
    auto pktsB = settledPbrCounter(counterB, injectPort);

    // 2. Each rule redirects its own traffic to the other group's ports.
    verifyBurst(kDscp, injectPort, kPbrDstIp, groupB, groupA);
    verifyBurst(kDscp, injectPort, kPbrDstIpB, groupA, groupB);

    // 3. Each rule counts its own traffic, so hardware kept them apart.
    WITH_RETRIES({
      EXPECT_EVENTUALLY_EQ(
          utility::getAclInOutPackets(getSw(), counterA), pktsA + kNumPkts);
      EXPECT_EVENTUALLY_EQ(
          utility::getAclInOutPackets(getSw(), counterB), pktsB + kNumPkts);
    });
  };

  verifyAcrossWarmBoots(setup, verify);
}

TEST_F(AgentPbrTest, TwoPoliciesMatchSwapTogether) {
  const std::string kPolicyB = "pbrPolicyB";
  const std::string kDefaultNhgB = "lspgrp_rb001-01-qxt1-qxs-defaultB";
  const std::string kClassNhgB = "lspgrp_rb001-01-qxt1-qxs-bronze-classB";
  constexpr auto kPbrRoutePrefixB = "4444::";
  constexpr auto kPbrDstIpB = "4444::1";

  auto setup = [&, this]() {
    auto helper = ecmpHelper();
    auto ports = helper.ecmpPortDescs(8);
    applyNewState([&](const std::shared_ptr<SwitchState>& in) {
      return helper.resolveNextHops(
          in,
          {ports[0],
           ports[1],
           ports[2],
           ports[3],
           ports[4],
           ports[5],
           ports[6]});
    });
    addOrUpdateNamedNhgs(
        {{kDefaultNhg(), makeNamedNhgSet({ports[0], ports[1]})},
         {kClassNhg(), makeNamedNhgSet({ports[2], ports[3]})},
         {kDefaultNhgB, makeNamedNhgSet({ports[2], ports[3]})},
         {kClassNhgB, makeNamedNhgSet({ports[0], ports[1]})}});
    addClassBasedPolicy();
    addClassBasedPolicy(
        kPolicyB, kDefaultNhgB, {{ForwardingClass::CLASS_1, kClassNhgB}});
    programPbrRoute(kDefaultNhg());
    programPbrRoute(kDefaultNhgB, kPbrRoutePrefixB);
  };

  auto verify = [&, this]() {
    if (!isSupportedOnAllAsics(HwAsic::Feature::PBR_ACL)) {
      return;
    }
    auto helper = ecmpHelper();
    auto ports = helper.ecmpPortDescs(8);
    const std::vector<PortID> groupA = {
        ports[0].phyPortID(), ports[1].phyPortID()};
    const std::vector<PortID> groupB = {
        ports[2].phyPortID(), ports[3].phyPortID()};
    const std::vector<PortID> newDefaultA = {
        ports[4].phyPortID(), ports[5].phyPortID()};
    const std::vector<PortID> newDefaultB = {
        ports[5].phyPortID(), ports[6].phyPortID()};
    const auto injectPort = ports[7].phyPortID();

    // 1. Re-establish the starting members so the sequence is idempotent across
    // the warm boot pass.
    addOrUpdateNamedNhgs(
        {{kDefaultNhg(), makeNamedNhgSet({ports[0], ports[1]})},
         {kDefaultNhgB, makeNamedNhgSet({ports[2], ports[3]})}});

    auto counterA = makePbrCounterName(ForwardingClass::CLASS_1, kClassNhg());
    auto counterB = makePbrCounterName(ForwardingClass::CLASS_1, kClassNhgB);
    auto baseA = settledPbrCounter(counterA, injectPort);
    auto baseB = settledPbrCounter(counterB, injectPort);

    // 2. Both match ids move in a single update.
    addOrUpdateNamedNhgs(
        {{kDefaultNhg(), makeNamedNhgSet({ports[4], ports[5]})},
         {kDefaultNhgB, makeNamedNhgSet({ports[5], ports[6]})}});

    // 3. Both rules re-matched their new id: class traffic still redirects,
    // and unmatched traffic follows each route to its new default members.
    verifyBurst(kDscp, injectPort, kPbrDstIp, groupB, newDefaultA);
    verifyBurst(kDscp, injectPort, kPbrDstIpB, groupA, newDefaultB);
    verifyBurst(kNoMatchDscp, injectPort, kPbrDstIp, newDefaultA, groupB);
    verifyBurst(kNoMatchDscp, injectPort, kPbrDstIpB, newDefaultB, groupA);

    // 4. Neither counter reset, so neither rule was torn down and rebuilt.
    WITH_RETRIES({
      EXPECT_EVENTUALLY_EQ(
          utility::getAclInOutPackets(getSw(), counterA), baseA + kNumPkts);
      EXPECT_EVENTUALLY_EQ(
          utility::getAclInOutPackets(getSw(), counterB), baseB + kNumPkts);
    });
  };

  verifyAcrossWarmBoots(setup, verify);
}

TEST_F(AgentPbrTest, UnreferencedPolicyProgramsNoAcl) {
  auto pbrAcls = [this]() {
    return getProgrammedState()->getAclsForTable(
        cfg::AclStage::INGRESS,
        cfg::switch_config_constants::DEFAULT_PBR_ACL_TABLE());
  };
  auto pbrEntry = [&]() {
    auto aclMap = pbrAcls();
    return aclMap
        ? aclMap->getEntryIf(makePbrAclEntryName(
              kPolicy(), ForwardingClass::CLASS_1, false /*temporary*/))
        : nullptr;
  };

  auto setup = [this]() {
    auto helper = ecmpHelper();
    auto ports = helper.ecmpPortDescs(5);

    // 1. Everything a working policy needs except a route bound to it.
    applyNewState([&](const std::shared_ptr<SwitchState>& in) {
      return helper.resolveNextHops(
          in, {ports[0], ports[1], ports[2], ports[3]});
    });
    addOrUpdateNamedNhgs(
        {{kDefaultNhg(), makeNamedNhgSet({ports[0], ports[1]})},
         {kClassNhg(), makeNamedNhgSet({ports[2], ports[3]})}});
    addClassBasedPolicy();
  };

  auto verify = [&]() {
    // 2. Nothing can match the policy, so the table stays empty -- checked by
    // count as well as by name, so an entry under an unexpected name still
    // fails.
    EXPECT_EQ(pbrEntry(), nullptr);
    auto aclMap = pbrAcls();
    EXPECT_EQ(aclMap ? aclMap->numEntries() : 0, 0);
  };

  auto setupPostWarmboot = [this]() { programPbrRoute(kDefaultNhg()); };

  auto verifyPostWarmboot = [&, this]() {
    // 3. The route makes the policy reachable, so the entry appears and
    // redirects.
    EXPECT_NE(pbrEntry(), nullptr);
    auto ports = ecmpHelper().ecmpPortDescs(5);
    verifyRedirectAndCounter(
        {ports[2].phyPortID(), ports[3].phyPortID()},
        {ports[0].phyPortID(), ports[1].phyPortID()},
        ports[4].phyPortID());
  };

  verifyAcrossWarmBoots(setup, verify, setupPostWarmboot, verifyPostWarmboot);
}

TEST_F(AgentPbrCountingAclTest, CountNonTeTrafficBelowPolicy) {
  auto setup = [this]() {
    auto helper = ecmpHelper();
    auto ports = helper.ecmpPortDescs(5);

    // 1. The ProgramPolicyAcl policy.
    applyNewState([&](const std::shared_ptr<SwitchState>& in) {
      return helper.resolveNextHops(
          in, {ports[0], ports[1], ports[2], ports[3]});
    });
    addOrUpdateNamedNhgs(
        {{kDefaultNhg(), makeNamedNhgSet({ports[0], ports[1]})},
         {kClassNhg(), makeNamedNhgSet({ports[2], ports[3]})}});
    addClassBasedPolicy();
    programPbrRoute(kDefaultNhg());

    // 2. Routes for the SRv6 and IPv4 probes.
    programPbrRoute(kDefaultNhg(), "fdad:ff00:7fff::");
    programPbrRoute(kDefaultNhg(), "fdad:ff00:1234::");
    utility::EcmpSetupTargetedPorts4 helperV4(getProgrammedState());
    applyNewState([&](const std::shared_ptr<SwitchState>& in) {
      return helperV4.resolveNextHops(in, {ports[0]});
    });
    auto wrapper = getSw()->getRouteUpdater();
    helperV4.programRoutes(
        &wrapper,
        {ports[0]},
        {RoutePrefixV4{folly::IPAddressV4("100.100.100.0"), 24}});
  };

  auto verify = [this]() {
    auto injectPort = ecmpHelper().ecmpPortDescs(5)[4].phyPortID();
    // 3. Each probe hits exactly one counter, the PBR rule first.
    verifyProbeCountedBy(
        kDscp,
        kPbrDstIp,
        makePbrCounterName(ForwardingClass::CLASS_1, kClassNhg()),
        injectPort);
    verifyProbeCountedBy(
        kNoMatchDscp, kSrv6DecapDstIp, kSrv6DecapCounter, injectPort);
    verifyProbeCountedBy(
        kNoMatchDscp, kSrv6TransitDstIp, kSrv6TransitCounter, injectPort);
    verifyProbeCountedBy(
        kNoMatchDscp, kPbrDstIp, kPlainIpv6Counter, injectPort);
    verifyProbeCountedBy(
        kNoMatchDscp, kPlainIpv4DstIp, kPlainIpv4Counter, injectPort);
  };

  verifyAcrossWarmBoots(setup, verify);
}

} // namespace facebook::fboss
