// Copyright (c) Meta Platforms, Inc. and affiliates.

// Locking of the RIB route tables while a FIB update is in flight.
//
// A FIB update holds the route tables' lock shared while it waits for the
// SwSwitch update thread. State updates queued ahead of it look routes up in
// the RIB on that thread, and some (the DSF ones) change the RIB. They must
// never have to wait for the FIB update: the agent would deadlock.
// So the RIB is only changed in the RIB thread, or by a state update that the
// RIB thread itself queued and is waiting for.

#include "fboss/agent/FibHelpers.h"
#include "fboss/agent/HwSwitchMatcher.h"
#include "fboss/agent/StateObserver.h"
#include "fboss/agent/SwSwitch.h"
#include "fboss/agent/SwSwitchRouteUpdateWrapper.h"
#include "fboss/agent/ThriftHandler.h"
#include "fboss/agent/Utils.h"
#include "fboss/agent/gen-cpp2/switch_config_types.h"
#include "fboss/agent/if/gen-cpp2/ctrl_types.h"
#include "fboss/agent/rib/RoutingInformationBase.h"
#include "fboss/agent/state/Interface.h"
#include "fboss/agent/state/InterfaceMap.h"
#include "fboss/agent/state/Route.h"
#include "fboss/agent/state/StateDelta.h"
#include "fboss/agent/state/SwitchState.h"
#include "fboss/agent/state/SystemPortMap.h"
#include "fboss/agent/test/HwTestHandle.h"
#include "fboss/agent/test/TestUtils.h"
#include "fboss/agent/types.h"
#include "fboss/thrift_cow/nodes/Serializer.h"

#include <fmt/format.h>
#include <folly/IPAddress.h>
#include <folly/IPAddressV6.h>
#include <folly/MacAddress.h>
#include <folly/ScopeGuard.h>
#include <folly/logging/xlog.h>
#include <folly/synchronization/Baton.h>
#include <gflags/gflags.h>
#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <functional>
#include <future>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <unordered_set>
#include <utility>
#include <vector>

DECLARE_bool(allow_running_switch_state_mutations);

using namespace facebook::fboss;
using namespace std::chrono_literals;

