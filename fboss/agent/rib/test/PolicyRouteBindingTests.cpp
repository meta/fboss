/*
 *  Copyright (c) Meta Platforms, Inc. and affiliates.
 *  All rights reserved.
 *
 *  This source code is licensed under the BSD-style license found in the
 *  LICENSE file in the root directory of this source tree. An additional grant
 *  of patent rights can be found in the PATENTS file in the same directory.
 *
 */

#include <folly/ScopeGuard.h>
#include <gtest/gtest.h>

#include "fboss/agent/AddressUtil.h"
#include "fboss/agent/AgentFeatures.h"
#include "fboss/agent/FibHelpers.h"
#include "fboss/agent/SwitchIdScopeResolver.h"
#include "fboss/agent/rib/FibUpdateHelpers.h"
#include "fboss/agent/rib/NextHopIDManager.h"
#include "fboss/agent/rib/RoutingInformationBase.h"
#include "fboss/agent/state/FibInfo.h"
#include "fboss/agent/state/FibInfoMap.h"
#include "fboss/agent/state/Interface.h"
#include "fboss/agent/state/SwitchState.h"
#include "fboss/agent/test/TestUtils.h"

DECLARE_bool(enable_nexthop_id_manager);

namespace facebook::fboss {

namespace {
const RouterID kRid(0);
const std::string kMatcher{"id=0"};
// One name used for both a named NHG and a class-based policy.
const std::string kSharedName{"shared"};
const std::string kPolicyDefaultNhg{"policyDefaultNhg"};
const std::string kRedirectNhg{"redirectNhg"};

std::map<int64_t, cfg::SwitchInfo> getTestSwitchInfo() {
  std::map<int64_t, cfg::SwitchInfo> map;
  cfg::SwitchInfo info{};
  info.switchType() = cfg::SwitchType::NPU;
  info.asicType() = cfg::AsicType::ASIC_TYPE_FAKE;
  info.switchIndex() = 0;
  map.emplace(0, info);
  return map;
}

const SwitchIdScopeResolver* scopeResolver() {
  static const SwitchIdScopeResolver kSwitchIdScopeResolver(
      getTestSwitchInfo());
  return &kSwitchIdScopeResolver;
}

HwSwitchMatcher scope() {
  return HwSwitchMatcher{std::unordered_set<SwitchID>{SwitchID(0)}};
}
} // namespace

class PolicyRouteBindingTest : public ::testing::Test {
 protected:
  void SetUp() override {
    FLAGS_enable_nexthop_id_manager = true;
    rib_.ensureVrf(kRid);
    switchState_ = makeSwitchState();
    switchState_->publish();

    addNamedNhg(kSharedName, "fe80::10");
    addNamedNhg(kPolicyDefaultNhg, "fe80::20");

    ClassBasedPolicy policy;
    policy.name() = kSharedName;
    policy.defaultNexthopGroup() = kPolicyDefaultNhg;
    rib_.addOrUpdatePolicies(
        scopeResolver(), {policy}, ribToSwitchStateUpdate, &switchState_);
  }

  std::shared_ptr<SwitchState> makeSwitchState() const {
    auto switchState = std::make_shared<SwitchState>();
    auto intf = std::make_shared<Interface>(
        InterfaceID(1),
        std::optional<VlanID>(VlanID(1)),
        folly::StringPiece("intf1"),
        folly::MacAddress("00:00:00:00:00:01"),
        9000,
        false,
        false);
    auto intfs = std::make_shared<MultiSwitchInterfaceMap>();
    intfs->addNode(intf, scope());
    switchState->resetIntfs(intfs);
    auto fibsInfoMap = std::make_shared<MultiSwitchFibInfoMap>();
    fibsInfoMap->addNode(kMatcher, std::make_shared<FibInfo>());
    switchState->resetFibsInfoMap(fibsInfoMap);
    return switchState;
  }

  void addNamedNhg(const std::string& name, const std::string& nhip) {
    RouteNextHopSet nhops{
        makeResolvedNextHop(InterfaceID(1), nhip, UCMP_DEFAULT_WEIGHT)};
    rib_.addOrUpdateNamedNextHopGroups(
        scopeResolver(),
        {{name, nhops}},
        ribToSwitchStateUpdate,
        &switchState_,
        {{name, name + "_cnt"}});
  }

