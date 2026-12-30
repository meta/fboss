/*
 *  Copyright (c) 2004-present, Facebook, Inc.
 *  All rights reserved.
 *
 *  This source code is licensed under the BSD-style license found in the
 *  LICENSE file in the root directory of this source tree. An additional grant
 *  of patent rights can be found in the PATENTS file in the same directory.
 *
 */

#include <gtest/gtest.h>

#include "fboss/agent/AddressUtil.h"
#include "fboss/agent/AgentFeatures.h"
#include "fboss/agent/FibHelpers.h"
#include "fboss/agent/LookupClassRouteUpdater.h"
#include "fboss/agent/NeighborUpdater.h"
#include "fboss/agent/SwSwitchRouteUpdateWrapper.h"
#include "fboss/agent/ThriftHandler.h"
#include "fboss/agent/state/FibInfo.h"
#include "fboss/agent/state/FibInfoMap.h"
#include "fboss/agent/state/LabelForwardingEntry.h"
#include "fboss/agent/state/NextHopIdMaps.h"
#include "fboss/agent/state/RouteNextHopEntry.h"
#include "fboss/agent/state/StateUtils.h"
#include "fboss/agent/state/SwitchSettings.h"
#include "fboss/agent/state/SwitchState.h"
#include "fboss/agent/test/LabelForwardingUtils.h"

#include "fboss/agent/test/HwTestHandle.h"
#include "fboss/agent/test/TestUtils.h"

#include <folly/IPAddress.h>
#include <folly/IPAddressV4.h>
#include <folly/IPAddressV6.h>

DECLARE_bool(enable_nexthop_id_manager);
DECLARE_bool(resolve_nexthops_from_id);
DECLARE_bool(mpls_rib);

using folly::IPAddressV4;
using folly::IPAddressV6;

namespace facebook::fboss {

namespace {
HwSwitchMatcher scope() {
  return HwSwitchMatcher{std::unordered_set<SwitchID>{SwitchID(0)}};
}
} // namespace

template <typename AddrType, bool ResolveFromId = false>
struct FibHelperTestParams {
  using AddrT = AddrType;
  static constexpr bool resolveFromId = ResolveFromId;
};

template <typename Params>
class FibHelperTest : public ::testing::Test {
 public:
  using Func = std::function<void()>;
  using StateUpdateFn = SwSwitch::StateUpdateFn;
  using AddrT = typename Params::AddrT;
  static constexpr bool hasStandAloneRib = true;
  static constexpr bool resolveFromId = Params::resolveFromId;

  void SetUp() override {
    FLAGS_enable_nexthop_id_manager = true;
    FLAGS_resolve_nexthops_from_id = resolveFromId;
    if (!resolveFromId) {
      FLAGS_drop_inline_nexthops_with_id = false;
    }
    initSwitch();
  }

  void initSwitch() {
    auto config = testConfigA();
    handle_ = createTestHandle(&config);
    sw_ = handle_->getSw();

    programRoute(kPrefix1());
  }

  // Runs `program`, then checks every FIB route against the same route on a
  // switch that keeps inline nexthops. With drop_inline_nexthops_with_id on
  // that reference switch replaces sw_, so this must be the last step.
  template <typename Program, typename Check>
  void checkAgainstInlineFib(Program program, Check check) {
    auto programFib = [&] {
      program();
      return getFib(getFibInfo()->getFibContainerIf(kRid()));
    };
    auto fib = programFib();
    auto state = sw_->getState();
    auto inlineFib = fib;
    if (FLAGS_drop_inline_nexthops_with_id) {
      handle_.reset();
      gflags::FlagSaver flagSaver;
      FLAGS_drop_inline_nexthops_with_id = false;
      initSwitch();
      inlineFib = programFib();
      handle_.reset();
      sw_ = nullptr;
    }
    ASSERT_EQ(fib->size(), inlineFib->size());
    for (const auto& [_, route] : std::as_const(*fib)) {
      SCOPED_TRACE(route->prefix().str());
      auto inlineRoute = inlineFib->exactMatch(route->prefix());
      ASSERT_NE(inlineRoute, nullptr);
      const auto& inlineFwd = inlineRoute->getForwardInfo();
      ASSERT_EQ(route->getForwardInfo().getAction(), inlineFwd.getAction());
      if (inlineFwd.getAction() == RouteForwardAction::NEXTHOPS) {
        ASSERT_FALSE(inlineFwd.getNextHopSet().empty());
      }
      check(state, route, inlineRoute);
    }
  }

  void programRoute(const folly::CIDRNetwork& prefix) {
    auto routeUpdater = sw_->getRouteUpdater();
    RouteNextHopSet nexthops{
        UnresolvedNextHop(kIpAddressA(), UCMP_DEFAULT_WEIGHT)};
    routeUpdater.addRoute(
        kRid(),
        prefix.first,
        prefix.second,
        kClientID(),
        RouteNextHopEntry(nexthops, AdminDistance::MAX_ADMIN_DISTANCE));
    routeUpdater.program();
  }

  void programRouteWithNexthops(
      const folly::CIDRNetwork& prefix,
      const std::vector<std::string>& nexthopStrs) {
    auto routeUpdater = sw_->getRouteUpdater();
    RouteNextHopSet nexthops;
    for (const auto& nexthopStr : nexthopStrs) {
      nexthops.emplace(
          UnresolvedNextHop(folly::IPAddress(nexthopStr), ECMP_WEIGHT));
    }
    routeUpdater.addRoute(
        kRid(),
        prefix.first,
        prefix.second,
        kClientID(),
        RouteNextHopEntry(nexthops, AdminDistance::EBGP));
    routeUpdater.program();
  }

  std::shared_ptr<FibInfo> getFibInfo() {
    auto state = sw_->getState();
    return state->getFibsInfoMap()->getFibInfo(scope());
  }

  void updateState(folly::StringPiece name, StateUpdateFn func) {
    sw_->updateStateBlocking(name, func);
  }

  VlanID kVlan() const {
    return VlanID(1);
  }

  PortID kPortID() const {
    return PortID(1);
  }

  ClientID kClientID() const {
    return ClientID(1);
  }

  RouterID kRid() const {
    return RouterID{0};
  }