namespace {

const RouterID kRid(0);
const folly::CIDRNetworkV6 kBatchPrefix{
    folly::IPAddressV6("2001:db8:2438::"),
    64};
const folly::IPAddressV6 kBatchAddress("2001:db8:2438::1");

// How long a thread gets to reach the lock it is about to wait for. Waiting
// less cannot fail a test of correct code, it can only hide the bug.
constexpr auto kSettle = 500ms;
// How long something that must happen gets to happen.
constexpr auto kTimeout = 30s;

std::vector<UnicastRoute> dropRoute() {
  return {makeDropUnicastRoute(
      folly::CIDRNetwork(
          folly::IPAddress(kBatchPrefix.first), kBatchPrefix.second))};
}

/*
 * The SwSwitch threads are stuck on each other for good: the SwSwitch cannot
 * be destroyed, so the only way out is to end the process.
 */
[[noreturn]] void failDeadlocked(const std::string& what) {
  ADD_FAILURE() << "Deadlock on the RIB route tables: " << what;
  XLOG(ERR) << "Deadlock on the RIB route tables: " << what;
  fflush(stdout);
  fflush(stderr);
  std::_Exit(EXIT_FAILURE);
}

// testConfigA plus a Mirror-on-Drop report. Its mirror port is not set, so
// TamManager resolves the collector through the RIB, on the update thread.
cfg::SwitchConfig configWithMirrorOnDrop(int16_t collectorPort) {
  auto config = testConfigA();
  cfg::MirrorTunnel tunnel;
  tunnel.srcIp() = "2401:db00:2110:3001::1"; // The address of interface 1
  cfg::MirrorDestination destination;
  destination.tunnel() = tunnel;
  cfg::MirrorOnDropReport report;
  report.name() = "mod";
  report.localSrcPort() = 26214;
  report.collectorIp() = "2401:db00:2110:10::1001";
  report.collectorPort() = collectorPort;
  report.mtu() = 1500;
  report.mirrorPort() = destination;
  config.mirrorOnDropReports()->push_back(report);
  return config;
}

std::vector<int16_t> collectorPorts(const std::shared_ptr<SwitchState>& state) {
  std::vector<int16_t> ports;
  for (const auto& [_, reports] :
       std::as_const(*state->getMirrorOnDropReports())) {
    for (const auto& [name, report] : std::as_const(*reports)) {
      ports.push_back(report->getCollectorPort());
    }
  }
  return ports;
}

// testConfigA plus an ACL that redirects to a next hop, which
// AclNexthopHandler resolves through the RIB, on the update thread.
const std::string kRedirectAcl = "redirect";
cfg::SwitchConfig configWithRedirectAcl(const std::string& dstIp) {
  auto config = testConfigA();
  cfg::AclEntry acl;
  acl.name() = kRedirectAcl;
  acl.dstIp() = dstIp;
  if (config.aclTableGroup().has_value()) {
    config.aclTableGroup()->aclTables()[0].aclEntries()->push_back(acl);
  } else {
    config.acls()->push_back(acl);
  }
  cfg::RedirectNextHop nextHop;
  nextHop.ip() = "2401:db00:2110:3001::2"; // In the subnet of interface 1
  cfg::RedirectToNextHopAction redirect;
  redirect.redirectNextHops() = {nextHop};
  cfg::MatchAction action;
  action.redirectToNextHop() = redirect;
  cfg::MatchToAction matchToAction;
  matchToAction.matcher() = kRedirectAcl;
  matchToAction.action() = action;
  if (!config.dataPlaneTrafficPolicy().has_value()) {
    config.dataPlaneTrafficPolicy() = cfg::TrafficPolicyConfig();
  }
  config.dataPlaneTrafficPolicy()->matchToAction()->push_back(matchToAction);
  return config;
}

std::optional<std::string> redirectAclDstIp(
    const std::shared_ptr<SwitchState>& state) {
  auto acl = state->getAcls()->getNodeIf(kRedirectAcl);
  if (!acl) {
    return std::nullopt;
  }
  auto dstIp = acl->getDstIp();
  return fmt::format("{}/{}", dstIp.first.str(), dstIp.second);
}

/*
 * A route batch through the RIB thread of a SwSwitch, stopped inside
 * RibRouteTables::updateFib right before it queues its FIB update on the
 * update thread and waits for it.
 */
class StoppedRouteBatch {
 public:
  explicit StoppedRouteBatch(SwSwitch* sw)
      : thread_([this, sw] {
          auto ribToSwitchState = createRibToSwitchStateFunction();
          sw->getRib()->update(
              sw->getScopeResolver(),
              kRid,
              ClientID::BGPD,
              AdminDistance::EBGP,
              dropRoute(),
              std::vector<IpPrefix>{},
              false /* resetClientsRoutes */,
              "route batch",
              [&](const SwitchIdScopeResolver* resolver,
                  const std::vector<RibVrfFib>& vrfFibs,
                  const NextHopIDManager* nextHopIDManager,
                  const MySidTable& mySidTable,
                  void* cookie) {
                if (!stopped_.exchange(true)) {
                  reached_.post();
                  go_.wait();
                }
                return ribToSwitchState(
                    resolver, vrfFibs, nextHopIDManager, mySidTable, cookie);
              },
              sw);
          done_.post();
        }) {
    CHECK(reached_.try_wait_for(kTimeout));
  }
  ~StoppedRouteBatch() {
    finish();
    thread_.join();
  }
  // Its thread has a pointer to it
  StoppedRouteBatch(const StoppedRouteBatch&) = delete;
  StoppedRouteBatch& operator=(const StoppedRouteBatch&) = delete;
  StoppedRouteBatch(StoppedRouteBatch&&) = delete;
  StoppedRouteBatch& operator=(StoppedRouteBatch&&) = delete;