  void addRoute(
      const std::string& prefix,
      const NamedRouteDestination& namedDest) {
    auto network = folly::IPAddress::createNetwork(prefix);
    UnicastRoute route;
    route.dest()->ip() = facebook::network::toBinaryAddress(network.first);
    route.dest()->prefixLength() = network.second;
    route.namedRouteDestination() = namedDest;
    rib_.update(
        scopeResolver(),
        kRid,
        ClientID::BGPD,
        AdminDistance::EBGP,
        {route},
        {},
        false,
        "add named route",
        ribToSwitchStateUpdate,
        &switchState_);
  }

  int64_t publishedRedirectId(ForwardingClass fc) const {
    auto policy = switchState_->getClassBasedPolicies()->getNodeIf(kSharedName);
    CHECK(policy) << "policy not published";
    return *policy->getClass2NextHopGroup().at(fc).id();
  }

  int64_t publishedDefaultId() const {
    auto policy = switchState_->getClassBasedPolicies()->getNodeIf(kSharedName);
    CHECK(policy) << "policy not published";
    return *policy->getDefaultNextHopGroup().id();
  }

  int64_t normalizedId(const std::string& nhgName) const {
    auto id =
        rib_.getNextHopIDManagerCopy()->getNormalizedNextHopSetIDForPolicyNhg(
            nhgName);
    CHECK(id.has_value()) << "no normalized id for " << nhgName;
    return static_cast<int64_t>(*id);
  }

  bool routeBoundTo(const std::string& nhgName, const std::string& prefix) {
    auto manager = rib_.getNextHopIDManagerCopy();
    const auto& routes = manager->getRoutesForNamedNhg(nhgName);
    return routes.count({kRid, folly::IPAddress::createNetwork(prefix)}) == 1;
  }

  void addRouteVia(const std::string& prefix, const std::string& nhip) {
    auto network = folly::IPAddress::createNetwork(prefix);
    UnicastRoute route;
    route.dest()->ip() = facebook::network::toBinaryAddress(network.first);
    route.dest()->prefixLength() = network.second;
    route.nextHopAddrs()->push_back(
        facebook::network::toBinaryAddress(folly::IPAddress(nhip)));
    rib_.update(
        scopeResolver(),
        kRid,
        ClientID::BGPD,
        AdminDistance::EBGP,
        {route},
        {},
        false,
        "add route",
        ribToSwitchStateUpdate,
        &switchState_);
  }

  void addPolicy(const std::string& name, const std::string& defaultNhg) {
    ClassBasedPolicy policy;
    policy.name() = name;
    policy.defaultNexthopGroup() = defaultNhg;
    rib_.addOrUpdatePolicies(
        scopeResolver(), {policy}, ribToSwitchStateUpdate, &switchState_);
  }

  bool resolvesToPolicyDefaultNhg(const std::string& prefix) const {
    auto route = findRoute<folly::IPAddressV6>(
        kRid, folly::IPAddress::createNetwork(prefix), switchState_);
    CHECK(route) << "no route for " << prefix;
    return route->getForwardInfo().getResolvesToPolicyDefaultNhg();
  }

  RoutingInformationBase rib_;
  std::shared_ptr<SwitchState> switchState_;
};

class NamedNhgGroupCounterTest : public PolicyRouteBindingTest {
 protected:
  void SetUp() override {
    FLAGS_policy_based_routing = true;
    PolicyRouteBindingTest::SetUp();
    addRb("X1", "siteX", "fd00::11", "fe80::11", {"fe80::111"});
    addRb("X2", "siteX", "fd00::12", "fe80::12", {"fe80::121"});
    addRb("Z1", "siteZ", "fd00::21", "fe80::21", {"fe80::211"});
    addRb("Z2", "siteZ", "fd00::22", "fe80::22", {"fe80::221", "fe80::222"});
  }