  InterfaceID kInterfaceID() const {
    return InterfaceID(1);
  }

  MacAddress kMacAddressA() const {
    return MacAddress("01:02:03:04:05:06");
  }

  AddrT kIpAddressA() {
    if constexpr (std::is_same_v<AddrT, folly::IPAddressV4>) {
      return IPAddressV4("10.0.0.2");
    } else {
      return IPAddressV6("2401:db00:2110:3001::0002");
    }
  }

  AddrT kIpAddressB() {
    if constexpr (std::is_same_v<AddrT, folly::IPAddressV4>) {
      return IPAddressV4("10.0.0.3");
    } else {
      return IPAddressV6("2401:db00:2110:3001::0003");
    }
  }

  folly::CIDRNetwork kPrefix1() const {
    if constexpr (std::is_same_v<AddrT, folly::IPAddressV4>) {
      return {folly::IPAddressV4{"10.1.4.0"}, 24};
    } else {
      return {folly::IPAddressV6{"2803:6080:d038:3066::"}, 64};
    }
  }
  AddrT kInSubnetIp() const {
    if constexpr (std::is_same_v<AddrT, folly::IPAddressV4>) {
      return folly::IPAddressV4{"10.1.4.1"};
    } else {
      return folly::IPAddressV6{"2803:6080:d038:3066::1"};
    }
  }
  AddrT kNotInSubnetIp() const {
    if constexpr (std::is_same_v<AddrT, folly::IPAddressV4>) {
      return folly::IPAddressV4{"10.1.5.1"};
    } else {
      return folly::IPAddressV6{"2803:6080:d038:4066::1"};
    }
  }

  folly::CIDRNetwork kPrefix2() const {
    if constexpr (std::is_same_v<AddrT, folly::IPAddressV4>) {
      return {folly::IPAddressV4{"11.1.4.0"}, 24};
    } else {
      return {folly::IPAddressV6{"2803:6080:d038:3067::"}, 64};
    }
  }

  std::shared_ptr<ForwardingInformationBase<AddrT>> getFib(
      const std::shared_ptr<ForwardingInformationBaseContainer>& fibContainer) {
    if constexpr (std::is_same_v<AddrT, folly::IPAddressV4>) {
      return fibContainer->getFibV4();
    } else {
      return fibContainer->getFibV6();
    }
  }