  // Lets the batch queue its FIB update. False if it then does not complete.
  bool finish() {
    if (!released_) {
      released_ = true;
      go_.post();
    }
    return done_.try_wait_for(kTimeout);
  }

 private:
  std::atomic<bool> stopped_{false};
  bool released_{false};
  folly::Baton<> reached_;
  folly::Baton<> go_;
  folly::Baton<> done_;
  std::thread thread_;
};

/*
 * Commits newConfig while a route batch is in the middle of its FIB update,
 * in the one order that used to deadlock the agent:
 *
 *   RIB thread     in RibRouteTables::updateFib, about to queue the FIB
 *                  update on the update thread and wait for it;
 *   commit thread  in SwSwitch::applyConfigImpl, past the config's state
 *                  update, waiting in setEcmpWidth for the route tables;
 *   update thread  running the state update that an observer queued for the
 *                  config's own change, which looks routes up in the RIB,
 *                  ahead of the FIB update in the queue.
 *
 * newConfig must differ from config in something that makes a state observer
 * queue such an update. Both the route batch and the commit must complete.
 */
void commitDuringFibUpdate(
    cfg::SwitchConfig config,
    const cfg::SwitchConfig& newConfig,
    const std::function<void(const std::shared_ptr<SwitchState>&)>&
        verifyConfig,
    const std::function<void(const std::shared_ptr<SwitchState>&)>&
        verifyNewConfig) {
  auto handle = createTestHandle(&config);
  auto sw = handle->getSw();
  verifyConfig(sw->getState());
  if (::testing::Test::HasFatalFailure()) {
    return;
  }

  // 1. A route batch, stopped right before it queues its FIB update.
  StoppedRouteBatch routeBatch(sw);

  // 2. Hold the update thread, so that the commit's state update and the
  //    next hold are both queued before either runs.
  folly::Baton<> firstHoldReached;
  folly::Baton<> firstHoldGo;
  sw->updateState("hold the update thread", [&](const auto& /*state*/) {
    firstHoldReached.post();
    firstHoldGo.wait();
    return std::shared_ptr<SwitchState>();
  });
  if (!firstHoldReached.try_wait_for(kTimeout)) {
    failDeadlocked("the update thread does not run state updates");
  }

  // 3. The commit: its state update queues behind the hold. Nothing tells
  //    when it is queued, so give it time: this sleep and the next wait are
  //    the only timing this test relies on, and only to hit the bug.
  // Waited for twice, which a Baton does not allow after a timeout
  std::promise<void> commitDonePromise;
  auto commitDone = commitDonePromise.get_future();
  std::thread commit([&] {
    sw->applyConfig("commit", newConfig);
    commitDonePromise.set_value();
  });
  /* sleep override */
  std::this_thread::sleep_for(kSettle);

  // 4. A second hold behind the commit's state update. It does not coalesce,
  //    so it runs in a pass of its own: once the commit's state update is
  //    applied, the observers have queued their RIB lookups (behind this
  //    hold) and the commit thread has been woken up.
  folly::Baton<> secondHoldReached;
  folly::Baton<> secondHoldGo;
  sw->updateStateNoCoalescing(
      "hold the update thread again", [&](const auto& /*state*/) {
        secondHoldReached.post();
        secondHoldGo.wait();
        return std::shared_ptr<SwitchState>();
      });
  firstHoldGo.post();
  if (!secondHoldReached.try_wait_for(kTimeout)) {
    failDeadlocked("the commit's state update was not applied");
  }

  // 5. The commit thread goes on to setEcmpWidth, which must wait for the FIB
  //    update in flight: the width cannot change while routes are programmed.
  EXPECT_EQ(commitDone.wait_for(kSettle), std::future_status::timeout)
      << "The commit did not wait for the FIB update in flight";

  // 6. Let the observers' updates run. Their RIB lookups must not wait behind
  //    the commit, which waits for the RIB thread, which will wait for the
  //    update thread.
  folly::Baton<> observerUpdatesDone;
  sw->updateState("observer updates done", [&](const auto& /*state*/) {
    observerUpdatesDone.post();
    return std::shared_ptr<SwitchState>();
  });
  secondHoldGo.post();
  if (!observerUpdatesDone.try_wait_for(kTimeout)) {
    failDeadlocked(
        "a state update that looks routes up in the RIB waits behind a config "
        "commit while a FIB update is in flight");
  }

  // 7. Let the route batch queue its FIB update. Both must complete.
  if (!routeBatch.finish() ||
      commitDone.wait_for(kTimeout) != std::future_status::ready) {
    failDeadlocked("the route batch or the config commit did not complete");
  }
  commit.join();

  // Neither the commit's change nor the route batch was dropped.
  auto state = waitForStateUpdates(sw);
  verifyNewConfig(state);
  auto ribRoute = sw->getRib()->longestMatch(kBatchAddress, kRid);
  ASSERT_NE(ribRoute, nullptr);
  EXPECT_EQ(
      ribRoute->prefix().toCidrNetwork(), folly::CIDRNetwork(kBatchPrefix));
  EXPECT_NE(findRoute<folly::IPAddressV6>(kRid, kBatchPrefix, state), nullptr);
}

// A remote interface node, its system port and its interface, laid out as in
// DsfSubscriptionTests
constexpr int64_t kRemoteSwitchId = 4;
constexpr int64_t kSysPortBlockSize = 50;
constexpr int64_t kRemoteSysPortId = kSysPortBlockSize + 2;
// The route of the remote interface's address, 42::52/127
const folly::CIDRNetworkV6 kRemoteInterfacePrefix{
    folly::IPAddressV6("42::52"),
    127};

// testConfigA for a VOQ switch, with the remote node
cfg::SwitchConfig voqConfigWithRemoteNode() {
  auto config = testConfigA(cfg::SwitchType::VOQ);
  auto dsfNode = makeDsfNodeCfg(kRemoteSwitchId);
  cfg::Range64 sysPortRange;
  sysPortRange.minimum() = kSysPortBlockSize;
  sysPortRange.maximum() = 2 * kSysPortBlockSize;
  dsfNode.systemPortRanges()->systemPortRanges()->push_back(sysPortRange);
  dsfNode.loopbackIps() = {"::1/128", "169.254.0.1/24"};
  config.dsfNodes()->emplace(kRemoteSwitchId, dsfNode);
  return config;
}

// What a DSF test orchestrator (fboss/util/ThriftStateUpdater.cpp) passes to
// patchCurrentStateJSONForPaths: the system ports and interfaces of the
// remote node.
std::map<std::string, std::string> remoteNodeStatePatch() {
  HwSwitchMatcher matcher(
      std::unordered_set<SwitchID>{SwitchID(kRemoteSwitchId)});
  MultiSwitchSystemPortMap sysPorts;
  sysPorts.addNode(
      makeSysPort(std::nullopt, kRemoteSysPortId, kRemoteSwitchId), matcher);
  auto rif = std::make_shared<Interface>(
      InterfaceID(kRemoteSysPortId),
      std::optional<VlanID>(std::nullopt),
      folly::StringPiece("remote"),
      folly::MacAddress("02:00:00:00:24:38"),
      9000,
      false,
      true,
      cfg::InterfaceType::SYSTEM_PORT);
  rif->setAddresses(
      Interface::Addresses{
          {folly::IPAddress("42.42.42.52"), 31},
          {folly::IPAddress(kRemoteInterfacePrefix.first),
           kRemoteInterfacePrefix.second}});
  rif->setScope(cfg::Scope::GLOBAL);
  MultiSwitchInterfaceMap rifs;
  rifs.addNode(rif, matcher);
  return {
      {"remoteSystemPortMaps",
       thrift_cow::serialize<MultiSwitchSystemPortMapTypeClass>(
           fsdb::OperProtocol::SIMPLE_JSON, sysPorts.toThrift())
           .toStdString()},
      {"remoteInterfaceMaps",
       thrift_cow::serialize<MultiSwitchInterfaceMapTypeClass>(
           fsdb::OperProtocol::SIMPLE_JSON, rifs.toThrift())
           .toStdString()}};
}

// Whether the RIB has a route for exactly this prefix: the VOQ test config
// has shorter routes that cover it.
bool ribHasRoute(SwSwitch* sw, const folly::CIDRNetworkV6& prefix) {
  auto route = sw->getRib()->longestMatch(prefix.first, kRid);
  return route && route->prefix().mask() == prefix.second;
}

} // namespace