  void addRb(
      const std::string& rb,
      const std::string& site,
      const std::string& loopback,
      const std::string& goldHop,
      const std::vector<std::string>& silverHops) {
    const auto gold = rb + "_gold";
    const auto silver = rb + "_silver";
    RouteNextHopSet silverNhops;
    for (const auto& hop : silverHops) {
      silverNhops.insert(
          makeResolvedNextHop(InterfaceID(1), hop, UCMP_DEFAULT_WEIGHT));
    }
    rib_.addOrUpdateNamedNextHopGroups(
        scopeResolver(),
        {{gold,
          {makeResolvedNextHop(InterfaceID(1), goldHop, UCMP_DEFAULT_WEIGHT)}},
         {silver, silverNhops}},
        ribToSwitchStateUpdate,
        &switchState_,
        {{gold, site + "_gold_cnt"}, {silver, site + "_silver_cnt"}});
    ClassBasedPolicy policy;
    policy.name() = rb;
    policy.defaultNexthopGroup() = gold;
    policy.class2NamedNextHopGroup()[ForwardingClass::CLASS_2] = silver;
    rib_.addOrUpdatePolicies(
        scopeResolver(), {policy}, ribToSwitchStateUpdate, &switchState_);
    NamedRouteDestination namedDest;
    namedDest.nextHopGroup() = gold;
    addRoute(loopback + "/128", namedDest);
  }

  void addBgpRoute(
      const std::string& prefix,
      const std::vector<std::string>& loopbacks) {
    auto network = folly::IPAddress::createNetwork(prefix);
    UnicastRoute route;
    route.dest()->ip() = facebook::network::toBinaryAddress(network.first);
    route.dest()->prefixLength() = network.second;
    for (const auto& loopback : loopbacks) {
      route.nextHopAddrs()->push_back(
          facebook::network::toBinaryAddress(folly::IPAddress(loopback)));
    }
    rib_.update(
        scopeResolver(),
        kRid,
        ClientID::BGPD,
        AdminDistance::EBGP,
        {route},
        {},
        false,
        "add bgp route",
        ribToSwitchStateUpdate,
        &switchState_);
  }

  void delRoute(const std::string& prefix) {
    auto network = folly::IPAddress::createNetwork(prefix);
    IpPrefix ipPrefix;
    ipPrefix.ip() = facebook::network::toBinaryAddress(network.first);
    ipPrefix.prefixLength() = network.second;
    rib_.update(
        scopeResolver(),
        kRid,
        ClientID::BGPD,
        AdminDistance::EBGP,
        std::vector<UnicastRoute>{},
        std::vector<IpPrefix>{ipPrefix},
        false,
        "delete route",
        ribToSwitchStateUpdate,
        &switchState_);
  }

  bool isIndexed(const std::string& prefix) const {
    const NextHopIDManager::RoutePrefixKey key{
        kRid, folly::IPAddress::createNetwork(prefix)};
    auto manager = rib_.getNextHopIDManagerCopy();
    for (const auto& [_group, routes] :
         manager->getNormalizedIdToDefaultNamedNhgRoutes()) {
      if (routes.contains(key)) {
        return true;
      }
    }
    return false;
  }

  NextHopSetID group(const std::string& prefix) const {
    auto route = findRoute<folly::IPAddressV6>(
        kRid, folly::IPAddress::createNetwork(prefix), switchState_);
    CHECK(route) << "no route for " << prefix;
    return *route->getForwardInfo().getNormalizedResolvedNextHopSetID();
  }