 protected:
  gflags::FlagSaver flagSaver_;
  std::unique_ptr<HwTestHandle> handle_;
  SwSwitch* sw_;
};

using FibHelperTestTypes = ::testing::Types<
    FibHelperTestParams<folly::IPAddressV4, false>,
    FibHelperTestParams<folly::IPAddressV4, true>,
    FibHelperTestParams<folly::IPAddressV6, false>,
    FibHelperTestParams<folly::IPAddressV6, true>>;

TYPED_TEST_CASE(FibHelperTest, FibHelperTestTypes);

TYPED_TEST(FibHelperTest, findRoute) {
  auto route = findRoute<typename TestFixture::AddrT>(
      this->kRid(), this->kPrefix1(), this->sw_->getState());
  EXPECT_NE(route, nullptr);

  route = findRoute<typename TestFixture::AddrT>(
      this->kRid(), this->kPrefix2(), this->sw_->getState());
  EXPECT_EQ(route, nullptr);
}

TYPED_TEST(FibHelperTest, findLongestMatchRoute) {
  auto route = findRoute<typename TestFixture::AddrT>(
      this->kRid(), this->kPrefix1(), this->sw_->getState());
  EXPECT_NE(route, nullptr);
  auto route2 = findLongestMatchRoute<typename TestFixture::AddrT>(
      this->sw_->getRib(),
      this->kRid(),
      this->kInSubnetIp(),
      this->sw_->getState());

  EXPECT_EQ(route, route2);

  auto route3 = findLongestMatchRoute<typename TestFixture::AddrT>(
      this->sw_->getRib(),
      this->kRid(),
      this->kNotInSubnetIp(),
      this->sw_->getState());
  EXPECT_NE(route2, route3);
}

TYPED_TEST(FibHelperTest, forAllRoutes) {
  int count = 0;
  auto countRoutes = [&count](RouterID rid, auto& route) { ++count; };
  forAllRoutes(this->sw_->getState(), countRoutes);
  auto prevCount = count;
  // Program prefix1 again, should not change the count
  this->programRoute(this->kPrefix1());
  count = 0;
  forAllRoutes(this->sw_->getState(), countRoutes);
  EXPECT_EQ(count, prevCount);
  // Add one more route, now count should increment
  this->programRoute(this->kPrefix2());
  count = 0;
  forAllRoutes(this->sw_->getState(), countRoutes);
  EXPECT_EQ(count, prevCount + 1);
}

TYPED_TEST(FibHelperTest, getNexthopsResolvesRouteIds) {
  // Route with two nexthops
  this->programRouteWithNexthops(
      this->kPrefix2(), {this->kIpAddressA().str(), this->kIpAddressB().str()});

  auto state = this->sw_->getState();
  auto fibInfo = this->getFibInfo();
  ASSERT_NE(fibInfo, nullptr);

  auto fibContainer = fibInfo->getFibContainerIf(this->kRid());
  ASSERT_NE(fibContainer, nullptr);

  // Verify routes can be resolved using getNextHops
  auto fib = this->getFib(fibContainer);
  for (const auto& [_, route] : std::as_const(*fib)) {
    const auto& fwdInfo = route->getForwardInfo();
    auto resolvedSetId = fwdInfo.getResolvedNextHopSetID();
    const auto& expectedNextHopSet = getNextHops(state, fwdInfo);

    // Skip routes without nexthops (TO_CPU/DROP actions)
    if (expectedNextHopSet.empty()) {
      continue;
    }

    ASSERT_TRUE(resolvedSetId.has_value())
        << "Route should have resolvedNextHopSetID";

    // Use the FibHelper getNextHops function to resolve the ID
    auto resolvedNextHops =
        getNextHops(state, static_cast<NextHopSetId>(*resolvedSetId));

    // Sort for comparison
    std::sort(resolvedNextHops.begin(), resolvedNextHops.end());
    std::vector<NextHop> expectedNextHops(
        expectedNextHopSet.begin(), expectedNextHopSet.end());

    EXPECT_EQ(resolvedNextHops, expectedNextHops)
        << "NextHops mismatch for route " << route->prefix().str();
  }
}

TYPED_TEST(FibHelperTest, getNexthopsInvalidIdThrows) {
  auto state = this->sw_->getState();

  // Try to resolve a non-existent NextHopSetId
  NextHopSetId invalidId = 999999;
  EXPECT_THROW(getNextHops(state, invalidId), FbossError);
}

TYPED_TEST(FibHelperTest, getNextHopsFromEntry) {
  this->checkAgainstInlineFib(
      [&] {
        this->programRouteWithNexthops(
            this->kPrefix2(),
            {this->kIpAddressA().str(), this->kIpAddressB().str()});
      },
      [](const auto& state, const auto& route, const auto& inlineRoute) {
        EXPECT_EQ(
            getNextHops(state, route->getForwardInfo()),
            inlineRoute->getForwardInfo().getNextHopSet());
      });
}

TYPED_TEST(FibHelperTest, getClientNextHopsFromState) {
  this->checkAgainstInlineFib(
      [&] {
        this->programRouteWithNexthops(
            this->kPrefix2(),
            {this->kIpAddressA().str(), this->kIpAddressB().str()});
      },
      [](const auto& state, const auto& route, const auto& inlineRoute) {
        ASSERT_EQ(
            route->getEntryForClients().size(),
            inlineRoute->getEntryForClients().size());
        for (const auto& [clientId, entry] :
             std::as_const(route->getEntryForClients())) {
          auto inlineEntry = inlineRoute->getEntryForClient(clientId);
          ASSERT_NE(inlineEntry, nullptr);
          EXPECT_EQ(
              getClientNextHops(state, *entry), inlineEntry->getNextHopSet());
        }
      });
}

TYPED_TEST(FibHelperTest, getClientNextHopsEmptyForDropEntry) {
  // DROP per-client entry has empty nexthops and no ID.
  auto routeUpdater = this->sw_->getRouteUpdater();
  routeUpdater.addRoute(
      this->kRid(),
      this->kPrefix2().first,
      this->kPrefix2().second,
      this->kClientID(),
      RouteNextHopEntry(RouteForwardAction::DROP, AdminDistance::EBGP));
  routeUpdater.program();

  auto state = this->sw_->getState();
  auto fibContainer = this->getFibInfo()->getFibContainerIf(this->kRid());
  ASSERT_NE(fibContainer, nullptr);
  auto fib = this->getFib(fibContainer);

  bool sawDropEntry = false;
  for (const auto& [_, route] : std::as_const(*fib)) {
    for (const auto& [_clientId, entry] :
         std::as_const(route->getEntryForClients())) {
      if (entry->getAction() != RouteForwardAction::DROP) {
        continue;
      }
      sawDropEntry = true;
      // DROP entries carry no nexthops: no clientNextHopSetID when resolving
      // from ID, empty inline otherwise.
      if (FLAGS_resolve_nexthops_from_id) {
        EXPECT_FALSE(entry->getClientNextHopSetID().has_value());
      } else {
        EXPECT_TRUE(entry->getNextHopSet().empty());
      }
      EXPECT_TRUE(getClientNextHops(state, *entry).empty());
    }
  }
  EXPECT_TRUE(sawDropEntry)
      << "test inspected no DROP/empty-nexthops per-client entry";
}

TYPED_TEST(FibHelperTest, getNonOverrideNormalizedNextHopsFromEntry) {
  this->checkAgainstInlineFib(
      [&] {
        this->programRouteWithNexthops(
            this->kPrefix2(),
            {this->kIpAddressA().str(), this->kIpAddressB().str()});
      },
      [](const auto& state, const auto& route, const auto& inlineRoute) {
        const auto& inlineFwd = inlineRoute->getForwardInfo();
        if (inlineFwd.getNextHopSet().empty()) {
          return;
        }
        EXPECT_EQ(
            getNonOverrideNormalizedNextHops(state, route->getForwardInfo()),
            inlineFwd.nonOverrideNormalizedNextHops());
      });
}

TYPED_TEST(FibHelperTest, getNewStateWithOldFibInfoPreservesOldFibs) {
  using AddrT = typename TestFixture::AddrT;
  // Program routes into oldState
  this->programRouteWithNexthops(
      this->kPrefix2(), {this->kIpAddressA().str(), this->kIpAddressB().str()});
  auto oldState = this->sw_->getState();

  // Program a different route into newState
  this->programRoute(this->kPrefix2());
  auto newState = this->sw_->getState();

  auto result = getNewStateWithOldFibInfo(oldState, newState);

  // Every route in the result's FIB should be present in the old state's FIB
  // with matching nexthops
  auto resultFibContainer =
      result->getFibsInfoMap()->getFibInfo(scope())->getFibContainerIf(
          this->kRid());
  ASSERT_NE(resultFibContainer, nullptr);
  auto resultFib = this->getFib(resultFibContainer);
  for (const auto& [_, resultRoute] : std::as_const(*resultFib)) {
    auto oldRoute = findRoute<AddrT>(
        this->kRid(), resultRoute->prefix().toCidrNetwork(), oldState);
    ASSERT_NE(oldRoute, nullptr) << "Route " << resultRoute->prefix().str()
                                 << " in result but not in oldState";
    EXPECT_EQ(
        getNextHops(result, resultRoute->getForwardInfo()),
        getNextHops(oldState, oldRoute->getForwardInfo()))
        << "Nexthops mismatch for route " << resultRoute->prefix().str();
  }
}

TYPED_TEST(FibHelperTest, getNewStateWithOldFibInfoEmptyOldState) {
  // Create an empty old state (simulates warmboot/rollback)
  auto emptyOldState = std::make_shared<SwitchState>();
  auto newState = this->sw_->getState();

  auto result = getNewStateWithOldFibInfo(emptyOldState, newState);

  // Result should have empty FIBs but matching structure
  auto resultFibsInfoMap = result->getFibsInfoMap();
  ASSERT_NE(resultFibsInfoMap, nullptr);
  auto resultFibInfo = resultFibsInfoMap->getFibInfo(scope());
  ASSERT_NE(resultFibInfo, nullptr);
  auto resultFibContainer = resultFibInfo->getFibContainerIf(this->kRid());
  ASSERT_NE(resultFibContainer, nullptr);
  auto resultFib = this->getFib(resultFibContainer);
  EXPECT_EQ(resultFib->size(), 0);
}

TYPED_TEST(FibHelperTest, getNewStateWithOldFibInfoPreservesIdMaps) {
  this->programRouteWithNexthops(
      this->kPrefix2(), {this->kIpAddressA().str(), this->kIpAddressB().str()});
  auto oldState = this->sw_->getState();

  // Modify existing route and add a new route with different nexthops
  // in new state, so newState has different/additional ID map entries
  this->programRoute(this->kPrefix2());
  this->programRouteWithNexthops(
      this->kPrefix1(), {this->kIpAddressA().str(), this->kIpAddressB().str()});
  auto newState = this->sw_->getState();

  auto result = getNewStateWithOldFibInfo(oldState, newState);

  // ID maps should come from old state — compare every entry
  auto oldFibInfo = oldState->getFibsInfoMap()->getFibInfo(scope());
  auto resultFibInfo = result->getFibsInfoMap()->getFibInfo(scope());

  // Compare idToNextHopIdSetMap
  auto oldIdToSetMap = oldFibInfo->getIdToNextHopIdSetMap();
  auto resultIdToSetMap = resultFibInfo->getIdToNextHopIdSetMap();
  ASSERT_NE(resultIdToSetMap, nullptr);
  EXPECT_EQ(resultIdToSetMap->size(), oldIdToSetMap->size());
  for (const auto& [setId, resultSetNode] : std::as_const(*resultIdToSetMap)) {
    auto oldSetNode = oldIdToSetMap->getNextHopIdSetIf(setId);
    ASSERT_NE(oldSetNode, nullptr)
        << "NextHopSetId " << setId << " in result but not in oldState";
    std::set<NextHopId> oldNhIds, resultNhIds;
    for (const auto& elem : std::as_const(*oldSetNode)) {
      oldNhIds.insert((*elem).toThrift());
    }
    for (const auto& elem : std::as_const(*resultSetNode)) {
      resultNhIds.insert((*elem).toThrift());
    }
    EXPECT_EQ(resultNhIds, oldNhIds)
        << "NextHopId set mismatch for NextHopSetId " << setId;
  }

  // Compare idToNextHopMap
  auto oldIdToNhMap = oldFibInfo->getIdToNextHopMap();
  auto resultIdToNhMap = resultFibInfo->getIdToNextHopMap();
  ASSERT_NE(resultIdToNhMap, nullptr);
  EXPECT_EQ(resultIdToNhMap->size(), oldIdToNhMap->size());
  for (const auto& [nhId, resultNhNode] : std::as_const(*resultIdToNhMap)) {
    auto oldNhNode = oldIdToNhMap->getNextHopIf(nhId);
    ASSERT_NE(oldNhNode, nullptr)
        << "NextHopId " << nhId << " in result but not in oldState";
    EXPECT_EQ(resultNhNode->toThrift(), oldNhNode->toThrift())
        << "NextHop mismatch for NextHopId " << nhId;
  }
}

TYPED_TEST(FibHelperTest, populateIdMapsForRouteCopiesIds) {
  // Program a route with two nexthops to get ID maps populated
  this->programRouteWithNexthops(
      this->kPrefix2(), {this->kIpAddressA().str(), this->kIpAddressB().str()});
  auto sourceState = this->sw_->getState();

  // Create empty mutable maps (simulating what ERM's initCachedIdMaps does)
  auto dstIdToSetMap = std::make_shared<IdToNextHopIdSetMap>();
  auto dstIdToNhMap = std::make_shared<IdToNextHopMap>();

  auto route = findRoute<typename TestFixture::AddrT>(
      this->kRid(), this->kPrefix2(), sourceState);
  ASSERT_NE(route, nullptr);

  // Populate using mutable maps overload
  populateIdMapsForRoute(route, sourceState, dstIdToSetMap, dstIdToNhMap);

  // Verify the route's IDs can be resolved from the populated maps
  const auto& fwdInfo = route->getForwardInfo();
  auto resolvedSetId = fwdInfo.getResolvedNextHopSetID();
  ASSERT_TRUE(resolvedSetId.has_value());
  EXPECT_NE(
      dstIdToSetMap->getNextHopIdSetIf(
          static_cast<NextHopSetId>(*resolvedSetId)),
      nullptr);
  EXPECT_GT(dstIdToNhMap->size(), 0);

  // Program a second route with different nexthops, populate into same maps
  this->programRouteWithNexthops(this->kPrefix1(), {this->kIpAddressB().str()});
  auto updatedSourceState = this->sw_->getState();
  auto route2 = findRoute<typename TestFixture::AddrT>(
      this->kRid(), this->kPrefix1(), updatedSourceState);
  ASSERT_NE(route2, nullptr);

  populateIdMapsForRoute(
      route2, updatedSourceState, dstIdToSetMap, dstIdToNhMap);

  // Second route's IDs should also be resolvable from the same maps
  auto resolvedSetId2 = route2->getForwardInfo().getResolvedNextHopSetID();
  ASSERT_TRUE(resolvedSetId2.has_value());
  EXPECT_NE(
      dstIdToSetMap->getNextHopIdSetIf(
          static_cast<NextHopSetId>(*resolvedSetId2)),
      nullptr);
}

TYPED_TEST(FibHelperTest, populateIdMapsForRouteNoOps) {
  // Test 1: Skip when IDs already exist in destination
  this->programRouteWithNexthops(
      this->kPrefix2(), {this->kIpAddressA().str(), this->kIpAddressB().str()});
  auto sourceState = this->sw_->getState();

  // Clone maps from source (IDs already present)
  auto srcFibInfo = sourceState->getFibsInfoMap()->getFibInfo(scope());
  auto dstIdToSetMap = srcFibInfo->getIdToNextHopIdSetMap()->clone();
  auto dstIdToNhMap = srcFibInfo->getIdToNextHopMap()->clone();

  auto route = findRoute<typename TestFixture::AddrT>(
      this->kRid(), this->kPrefix2(), sourceState);
  ASSERT_NE(route, nullptr);

  auto sizeBefore = dstIdToSetMap->size();
  populateIdMapsForRoute(route, sourceState, dstIdToSetMap, dstIdToNhMap);

  // Size should be unchanged — IDs already exist
  EXPECT_EQ(dstIdToSetMap->size(), sizeBefore);

  // Test 2: Skip DROP routes (no IDs)
  auto routeUpdater = this->sw_->getRouteUpdater();
  routeUpdater.addRoute(
      this->kRid(),
      this->kPrefix2().first,
      this->kPrefix2().second,
      this->kClientID(),
      RouteNextHopEntry(
          RouteForwardAction::DROP, AdminDistance::MAX_ADMIN_DISTANCE));
  routeUpdater.program();

  sourceState = this->sw_->getState();
  auto dropRoute = findRoute<typename TestFixture::AddrT>(
      this->kRid(), this->kPrefix2(), sourceState);
  ASSERT_NE(dropRoute, nullptr);
  EXPECT_FALSE(
      dropRoute->getForwardInfo().getResolvedNextHopSetID().has_value());
  EXPECT_FALSE(dropRoute->getForwardInfo()
                   .getNormalizedResolvedNextHopSetID()
                   .has_value());

  auto emptySetMap = std::make_shared<IdToNextHopIdSetMap>();
  auto emptyNhMap = std::make_shared<IdToNextHopMap>();
  populateIdMapsForRoute(dropRoute, sourceState, emptySetMap, emptyNhMap);
  EXPECT_EQ(emptySetMap->size(), 0);
  EXPECT_EQ(emptyNhMap->size(), 0);
}

TYPED_TEST(FibHelperTest, syncIdMapsFromStateCopiesMaps) {
  // Program routes to populate ID maps in source state
  this->programRouteWithNexthops(
      this->kPrefix2(), {this->kIpAddressA().str(), this->kIpAddressB().str()});
  auto sourceState = this->sw_->getState();

  // Create a destination state with empty ID maps
  auto dstState = sourceState->clone();
  auto dstFibInfo =
      dstState->getFibsInfoMap()->getFibInfo(scope())->modify(&dstState);
  dstFibInfo->setIdToNextHopIdSetMap(nullptr);
  dstFibInfo->setIdToNextHopMap(nullptr);

  auto result = syncIdMapsFromState(sourceState, dstState);

  // Verify ID maps match source
  auto srcFibInfo = sourceState->getFibsInfoMap()->getFibInfo(scope());
  auto resultFibInfo = result->getFibsInfoMap()->getFibInfo(scope());
  EXPECT_EQ(
      resultFibInfo->getIdToNextHopIdSetMap(),
      srcFibInfo->getIdToNextHopIdSetMap());
  EXPECT_EQ(
      resultFibInfo->getIdToNextHopMap(), srcFibInfo->getIdToNextHopMap());
}

TYPED_TEST(FibHelperTest, syncIdMapsFromStateClearsWhenSourceEmpty) {
  // Source has no ID maps, destination has populated maps — should clear
  this->programRouteWithNexthops(
      this->kPrefix2(), {this->kIpAddressA().str(), this->kIpAddressB().str()});
  auto dstState = this->sw_->getState();

  // Create a source state with cleared ID maps
  auto sourceState = dstState->clone();
  auto srcFibInfo =
      sourceState->getFibsInfoMap()->getFibInfo(scope())->modify(&sourceState);
  srcFibInfo->setIdToNextHopIdSetMap(nullptr);
  srcFibInfo->setIdToNextHopMap(nullptr);

  auto result = syncIdMapsFromState(sourceState, dstState);

  auto resultFibInfo = result->getFibsInfoMap()->getFibInfo(scope());
  EXPECT_EQ(resultFibInfo->getIdToNextHopIdSetMap(), nullptr);
  EXPECT_EQ(resultFibInfo->getIdToNextHopMap(), nullptr);
}

// Warm boot collapses a duplicate NextHop id: override members move off the
// retired id onto the surviving one.
TYPED_TEST(FibHelperTest, remapOverrideSetIdsAfterNextHopCollapse) {
  this->programRouteWithNexthops(
      this->kPrefix2(), {this->kIpAddressA().str(), this->kIpAddressB().str()});
  auto newState = this->sw_->getState()->clone();
  auto idToNextHop = this->getFibInfo()->getIdToNextHopMap();
  std::optional<NextHopId> idA, idB;
  NextHopId maxId{0};
  for (const auto& [id, node] : std::as_const(*idToNextHop)) {
    maxId = std::max(maxId, id);
    auto nhop = util::fromThrift(node->toThrift(), true);
    if (nhop.addr() == this->kIpAddressA()) {
      idA = id;
    } else if (nhop.addr() == this->kIpAddressB()) {
      idB = id;
    }
  }
  ASSERT_TRUE(idA.has_value() && idB.has_value());
  const NextHopId retiredB = maxId + 1000;
  const NextHopSetId overrideId =
      nextHopIdTypeStart(NextHopIdType::OVERRIDE_SET);

  // The persisted state also had retiredB for B, used by an override set.
  auto oldState = newState->clone();
  auto oldIdToNextHop = idToNextHop->clone();
  oldIdToNextHop->addNextHop(
      retiredB, idToNextHop->getNextHop(*idB)->toThrift());
  oldState->getFibsInfoMap()
      ->getFibInfo(scope())
      ->modify(&oldState)
      ->setIdToNextHopMap(oldIdToNextHop);
  auto overrideMap = std::make_shared<IdToNextHopIdSetMap>();
  overrideMap->addNextHopIdSet(overrideId, {*idA, retiredB});
  newState->getFibsInfoMap()
      ->getFibInfo(scope())
      ->modify(&newState)
      ->setOverrideIdToNextHopIdSetMap(overrideMap);

  auto result = remapOverrideSetIds(oldState, newState);

  const IdToNextHopIdSetMapThriftType expected{{overrideId, {*idA, *idB}}};
  EXPECT_EQ(
      result->getFibsInfoMap()
          ->getFibInfo(scope())
          ->getOverrideIdToNextHopIdSetMap()
          ->toThrift(),
      expected);
  // Nothing to remap once members use surviving ids.
  EXPECT_EQ(remapOverrideSetIds(result, result), result);
}

TYPED_TEST(FibHelperTest, getNormalizedNextHopsFromEntry) {
  this->checkAgainstInlineFib(
      [&] {
        this->programRouteWithNexthops(
            this->kPrefix2(),
            {this->kIpAddressA().str(), this->kIpAddressB().str()});
      },
      [](const auto& state, const auto& route, const auto& inlineRoute) {
        const auto& inlineFwd = inlineRoute->getForwardInfo();
        if (inlineFwd.getNextHopSet().empty()) {
          return;
        }
        const auto& fwdInfo = route->getForwardInfo();
        auto result = getNormalizedNextHops(state, fwdInfo);
        EXPECT_EQ(result, inlineFwd.normalizedNextHops());
        EXPECT_EQ(result, getNonOverrideNormalizedNextHops(state, fwdInfo));
      });
}

TEST(FibHelperEcmpWidthTest, getNormalizedNextHopsUsesStateEcmpWidth) {
  gflags::FlagSaver flagSaver;
  FLAGS_resolve_nexthops_from_id = false;
  FLAGS_wide_ecmp = false;
  FLAGS_optimized_ucmp = false;
  FLAGS_ecmp_width = 64;

  // State carrying a narrow ECMP width in SwitchSettings.
  auto state = std::make_shared<SwitchState>();
  addSwitchInfo(state, cfg::SwitchType::NPU, 0 /* switchId */);
  constexpr uint32_t kNarrowEcmpWidth = 1;
  utility::getFirstNodeIf(state->getSwitchSettings())
      ->modify(&state)
      ->setEcmpWidth(kNarrowEcmpWidth);
  state->publish();

  RouteNextHopSet nhops{
      ResolvedNextHop(folly::IPAddress("1::1"), InterfaceID(1), 1),
      ResolvedNextHop(folly::IPAddress("1::2"), InterfaceID(2), 1)};
  RouteNextHopEntry entry(nhops, AdminDistance::EBGP);

  // getNormalizedNextHops must normalize to the state's width (collapsing to a
  // single nexthop), not to FLAGS_ecmp_width (64 would keep both).
  auto result = getNormalizedNextHops(state, entry);
  EXPECT_EQ(
      result, RouteNextHopEntry::normalizeNextHops(nhops, kNarrowEcmpWidth));
  EXPECT_NE(result, RouteNextHopEntry::normalizeNextHops(nhops));
}

TYPED_TEST(FibHelperTest, getNormalizedNextHopsWithOverrides) {
  // Set override nexthops (subset of original) on kPrefix2 route in state
  RouteNextHopSet overrideNhops;
  overrideNhops.emplace(
      ResolvedNextHop(this->kIpAddressA(), this->kInterfaceID(), 1));
  auto program = [&] {
    this->programRouteWithNexthops(
        this->kPrefix2(),
        {this->kIpAddressA().str(), this->kIpAddressB().str()});
    this->updateState("set overrides", [&](const auto& state) {
      auto newState = state->clone();
      auto route = findRoute<typename TestFixture::AddrT>(
          this->kRid(), this->kPrefix2(), newState);
      auto clonedRoute = route->clone();
      RouteNextHopEntry updatedFwd;
      updatedFwd.fromThrift(clonedRoute->getForwardInfo().toThrift());
      updatedFwd.setOverrideNextHops(overrideNhops);
      clonedRoute->setResolved(updatedFwd);
      auto fib = newState->getFibsInfoMap()
                     ->getFibContainer(this->kRid())
                     ->template getFib<typename TestFixture::AddrT>();
      auto modifiedFib = fib->modify(this->kRid(), &newState);
      modifiedFib->updateNode(clonedRoute);
      return newState;
    });
  };

  // Verify all routes in FIB
  this->checkAgainstInlineFib(
      program,
      [&](const auto& state, const auto& route, const auto& inlineRoute) {
        const auto& inlineFwd = inlineRoute->getForwardInfo();
        if (inlineFwd.getNextHopSet().empty()) {
          return;
        }
        const auto& fwdInfo = route->getForwardInfo();
        auto result = getNormalizedNextHops(state, fwdInfo);
        auto nonOverrideResult =
            getNonOverrideNormalizedNextHops(state, fwdInfo);
        EXPECT_EQ(nonOverrideResult, inlineFwd.nonOverrideNormalizedNextHops());
        if (!fwdInfo.getOverrideNextHops().has_value()) {
          EXPECT_EQ(result, nonOverrideResult);
          return;
        }
        // kPrefix2 has inline override nexthops (A only) and no override id.
        // With resolve on an override is its id, so the inline set is not used.
        if (TestFixture::resolveFromId) {
          EXPECT_EQ(result, nonOverrideResult);
        } else {
          EXPECT_EQ(result, overrideNhops);
          EXPECT_NE(result, nonOverrideResult);
        }
      });
}

// The inline override nexthops and the override NextHopSetID name different
// nexthops so the test can tell which one is read.
TYPED_TEST(FibHelperTest, getOverrideNextHopsResolvesOverrideSetId) {
  using AddrT = typename TestFixture::AddrT;
  this->programRouteWithNexthops(
      this->kPrefix2(), {this->kIpAddressA().str(), this->kIpAddressB().str()});
  std::optional<NextHopId> memberB;
  std::optional<NextHop> nhopB;
  for (const auto& [id, node] :
       std::as_const(*this->getFibInfo()->getIdToNextHopMap())) {
    auto nhop = util::fromThrift(node->toThrift(), true);
    if (nhop.addr() == this->kIpAddressB() && nhop.isResolved()) {
      memberB = id;
      nhopB = nhop;
    }
  }
  ASSERT_TRUE(memberB.has_value());
  const RouteNextHopSet inlineOverride{
      ResolvedNextHop(this->kIpAddressA(), this->kInterfaceID(), 1)};
  const NextHopSetID overrideId(
      nextHopIdTypeStart(NextHopIdType::OVERRIDE_SET));
  this->updateState("set overrides", [&](const auto& in) {
    auto newState = in->clone();
    auto route =
        findRoute<AddrT>(this->kRid(), this->kPrefix2(), newState)->clone();
    RouteNextHopEntry fwd(route->getForwardInfo().toThrift());
    fwd.setOverrideNextHops(inlineOverride);
    fwd.setOverrideNextHopSetID(overrideId);
    route->setResolved(fwd);
    newState->getFibsInfoMap()
        ->getFibContainer(this->kRid())
        ->template getFib<AddrT>()
        ->modify(this->kRid(), &newState)
        ->updateNode(route);
    auto overrideMap = std::make_shared<IdToNextHopIdSetMap>();
    overrideMap->addNextHopIdSet(
        static_cast<NextHopSetId>(overrideId), {*memberB});
    for (const auto& [matcher, _] : std::as_const(*in->getFibsInfoMap())) {
      newState->getFibsInfoMap()
          ->getNodeIf(matcher)
          ->modify(&newState)
          ->setOverrideIdToNextHopIdSetMap(overrideMap);
    }
    return newState;
  });
  auto state = this->sw_->getState();
  auto route = findRoute<AddrT>(this->kRid(), this->kPrefix2(), state);
  const auto& fwd = route->getForwardInfo();
  const auto expected =
      TestFixture::resolveFromId ? RouteNextHopSet{*nhopB} : inlineOverride;
  EXPECT_EQ(getOverrideNextHops(state, fwd), expected);
  EXPECT_EQ(
      getNormalizedNextHops(state, fwd),
      RouteNextHopEntry::normalizeNextHops(expected, getEcmpWidth(state)));

  // With resolve on an id missing from the override map is an error, not a
  // fallback to the inline nexthops.
  auto noMapState = state->clone();
  for (const auto& [matcher, _] : std::as_const(*state->getFibsInfoMap())) {
    noMapState->getFibsInfoMap()
        ->getNodeIf(matcher)
        ->modify(&noMapState)
        ->setOverrideIdToNextHopIdSetMap(
            std::make_shared<IdToNextHopIdSetMap>());
  }
  noMapState->publish();
  if (TestFixture::resolveFromId) {
    EXPECT_THROW(getOverrideNextHops(noMapState, fwd), FbossError);
  } else {
    EXPECT_EQ(getOverrideNextHops(noMapState, fwd), inlineOverride);
  }

  // No overrides at all.
  auto plainRoute = findRoute<AddrT>(this->kRid(), this->kPrefix1(), state);
  EXPECT_FALSE(
      getOverrideNextHops(state, plainRoute->getForwardInfo()).has_value());
}

namespace {

NextHopThrift makeNextHop(const std::string& ip, int weight = 1) {
  NextHopThrift nh;
  nh.address() = network::toBinaryAddress(folly::IPAddress(ip));
  nh.weight() = weight;
  return nh;
}

// Verify that every set ID and nhop ID from a source map exists in the
// merged map with matching values (nhop IDs in each set, nhop thrift data).
void verifyMergedMapsContain(
    const std::shared_ptr<IdToNextHopIdSetMap>& mergedSetMap,
    const std::shared_ptr<IdToNextHopMap>& mergedNhMap,
    const std::shared_ptr<IdToNextHopIdSetMap>& sourceSetMap,
    const std::shared_ptr<IdToNextHopMap>& sourceNhMap) {
  if (!sourceSetMap) {
    return;
  }
  for (const auto& [setId, setNode] : std::as_const(*sourceSetMap)) {
    auto mergedSetNode = mergedSetMap->getNextHopIdSetIf(setId);
    ASSERT_NE(mergedSetNode, nullptr)
        << "SetId " << setId << " missing from merged set map";
    // Verify the nhop ID sets are identical
    EXPECT_EQ(mergedSetNode->toThrift(), setNode->toThrift())
        << "SetId " << setId << " nhop IDs mismatch in merged set map";
  }
  if (!sourceNhMap) {
    return;
  }
  for (const auto& [nhId, nhNode] : std::as_const(*sourceNhMap)) {
    auto mergedNhNode = mergedNhMap->getNextHopIf(nhId);
    ASSERT_NE(mergedNhNode, nullptr)
        << "NhopId " << nhId << " missing from merged nhop map";
    EXPECT_EQ(mergedNhNode->toThrift(), nhNode->toThrift())
        << "NhopId " << nhId << " value mismatch in merged nhop map";
  }
}

} // namespace

class MergeNextHopIdMapsTest : public ::testing::Test {
 protected:
  NextHopThrift nh1_ = makeNextHop("10.0.0.1");
  NextHopThrift nh2_ = makeNextHop("10.0.0.2");
  NextHopThrift nh3_ = makeNextHop("10.0.0.3");
  NextHopThrift nh4_ = makeNextHop("10.0.0.4");
};

TEST_F(MergeNextHopIdMapsTest, EmptyAndPartialInputs) {
  // Both null — returns empty maps
  auto [emptySet, emptyNh] =
      mergeNextHopIdMaps(nullptr, nullptr, nullptr, nullptr);
  EXPECT_EQ(emptySet->size(), 0);
  EXPECT_EQ(emptyNh->size(), 0);

  // Primary only, secondary null — returns primary's entries
  auto primarySetMap = std::make_shared<IdToNextHopIdSetMap>();
  auto primaryNhMap = std::make_shared<IdToNextHopMap>();
  primarySetMap->addNextHopIdSet(100, {1, 2});
  primaryNhMap->addNextHop(1, nh1_);
  primaryNhMap->addNextHop(2, nh2_);

  auto [pSet, pNh] =
      mergeNextHopIdMaps(primarySetMap, primaryNhMap, nullptr, nullptr);
  verifyMergedMapsContain(pSet, pNh, primarySetMap, primaryNhMap);
  EXPECT_EQ(pSet->size(), 1);
  EXPECT_EQ(pNh->size(), 2);

  // Secondary only, primary null — returns secondary's entries
  auto secondarySetMap = std::make_shared<IdToNextHopIdSetMap>();
  auto secondaryNhMap = std::make_shared<IdToNextHopMap>();
  secondarySetMap->addNextHopIdSet(200, {3, 4});
  secondaryNhMap->addNextHop(3, nh3_);
  secondaryNhMap->addNextHop(4, nh4_);

  auto [sSet, sNh] =
      mergeNextHopIdMaps(nullptr, nullptr, secondarySetMap, secondaryNhMap);
  verifyMergedMapsContain(sSet, sNh, secondarySetMap, secondaryNhMap);
  EXPECT_EQ(sSet->size(), 1);
  EXPECT_EQ(sNh->size(), 2);
}

TEST_F(MergeNextHopIdMapsTest, MergeWithBothIdMapsFilled) {
  // Simulates consolidate path: primary = new state (has added routes),
  // secondary = old state (has a deleted route not in primary).
  //
  // Primary (new state): setId 100 → {1, 2}, setId 200 → {3} (newly added)
  auto primarySetMap = std::make_shared<IdToNextHopIdSetMap>();
  auto primaryNhMap = std::make_shared<IdToNextHopMap>();
  primarySetMap->addNextHopIdSet(100, {1, 2});
  primarySetMap->addNextHopIdSet(200, {3}); // new route added
  primaryNhMap->addNextHop(1, nh1_);
  primaryNhMap->addNextHop(2, nh2_);
  primaryNhMap->addNextHop(3, nh3_);

  // Secondary (old state): setId 100 → {1, 2} (same), setId 300 → {4}
  // (deleted from new state — only in old)
  auto secondarySetMap = std::make_shared<IdToNextHopIdSetMap>();
  auto secondaryNhMap = std::make_shared<IdToNextHopMap>();
  secondarySetMap->addNextHopIdSet(100, {1, 2}); // unchanged route
  secondarySetMap->addNextHopIdSet(300, {4}); // deleted route, only in old
  secondaryNhMap->addNextHop(1, nh1_);
  secondaryNhMap->addNextHop(2, nh2_);
  secondaryNhMap->addNextHop(4, nh4_);

  auto [mergedSet, mergedNh] = mergeNextHopIdMaps(
      primarySetMap, primaryNhMap, secondarySetMap, secondaryNhMap);

  // All IDs and values from both primary and secondary exist in merged
  verifyMergedMapsContain(mergedSet, mergedNh, primarySetMap, primaryNhMap);
  verifyMergedMapsContain(mergedSet, mergedNh, secondarySetMap, secondaryNhMap);

  // Merged is the union: 3 sets (100, 200, 300), 4 nhops (1, 2, 3, 4)
  EXPECT_EQ(mergedSet->size(), 3);
  EXPECT_EQ(mergedNh->size(), 4);

  // Original primary is NOT mutated
  EXPECT_EQ(primarySetMap->size(), 2);
  EXPECT_EQ(primaryNhMap->size(), 3);
  EXPECT_EQ(primarySetMap->getNextHopIdSetIf(300), nullptr);
}

// MPLS resolver variants, driven by real label routes.
class MplsFibHelperTest : public ::testing::Test {
 public:
  void SetUp() override {
    FLAGS_enable_nexthop_id_manager = true;
  }