// While a FIB update reads the route tables, a change of the RIB waits for it
// and route lookups do not wait at all, not even behind that change.
TEST(RibLockingTest, LookupDuringFibUpdateDoesNotWaitBehindWriter) {
  constexpr uint32_t kNewEcmpWidth = 7;
  RoutingInformationBase rib;
  rib.ensureVrf(kRid);
  ASSERT_NE(rib.getEcmpWidth(), kNewEcmpWidth);

  folly::Baton<> fibUpdateReached;
  folly::Baton<> fibUpdateGo;
  auto blockingFibUpdate = [&](const SwitchIdScopeResolver* /*resolver*/,
                               const std::vector<RibVrfFib>& /*vrfFibs*/,
                               const NextHopIDManager* /*nextHopIDManager*/,
                               const MySidTable& /*mySidTable*/,
                               void* /*cookie*/) {
    fibUpdateReached.post();
    fibUpdateGo.wait();
    return StateDelta(nullptr, nullptr);
  };
  // Ending the FIB update releases everyone, whatever happens.
  std::thread routeBatch;
  std::thread writer;
  std::thread lookup;
  folly::Baton<> writerStarted;
  folly::Baton<> writerDone;
  folly::Baton<> lookupDone;
  std::shared_ptr<Route<folly::IPAddressV6>> route;
  {
    SCOPE_EXIT {
      fibUpdateGo.post();
      for (auto* thread : {&routeBatch, &writer, &lookup}) {
        if (thread->joinable()) {
          thread->join();
        }
      }
    };
    routeBatch = std::thread([&] {
      rib.update(
          nullptr /* resolver */,
          kRid,
          ClientID::BGPD,
          AdminDistance::EBGP,
          dropRoute(),
          std::vector<IpPrefix>{},
          false /* resetClientsRoutes */,
          "route batch",
          blockingFibUpdate,
          nullptr /* cookie */);
    });
    ASSERT_TRUE(fibUpdateReached.try_wait_for(kTimeout));

    writer = std::thread([&] {
      writerStarted.post();
      rib.setEcmpWidth(kNewEcmpWidth);
      writerDone.post();
    });
    ASSERT_TRUE(writerStarted.try_wait_for(kTimeout));
    // Also what gives the writer time to reach the lock.
    EXPECT_FALSE(writerDone.try_wait_for(kSettle))
        << "The route tables changed while a FIB update was reading them";

    lookup = std::thread([&] {
      route = rib.longestMatch(kBatchAddress, kRid);
      lookupDone.post();
    });
    EXPECT_TRUE(lookupDone.try_wait_for(kTimeout))
        << "A route lookup waited behind a writer that waits for a FIB update";
  }

  // The lookup saw the batch's route: it is in the RIB before the FIB update.
  ASSERT_NE(route, nullptr);
  EXPECT_EQ(route->prefix().toCidrNetwork(), folly::CIDRNetwork(kBatchPrefix));
  EXPECT_EQ(rib.getEcmpWidth(), kNewEcmpWidth);
}