  gflags::FlagSaver flagSaver_;
};

TEST_F(PolicyRouteBindingTest, nextHopGroupVariantBindsToNamedNhg) {
  NamedRouteDestination namedDest;
  namedDest.nextHopGroup() = kSharedName;
  addRoute("2001:db8:1::/64", namedDest);

  EXPECT_TRUE(routeBoundTo(kSharedName, "2001:db8:1::/64"));
  EXPECT_FALSE(routeBoundTo(kPolicyDefaultNhg, "2001:db8:1::/64"));
}

TEST_F(PolicyRouteBindingTest, policyNameVariantBindsToPolicyDefault) {
  NamedRouteDestination namedDest;
  namedDest.policyName() = kSharedName;
  addRoute("2001:db8:2::/64", namedDest);

  EXPECT_TRUE(routeBoundTo(kPolicyDefaultNhg, "2001:db8:2::/64"));
  EXPECT_FALSE(routeBoundTo(kSharedName, "2001:db8:2::/64"));
}

TEST_F(PolicyRouteBindingTest, unknownPolicyNameThrows) {
  NamedRouteDestination namedDest;
  namedDest.policyName() = "noSuchPolicy";
  EXPECT_THROW(addRoute("2001:db8:3::/64", namedDest), FbossError);
}

// addOrUpdatePolicies runs on the RIB event base thread; a throw there must
// reach the caller instead of escaping the loop and terminating the process.
TEST(PolicyRouteBindingNoIdManagerTest, addPolicyWithoutIdManagerThrows) {
  auto prevEnableNextHopIdManager = FLAGS_enable_nexthop_id_manager;
  FLAGS_enable_nexthop_id_manager = false;
  SCOPE_EXIT {
    FLAGS_enable_nexthop_id_manager = prevEnableNextHopIdManager;
  };
  RoutingInformationBase rib;
  rib.ensureVrf(kRid);
  auto switchState = std::make_shared<SwitchState>();

  ClassBasedPolicy policy;
  policy.name() = kSharedName;
  policy.defaultNexthopGroup() = kPolicyDefaultNhg;
  EXPECT_THROW(
      rib.addOrUpdatePolicies(
          scopeResolver(), {policy}, ribToSwitchStateUpdate, &switchState),
      FbossError);
}

TEST_F(PolicyRouteBindingTest, redirectNhgMemberChangeRepublishesPolicy) {
  addNamedNhg(kRedirectNhg, "fe80::30");

  ClassBasedPolicy policy;
  policy.name() = kSharedName;
  policy.defaultNexthopGroup() = kPolicyDefaultNhg;
  policy.class2NamedNextHopGroup()[ForwardingClass::CLASS_1] = kRedirectNhg;
  rib_.addOrUpdatePolicies(
      scopeResolver(), {policy}, ribToSwitchStateUpdate, &switchState_);

  const auto idBefore = publishedRedirectId(ForwardingClass::CLASS_1);
  EXPECT_EQ(idBefore, normalizedId(kRedirectNhg));

  // Members change: a new member set is a new normalized id.
  addNamedNhg(kRedirectNhg, "fe80::31");

  const auto idAfter = publishedRedirectId(ForwardingClass::CLASS_1);
  EXPECT_NE(idAfter, idBefore);
  EXPECT_EQ(idAfter, normalizedId(kRedirectNhg));
  // The match qualifier is untouched.
  EXPECT_EQ(publishedDefaultId(), normalizedId(kPolicyDefaultNhg));
}

TEST_F(PolicyRouteBindingTest, removePoliciesValidatesNames) {
  EXPECT_THROW(
      rib_.removePolicies(
          scopeResolver(), {""}, ribToSwitchStateUpdate, &switchState_),
      FbossError);
  EXPECT_NE(rib_.getNextHopIDManagerCopy()->getPolicy(kSharedName), nullptr);

  auto stateBefore = switchState_;
  rib_.removePolicies(
      scopeResolver(), {}, ribToSwitchStateUpdate, &switchState_);
  EXPECT_EQ(switchState_, stateBefore);
  EXPECT_NE(rib_.getNextHopIDManagerCopy()->getPolicy(kSharedName), nullptr);
}

TEST_F(PolicyRouteBindingTest, addPoliciesRejectsBatchBeforeStoringAny) {
  ClassBasedPolicy good;
  good.name() = "goodPolicy";
  good.defaultNexthopGroup() = kPolicyDefaultNhg;

  // Second policy names no NHG for its traffic class, which addOrUpdatePolicy
  // throws on. Pre-validation must reject the batch before the first is stored.
  ClassBasedPolicy bad;
  bad.name() = "badPolicy";
  bad.defaultNexthopGroup() = kPolicyDefaultNhg;
  bad.class2NamedNextHopGroup()[ForwardingClass::CLASS_1] = "";

  EXPECT_THROW(
      rib_.addOrUpdatePolicies(
          scopeResolver(), {good, bad}, ribToSwitchStateUpdate, &switchState_),
      FbossError);

  auto manager = rib_.getNextHopIDManagerCopy();
  EXPECT_EQ(manager->getPolicy("goodPolicy"), nullptr);
  EXPECT_EQ(manager->getPolicy("badPolicy"), nullptr);
}

TEST_F(PolicyRouteBindingTest, addPoliciesRejectsNonExistentRedirectNhg) {
  ClassBasedPolicy policy;
  policy.name() = "newPolicy";
  policy.defaultNexthopGroup() = kPolicyDefaultNhg;
  policy.class2NamedNextHopGroup()[ForwardingClass::CLASS_1] = "noSuchNhg";

  auto stateBefore = switchState_;
  EXPECT_THROW(
      rib_.addOrUpdatePolicies(
          scopeResolver(), {policy}, ribToSwitchStateUpdate, &switchState_),
      FbossError);
  EXPECT_EQ(rib_.getNextHopIDManagerCopy()->getPolicy("newPolicy"), nullptr);
  EXPECT_EQ(switchState_, stateBefore);
}

TEST_F(PolicyRouteBindingTest, addPoliciesRejectsNonExistentDefaultNhg) {
  ClassBasedPolicy policy;
  policy.name() = "newPolicy";
  policy.defaultNexthopGroup() = "noSuchNhg";

  auto stateBefore = switchState_;
  EXPECT_THROW(
      rib_.addOrUpdatePolicies(
          scopeResolver(), {policy}, ribToSwitchStateUpdate, &switchState_),
      FbossError);
  EXPECT_EQ(rib_.getNextHopIDManagerCopy()->getPolicy("newPolicy"), nullptr);
  EXPECT_EQ(switchState_, stateBefore);
}

TEST_F(PolicyRouteBindingTest, routeToPolicyDefaultNhgIsFlagged) {
  NamedRouteDestination namedDest;
  namedDest.nextHopGroup() = kPolicyDefaultNhg;
  addRoute("2001:db8:4::/64", namedDest);
  addRouteVia("2001:db8:5::/64", "2001:db8:4::1");

  EXPECT_TRUE(resolvesToPolicyDefaultNhg("2001:db8:4::/64"));
  EXPECT_TRUE(resolvesToPolicyDefaultNhg("2001:db8:5::/64"));
}

TEST_F(PolicyRouteBindingTest, routeSharingDefaultNhgMembersIsNotFlagged) {
  addNamedNhg("twinNhg", "fe80::20");
  NamedRouteDestination defaultDest;
  defaultDest.nextHopGroup() = kPolicyDefaultNhg;
  addRoute("2001:db8:c::/64", defaultDest);
  NamedRouteDestination twinDest;
  twinDest.nextHopGroup() = "twinNhg";
  addRoute("2001:db8:d::/64", twinDest);

  EXPECT_TRUE(resolvesToPolicyDefaultNhg("2001:db8:c::/64"));
  EXPECT_FALSE(resolvesToPolicyDefaultNhg("2001:db8:d::/64"));
}

TEST_F(PolicyRouteBindingTest, routeToNonDefaultNhgIsNotFlagged) {
  NamedRouteDestination namedDest;
  namedDest.nextHopGroup() = kSharedName;
  addRoute("2001:db8:6::/64", namedDest);
  addRouteVia("2001:db8:7::/64", "2001:db8:6::1");

  EXPECT_FALSE(resolvesToPolicyDefaultNhg("2001:db8:6::/64"));
  EXPECT_FALSE(resolvesToPolicyDefaultNhg("2001:db8:7::/64"));
}

TEST_F(PolicyRouteBindingTest, policyAddedAfterRouteFlagsRoute) {
  NamedRouteDestination namedDest;
  namedDest.nextHopGroup() = kSharedName;
  addRoute("2001:db8:8::/64", namedDest);
  addRouteVia("2001:db8:9::/64", "2001:db8:8::1");
  ASSERT_FALSE(resolvesToPolicyDefaultNhg("2001:db8:8::/64"));

  addPolicy("latePolicy", kSharedName);
  EXPECT_TRUE(resolvesToPolicyDefaultNhg("2001:db8:8::/64"));
  EXPECT_TRUE(resolvesToPolicyDefaultNhg("2001:db8:9::/64"));

  rib_.removePolicies(
      scopeResolver(), {"latePolicy"}, ribToSwitchStateUpdate, &switchState_);
  EXPECT_FALSE(resolvesToPolicyDefaultNhg("2001:db8:8::/64"));
  EXPECT_FALSE(resolvesToPolicyDefaultNhg("2001:db8:9::/64"));
}

TEST_F(PolicyRouteBindingTest, policyDefaultChangeMovesFlag) {
  NamedRouteDestination oldDefault;
  oldDefault.nextHopGroup() = kPolicyDefaultNhg;
  addRoute("2001:db8:a::/64", oldDefault);
  NamedRouteDestination newDefault;
  newDefault.nextHopGroup() = kSharedName;
  addRoute("2001:db8:b::/64", newDefault);
  ASSERT_TRUE(resolvesToPolicyDefaultNhg("2001:db8:a::/64"));
  ASSERT_FALSE(resolvesToPolicyDefaultNhg("2001:db8:b::/64"));

  addPolicy(kSharedName, kSharedName);

  EXPECT_FALSE(resolvesToPolicyDefaultNhg("2001:db8:a::/64"));
  EXPECT_TRUE(resolvesToPolicyDefaultNhg("2001:db8:b::/64"));
}

TEST_F(
    PolicyRouteBindingTest,
    sharedDefaultNhgKeepsFlagUntilLastPolicyRemoved) {
  NamedRouteDestination namedDest;
  namedDest.nextHopGroup() = kPolicyDefaultNhg;
  addRoute("2001:db8:e::/64", namedDest);
  addPolicy("secondPolicy", kPolicyDefaultNhg);

  rib_.removePolicies(
      scopeResolver(), {"secondPolicy"}, ribToSwitchStateUpdate, &switchState_);
  EXPECT_TRUE(resolvesToPolicyDefaultNhg("2001:db8:e::/64"));

  rib_.removePolicies(
      scopeResolver(), {kSharedName}, ribToSwitchStateUpdate, &switchState_);
  EXPECT_FALSE(resolvesToPolicyDefaultNhg("2001:db8:e::/64"));
}

TEST_F(NamedNhgGroupCounterTest, groupCountersFollowTheSitesBehindIt) {
  addBgpRoute("2001::/64", {"fd00::11", "fd00::12"});
  addBgpRoute("3001::/64", {"fd00::11", "fd00::12", "fd00::21", "fd00::22"});
  auto manager = rib_.getNextHopIDManagerCopy();

  // 1. A prefix behind site X only credits site X.
  const std::set<std::string> siteXNhgs{"X1_gold", "X2_gold"};
  EXPECT_EQ(
      manager->getDefaultNamedNhgsForGroup(group("2001::/64")), siteXNhgs);
  const std::map<std::string, uint64_t> siteXWeights{{"siteX_silver_cnt", 2}};
  EXPECT_EQ(
      manager->getCounterWeightsForGroup(
          group("2001::/64"), ForwardingClass::CLASS_2),
      siteXWeights);

  // 2. A prefix behind both sites splits by weight; Z2 has 2 Silver next hops.
  const std::map<std::string, uint64_t> bothWeights{
      {"siteX_silver_cnt", 2}, {"siteZ_silver_cnt", 3}};
  EXPECT_EQ(
      manager->getCounterWeightsForGroup(
          group("3001::/64"), ForwardingClass::CLASS_2),
      bothWeights);
}

TEST_F(NamedNhgGroupCounterTest, groupsFollowRouteChangesAndWarmBoot) {
  addBgpRoute("2001::/64", {"fd00::11", "fd00::12"});
  addBgpRoute("3001::/64", {"fd00::12", "fd00::22"});

  // 1. Re-announcing a prefix via other RBs moves it to their group.
  const auto siteXGroup = group("2001::/64");
  addBgpRoute("2001::/64", {"fd00::11", "fd00::21"});
  auto manager = rib_.getNextHopIDManagerCopy();
  EXPECT_EQ(manager->getDefaultNamedNhgsForGroup(siteXGroup), std::nullopt);
  const std::set<std::string> movedNhgs{"X1_gold", "Z1_gold"};
  EXPECT_EQ(
      manager->getDefaultNamedNhgsForGroup(group("2001::/64")), movedNhgs);

  // 2. Warm boot rebuilds the same groups from switch state.
  NextHopIDManager rebooted;
  rebooted.reconstructFromSwitchStateMaps(
      switchState_->getFibsInfoMap(), nullptr, nullptr, nullptr);
  EXPECT_EQ(
      rebooted.getNormalizedIdToDefaultNamedNhgRoutes(),
      manager->getNormalizedIdToDefaultNamedNhgRoutes());

  // 3. A prefix whose loopbacks are all withdrawn leaves the index.
  ASSERT_TRUE(isIndexed("2001::/64"));
  delRoute("fd00::11/128");
  delRoute("fd00::21/128");
  EXPECT_FALSE(isIndexed("2001::/64"));

  // 4. A deleted prefix leaves the index.
  ASSERT_TRUE(isIndexed("3001::/64"));
  delRoute("3001::/64");
  EXPECT_FALSE(isIndexed("3001::/64"));
}

} // namespace facebook::fboss