  // Switch must be created after FLAGS_mpls_rib is set.
  void startSwitchAndAddLabelRoute() {
    auto config = testConfigA();
    handle_ = createTestHandle(&config);
    sw_ = handle_->getSw();
    // addMplsRoutes goes through ensureConfigured().
    sw_->initialConfigApplied(std::chrono::steady_clock::now());
    ThriftHandler thriftHandler(sw_);
    thriftHandler.addMplsRoutes(
        static_cast<int>(ClientID::OPENR),
        std::make_unique<std::vector<MplsRoute>>(util::getTestRoutes(0, 1)));
  }

  std::shared_ptr<LabelForwardingEntry> labelEntry() {
    auto label = *util::getTestRoutes(0, 1).front().topLabel();
    return sw_->getState()->getLabelForwardingInformationBase()->getNodeIf(
        label);
  }

  gflags::FlagSaver flagSaver_;
  std::unique_ptr<HwTestHandle> handle_;
  SwSwitch* sw_;
};

// Regression: mpls_rib off means no IDs, which the plain resolvers abort on.
TEST_F(MplsFibHelperTest, MplsRibOffReadsInlineFromLabelRoute) {
  FLAGS_mpls_rib = false;
  FLAGS_resolve_nexthops_from_id = true;
  startSwitchAndAddLabelRoute();

  auto entry = labelEntry();
  ASSERT_NE(entry, nullptr);
  const auto& fwd = entry->getForwardInfo();
  auto clientEntry = entry->getEntryForClient(ClientID::OPENR);
  ASSERT_NE(clientEntry, nullptr);

  // Premise of the whole gate: no IDs on a label route in this mode.
  EXPECT_FALSE(fwd.getResolvedNextHopSetID().has_value());
  EXPECT_FALSE(clientEntry->getClientNextHopSetID().has_value());

  auto state = sw_->getState();
  EXPECT_EQ(getMplsNextHops(state, fwd), fwd.getNextHopSet());
  EXPECT_EQ(
      getMplsClientNextHops(state, *clientEntry), clientEntry->getNextHopSet());
  EXPECT_EQ(getMplsNormalizedNextHops(state, fwd), fwd.normalizedNextHops());
}

// With mpls_rib on the route gets IDs and the variants are pass-throughs.
TEST_F(MplsFibHelperTest, MplsRibOnDelegatesToPlainResolvers) {
  FLAGS_mpls_rib = true;
  FLAGS_resolve_nexthops_from_id = false;
  FLAGS_drop_inline_nexthops_with_id = false;
  startSwitchAndAddLabelRoute();

  auto entry = labelEntry();
  ASSERT_NE(entry, nullptr);
  const auto& fwd = entry->getForwardInfo();
  auto clientEntry = entry->getEntryForClient(ClientID::OPENR);
  ASSERT_NE(clientEntry, nullptr);
  EXPECT_TRUE(clientEntry->getClientNextHopSetID().has_value());

  auto state = sw_->getState();
  for (bool resolveFromId : {false, true}) {
    FLAGS_resolve_nexthops_from_id = resolveFromId;
    EXPECT_EQ(getMplsNextHops(state, fwd), getNextHops(state, fwd));
    EXPECT_EQ(
        getMplsNormalizedNextHops(state, fwd),
        getNormalizedNextHops(state, fwd));
    EXPECT_EQ(
        getMplsClientNextHops(state, *clientEntry),
        getClientNextHops(state, *clientEntry));
  }
}

} // namespace facebook::fboss