// The commit changes a Mirror-on-Drop report, so TamManager queues
// "Updating MirrorOnDropReports", which resolves the collector through the
// RIB.
TEST(RibLockingTest, CommitWithMirrorOnDropChangeDuringFibUpdate) {
  commitDuringFibUpdate(
      configWithMirrorOnDrop(6343),
      configWithMirrorOnDrop(6344),
      [](const auto& state) {
        ASSERT_EQ(collectorPorts(state), std::vector<int16_t>{6343});
      },
      [](const auto& state) {
        EXPECT_EQ(collectorPorts(state), std::vector<int16_t>{6344});
      });
}

// Same with the other state update that looks routes up in the RIB: the
// commit changes an ACL that redirects to a next hop, so AclNexthopHandler
// queues "Updating ACLs".
TEST(RibLockingTest, CommitWithRedirectAclChangeDuringFibUpdate) {
  commitDuringFibUpdate(
      configWithRedirectAcl("2401::2/128"),
      configWithRedirectAcl("2401::3/128"),
      [](const auto& state) {
        ASSERT_EQ(
            redirectAclDstIp(state), std::optional<std::string>("2401::2/128"));
      },
      [](const auto& state) {
        EXPECT_EQ(
            redirectAclDstIp(state), std::optional<std::string>("2401::3/128"));
      });
}

/*
 * The thrift call patchCurrentStateJSONForPaths adds remote interfaces. Its
 * state update, in DsfStateUpdaterUtil, adds their routes to the RIB itself,
 * on the update thread. Ahead of the FIB update of a route batch, it would
 * wait for the batch, which waits for the update thread. So the call queues
 * it through the RIB thread, behind the batch, and both complete.
 */
TEST(RibLockingTest, StatePatchWithRemoteInterfaceRoutesDuringFibUpdate) {
  gflags::FlagSaver flagSaver;
  FLAGS_allow_running_switch_state_mutations = true;
  auto config = voqConfigWithRemoteNode();
  auto handle = createTestHandle(&config);
  auto sw = handle->getSw();
  // Thrift calls need a configured switch
  sw->initialConfigApplied(std::chrono::steady_clock::now());
  ThriftHandler thriftHandler(sw);
  ASSERT_FALSE(ribHasRoute(sw, kRemoteInterfacePrefix));
  {
    StoppedRouteBatch routeBatch(sw);
    // Does not wait for the state update, nor for the route batch
    thriftHandler.patchCurrentStateJSONForPaths(
        std::make_unique<std::map<std::string, std::string>>(
            remoteNodeStatePatch()));
    if (!routeBatch.finish()) {
      failDeadlocked(
          "a state update that changes the RIB waits for a route batch that "
          "waits for the update thread");
    }
  }

  // Neither was dropped
  auto state = waitForStateUpdates(sw);
  EXPECT_TRUE(ribHasRoute(sw, kBatchPrefix));
  EXPECT_NE(findRoute<folly::IPAddressV6>(kRid, kBatchPrefix, state), nullptr);
  EXPECT_NE(
      state->getRemoteInterfaces()->getNodeIf(InterfaceID(kRemoteSysPortId)),
      nullptr);
  EXPECT_TRUE(ribHasRoute(sw, kRemoteInterfacePrefix));
  EXPECT_NE(
      findRoute<folly::IPAddressV6>(kRid, kRemoteInterfacePrefix, state),
      nullptr);
}

/*
 * On a VOQ switch, a config commit that adds a DSF node programs the routes of
 * the node's loopbacks (RouteUpdateWrapper::programStandAloneRib) after the
 * config's own routes. If that ran on the commit thread, it would hold the
 * RIB for its FIB update while a DSF state update queued in between, ahead of
 * that FIB update, waits to change the RIB. It runs in the RIB thread, behind
 * the DSF update.
 */
TEST(RibLockingTest, CommitWithRemoteLoopbackRoutesDuringDsfUpdate) {
  constexpr int64_t kNewNodeSwitchId = 8;
  const folly::CIDRNetworkV6 kNewNodeLoopback{
      folly::IPAddressV6("2401:4385::8"), 128};
  // To tell the FIB update of the commit's own routes
  const folly::CIDRNetworkV6 kStaticPrefix{
      folly::IPAddressV6("2001:db8:4385::"), 64};

  gflags::FlagSaver flagSaver;
  FLAGS_allow_running_switch_state_mutations = true;
  auto config = voqConfigWithRemoteNode();
  auto handle = createTestHandle(&config);
  auto sw = handle->getSw();
  sw->initialConfigApplied(std::chrono::steady_clock::now());
  ThriftHandler thriftHandler(sw);

  auto newConfig = config;
  auto newNode = makeDsfNodeCfg(kNewNodeSwitchId);
  cfg::Range64 sysPortRange;
  sysPortRange.minimum() = 2 * kSysPortBlockSize;
  sysPortRange.maximum() = 3 * kSysPortBlockSize;
  newNode.systemPortRanges()->systemPortRanges()->push_back(sysPortRange);
  newNode.loopbackIps() = {"2401:4385::8/128", "169.254.8.1/24"};
  newConfig.dsfNodes()->emplace(kNewNodeSwitchId, newNode);
  cfg::StaticRouteNoNextHops staticRoute;
  staticRoute.routerID() = 0;
  staticRoute.prefix() = "2001:db8:4385::/64";
  newConfig.staticRoutesToNull()->push_back(staticRoute);

  // While the FIB update of the commit's own routes is applied (the RIB
  // thread and the commit thread both still wait for it), hold the update
  // thread and queue a DSF update: the RIB thread gets to it before the
  // commit gets to the routes of the loopbacks.
  class Observer : public StateObserver {
   public:
    explicit Observer(std::function<void(const StateDelta&)> stateUpdatedFn)
        : stateUpdatedFn_(std::move(stateUpdatedFn)) {}
    void stateUpdated(const StateDelta& delta) override {
      stateUpdatedFn_(delta);
    }

   private:
    std::function<void(const StateDelta&)> stateUpdatedFn_;
  };
  folly::Baton<> holdReached;
  folly::Baton<> holdGo;
  Observer observer([&](const StateDelta& delta) {
    if (!findRoute<folly::IPAddressV6>(kRid, kStaticPrefix, delta.newState()) ||
        findRoute<folly::IPAddressV6>(kRid, kStaticPrefix, delta.oldState())) {
      return;
    }
    sw->updateStateNoCoalescing(
        "hold the update thread", [&](const auto& /*state*/) {
          holdReached.post();
          holdGo.wait();
          return std::shared_ptr<SwitchState>();
        });
    thriftHandler.patchCurrentStateJSONForPaths(
        std::make_unique<std::map<std::string, std::string>>(
            remoteNodeStatePatch()));
  });
  sw->registerStateObserver(&observer, "RibLockingTest");

  // Waited for twice, which a Baton does not allow after a timeout
  std::promise<void> commitDonePromise;
  auto commitDone = commitDonePromise.get_future();
  std::thread commit([&] {
    sw->applyConfig("commit", newConfig);
    commitDonePromise.set_value();
  });
  if (!holdReached.try_wait_for(kTimeout)) {
    failDeadlocked("the FIB update of the commit's routes was not applied");
  }
  // Also what gives the commit time to get to the routes of the loopbacks
  EXPECT_EQ(commitDone.wait_for(kSettle), std::future_status::timeout);
  holdGo.post();
  if (commitDone.wait_for(kTimeout) != std::future_status::ready) {
    failDeadlocked(
        "a state update that changes the RIB waits for a config commit that "
        "waits for the update thread");
  }
  commit.join();
  sw->unregisterStateObserver(&observer);

  // Neither was dropped
  auto state = waitForStateUpdates(sw);
  EXPECT_NE(findRoute<folly::IPAddressV6>(kRid, kStaticPrefix, state), nullptr);
  EXPECT_TRUE(ribHasRoute(sw, kNewNodeLoopback));
  EXPECT_NE(
      state->getRemoteInterfaces()->getNodeIf(InterfaceID(kRemoteSysPortId)),
      nullptr);
  EXPECT_TRUE(ribHasRoute(sw, kRemoteInterfacePrefix));
}
