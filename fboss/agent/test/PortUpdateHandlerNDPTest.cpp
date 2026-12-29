/*
 *  Copyright (c) 2004-present, Facebook, Inc.
 *  All rights reserved.
 *
 *  This source code is licensed under the BSD-style license found in the
 *  LICENSE file in the root directory of this source tree. An additional grant
 *  of patent rights can be found in the PATENTS file in the same directory.
 *
 */
#include <folly/synchronization/Baton.h>
#include <gflags/gflags.h>
#include <gtest/gtest.h>
#include <netinet/icmp6.h>

#include "fboss/agent/SwSwitch.h"
#include "fboss/agent/test/HwTestHandle.h"
#include "fboss/agent/test/TestUtils.h"

using namespace facebook::fboss;

namespace {

constexpr auto DESIRED_PEER_ADDRESS_IPV6 = "2401:db00:2110:3005::1/64";
constexpr auto DESIRED_PEER_ADDRESS_IPV6_2 = "2001:db8:100::2/64";
constexpr auto VLAN_ID = 100;
constexpr auto INTERFACE_ID = 100;
constexpr auto PORT_ID = 1;
constexpr auto PORT_ID_5 = 5;

cfg::SwitchConfig createVlanInterfaceConfig() {
  cfg::SwitchConfig config;
  config.switchSettings()->switchIdToSwitchInfo() = {
      std::make_pair(0, createSwitchInfo(cfg::SwitchType::NPU))};

  // Create a simpler VLAN setup with only one port
  config.vlans()->resize(1);
  *config.vlans()[0].name() = "TestVlan";
  *config.vlans()[0].id() = VLAN_ID;
  *config.vlans()[0].routable() = true;
  config.vlans()[0].intfID() = INTERFACE_ID;

  config.vlanPorts()->resize(1);
  config.ports()->resize(1);

  // Setup only one port for VLAN interface testing
  preparedMockPortConfig(config.ports()[0], PORT_ID);
  *config.ports()[0].routable() = true;
  *config.ports()[0].ingressVlan() = VLAN_ID;

  *config.vlanPorts()[0].vlanID() = VLAN_ID;
  *config.vlanPorts()[0].logicalPort() = PORT_ID;
  *config.vlanPorts()[0].spanningTreeState() =
      cfg::SpanningTreeState::FORWARDING;
  *config.vlanPorts()[0].emitTags() = 0;

  // Add VLAN interface configuration
  config.interfaces()->resize(1);
  *config.interfaces()[0].intfID() = INTERFACE_ID;
  *config.interfaces()[0].vlanID() = VLAN_ID;
  config.interfaces()[0].routerID() = 0;
  config.interfaces()[0].type() = cfg::InterfaceType::VLAN;
  config.interfaces()[0].name() = "VlanInterface100";
  config.interfaces()[0].mtu() = 1500;
  config.interfaces()[0].ipAddresses()->resize(1);
  config.interfaces()[0].ipAddresses()[0] = "2001:db8:100::1/64";

  // Configure Router Advertisement and desiredPeerAddressIPv6
  config.interfaces()[0].ndp() = cfg::NdpConfig();
  *config.interfaces()[0].ndp()->routerAdvertisementSeconds() = 30;
  config.interfaces()[0].desiredPeerAddressIPv6() = DESIRED_PEER_ADDRESS_IPV6_2;

  return config;
}

cfg::SwitchConfig createSystemPortInterfaceConfig() {
  auto config = testConfigA(cfg::SwitchType::VOQ);
  // Configure Router Advertisement and desiredPeerAddressIPv6
  XLOG(DBG2) << " config.interfaces()[0]: "
             << static_cast<int>(config.interfaces()[0].intfID().value());
  config.interfaces()[0].ndp() = cfg::NdpConfig();
  *config.interfaces()[0].ndp()->routerAdvertisementSeconds() = 30;
  config.interfaces()[0].desiredPeerAddressIPv6() = DESIRED_PEER_ADDRESS_IPV6;
  return config;
}

} // namespace
class PortUpdateHandlerNDPTest : public ::testing::Test {
 public:
  void SetUp() override {
    // Enable neighbor cache so that class id is set
    FLAGS_disable_neighbor_updates = false;
    FLAGS_ndp_static_neighbor = true;
  }

  std::unique_ptr<HwTestHandle> setupTestHandle(cfg::SwitchConfig config) {
    auto handle = createTestHandle(&config);
    sw_ = handle->getSw();
    sw_->initialConfigApplied(std::chrono::steady_clock::now());
    return handle;
  }

 protected:
  // Helper function to verify neighbor solicitation for a given interface and
  // target IP
  void verifyNeighborSolicitation(
      SwSwitch* sw,
      InterfaceID intfId,
      const std::string& expectedDesiredPeer,
      cfg::InterfaceType expectedType) {
    auto state = sw->getState();
    auto interfaces = state->getInterfaces();
    auto intf = interfaces->getNode(intfId);
    EXPECT_NE(intf, nullptr);

    // Verify interface type
    EXPECT_EQ(intf->getType(), expectedType);

    // For SYSTEM_PORT interfaces, verify system port ID
    if (expectedType == cfg::InterfaceType::SYSTEM_PORT) {
      EXPECT_TRUE(intf->getSystemPortID().has_value());
    }

    // Check if desiredPeerAddressIPv6 is configured
    auto desiredPeer = intf->getDesiredPeerAddressIPv6();
    EXPECT_TRUE(desiredPeer.has_value());
    EXPECT_EQ(desiredPeer.value(), expectedDesiredPeer);

    // Log the conditions that should trigger sendNdpSolicitationHelper
    auto desiredPeerAddressString = intf->getDesiredPeerAddressIPv6();
    // Use folly's built-in network parsing for CIDR notation
    auto cidrNetwork =
        folly::IPAddress::createNetwork(*desiredPeerAddressString, -1, false);
    auto targetIP = cidrNetwork.first.asV6();

    XLOG(INFO)
        << "verifyNeighborSolicitation: All conditions met - Router Advertisement enabled,"
        << "desiredPeerAddressIPv6 configured ("
        << intf->getDesiredPeerAddressIPv6().value()
        << "), interface associated with port. "
        << "sendNdpSolicitationHelper should be called.";

    // Verify that neighbor solicitation was sent by checking NDP cache
    XLOG(INFO)
        << "verifyNeighborSolicitation: Checking NDP cache for evidence on neighbor solicitation ";

    // Get all NDP entries from neighbor updater
    bool foundEntry = false;
    XLOG(DBG2) << "verify neighbor cache entry for " << targetIP.str();
    WITH_RETRIES({
      auto neighborCache =
          sw->getNeighborUpdater()->getNdpCacheDataForIntf().get();
      XLOG(DBG2) << "Neighbor cache size: " << neighborCache.size();
      auto cacheEntry = std::find_if(
          neighborCache.begin(),
          neighborCache.end(),
          [&targetIP](const auto& entry) {
            return entry.ip() == facebook::network::toBinaryAddress(targetIP);
          });
      XLOG(DBG2) << "NDP : " << targetIP.str();
      // verify neighbor cache entry and neighbor table entry
      EXPECT_EVENTUALLY_TRUE(cacheEntry != neighborCache.end());
      EXPECT_EVENTUALLY_TRUE(neighborCache.size() == 1);
      XLOG(DBG2) << "Neighbor entry matched";
      foundEntry = true;
      XLOG(DBG2) << "verifyNeighborSolicitation:foundEntry: " << foundEntry
                 << " neighborCache.size():" << neighborCache.size();
    });
    XLOG(DBG2) << "verifyNeighborSolicitation:foundEntry: " << foundEntry;
    if (foundEntry) {
      XLOG(INFO)
          << "verifyNeighborSolicitation: CONFIRMED - Neighbor solicitation was sent for "
          << targetIP.str() << " as evidenced by NeighborUpdatercache";
      auto maxNeighborProbes =
          sw->getNeighborUpdater()->getMaxNeighborProbes(intf->getID()).get();
      WITH_RETRIES({
        auto probesLeft = sw->getNeighborUpdater()
                              ->getProbesLeft(intf->getID(), targetIP)
                              .get();
        XLOG(DBG2) << "Total neighbor SolicitationHelper sent: "
                   << maxNeighborProbes - probesLeft;
        EXPECT_EVENTUALLY_GT(maxNeighborProbes - probesLeft, 4);
      });
    }
  }

  SwSwitch* sw_{};
};

class NdpResolvedDesiredPeerTest : public PortUpdateHandlerNDPTest {
 protected:
  static constexpr int kMaxNeighborProbes = 3;

  std::unique_ptr<HwTestHandle> setupResolvedPeer() {
    auto config = createVlanInterfaceConfig();
    config.maxNeighborProbes() = kMaxNeighborProbes;
    config.arpTimeoutSeconds() = 1;
    auto handle = setupTestHandle(config);
    sw_->linkStateChanged(PortID(PORT_ID), true, cfg::PortType::INTERFACE_PORT);
    waitForStateUpdates(sw_);
    waitForNeighborCacheThread(sw_);
    sw_->getNeighborUpdater()
        ->flushEntryForIntf(InterfaceID(INTERFACE_ID), peer())
        .get();
    waitForStateUpdates(sw_);
    receiveAdvertisement();
    auto nbr = programmedPeer();
    EXPECT_NE(nbr, nullptr);
    if (nbr) {
      EXPECT_FALSE(nbr->isPending());
      EXPECT_EQ(nbr->getMac(), peerMac());
    }
    return handle;
  }

  void receiveAdvertisement() {
    sw_->getNeighborUpdater()
        ->receivedNdpMineForIntf(
            InterfaceID(INTERFACE_ID),
            peer(),
            peerMac(),
            PortDescriptor(PortID(PORT_ID)),
            ICMPv6Type::ICMPV6_TYPE_NDP_NEIGHBOR_ADVERTISEMENT,
            ND_NA_FLAG_SOLICITED | ND_NA_FLAG_OVERRIDE)
        .get();
    waitForStateUpdates(sw_);
  }

  std::shared_ptr<NdpEntry> programmedPeer() {
    return sw_->getState()
        ->getInterfaces()
        ->getNode(InterfaceID(INTERFACE_ID))
        ->getNdpTable()
        ->getEntryIf(peer());
  }

  std::optional<NdpEntryThrift> cachedPeer() {
    auto cache = sw_->getNeighborUpdater()->getNdpCacheDataForIntf().get();
    auto entry = std::find_if(cache.begin(), cache.end(), [](auto& nbr) {
      return nbr.ip() == facebook::network::toBinaryAddress(peer());
    });
    return entry == cache.end() ? std::nullopt : std::make_optional(*entry);
  }

  void waitForProbeWindow() {
    auto done = std::make_shared<folly::Baton<>>();
    auto* evb = sw_->getNeighborCacheEvb();
    evb->runInEventBaseThread(
        [evb, done] { evb->runAfterDelay([done] { done->post(); }, 1000); });
    ASSERT_TRUE(done->try_wait_for(std::chrono::seconds(5)));
  }

  void waitForSlowRetries() {
    WITH_RETRIES_N_TIMED(50, std::chrono::milliseconds(100), {
      auto entry = cachedPeer();
      ASSERT_EVENTUALLY_TRUE(entry.has_value());
      EXPECT_EVENTUALLY_EQ(*entry->state(), "PROBE");
      EXPECT_EVENTUALLY_EQ(*entry->probesLeft(), 1);
    });
    waitForProbeWindow();
    auto entry = cachedPeer();
    ASSERT_TRUE(entry.has_value());
    ASSERT_EQ(*entry->state(), "PROBE");
    ASSERT_EQ(*entry->probesLeft(), 1);
  }

  void verifyPeerNotDemotedAtExhaustion() {
    WITH_RETRIES_N_TIMED(350, std::chrono::milliseconds(100), {
      auto entry = cachedPeer();
      ASSERT_EVENTUALLY_TRUE(entry.has_value());
      EXPECT_EVENTUALLY_EQ(*entry->state(), "PROBE");
      EXPECT_EVENTUALLY_EQ(*entry->probesLeft(), 0);
    });
    auto nbr = programmedPeer();
    ASSERT_NE(nbr, nullptr);
    EXPECT_FALSE(nbr->isPending());
    EXPECT_EQ(nbr->getMac(), peerMac());
  }

  static folly::IPAddressV6 peer() {
    return folly::IPAddressV6("2001:db8:100::2");
  }

  static folly::MacAddress peerMac() {
    return folly::MacAddress("02:00:00:00:00:01");
  }

 private:
  gflags::FlagSaver flagSaver_;
};

TEST_F(NdpResolvedDesiredPeerTest, FastProbingPreservesLinkUpDiscoveryBudget) {
  FLAGS_ndp_fast_gpu_neighbor_probing = true;
  FLAGS_ndp_demote_unresponsive_desired_peer = true;
  constexpr int kConfiguredBudget = 8;
  auto config = createVlanInterfaceConfig();
  config.maxNeighborProbes() = kConfiguredBudget;
  auto handle = setupTestHandle(config);
  sw_->linkStateChanged(PortID(PORT_ID), true, cfg::PortType::INTERFACE_PORT);
  waitForStateUpdates(sw_);
  waitForNeighborCacheThread(sw_);
  ASSERT_TRUE(sw_->hasQualifiedConfiguredDesiredPeer(
      InterfaceID(INTERFACE_ID), peer()));

  WITH_RETRIES_N_TIMED(100, std::chrono::milliseconds(100), {
    auto entry = cachedPeer();
    ASSERT_EVENTUALLY_TRUE(entry.has_value());
    EXPECT_EVENTUALLY_EQ(*entry->state(), "INCOMPLETE");
    EXPECT_EVENTUALLY_EQ(*entry->maxNeighborProbes(), kConfiguredBudget);
    EXPECT_EVENTUALLY_LE(*entry->probesLeft(), kConfiguredBudget - 6);
  });
}

TEST_F(NdpResolvedDesiredPeerTest, FastProbingCapsBudgetWithOrWithoutDemotion) {
  FLAGS_ndp_fast_gpu_neighbor_probing = true;
  constexpr int kConfiguredBudget = 8;
  constexpr int kExpectedProbesAfterFirstProbe = 4;
  for (bool demotionEnabled : {false, true}) {
    SCOPED_TRACE(demotionEnabled);
    FLAGS_ndp_demote_unresponsive_desired_peer = demotionEnabled;
    auto config = createVlanInterfaceConfig();
    config.maxNeighborProbes() = kConfiguredBudget;
    config.arpTimeoutSeconds() = 1;
    auto handle = setupTestHandle(config);
    sw_->linkStateChanged(PortID(PORT_ID), true, cfg::PortType::INTERFACE_PORT);
    waitForStateUpdates(sw_);
    waitForNeighborCacheThread(sw_);
    ASSERT_TRUE(sw_->hasQualifiedConfiguredDesiredPeer(
        InterfaceID(INTERFACE_ID), peer()));
    receiveAdvertisement();

    WITH_RETRIES_N_TIMED(60, std::chrono::milliseconds(50), {
      auto entry = cachedPeer();
      ASSERT_EVENTUALLY_TRUE(entry.has_value());
      EXPECT_EVENTUALLY_EQ(*entry->state(), "PROBE");
      EXPECT_EVENTUALLY_EQ(
          *entry->probesLeft(), kExpectedProbesAfterFirstProbe);
    });
  }
}

class NdpReachableTimeoutTest : public NdpResolvedDesiredPeerTest {
 protected:
  std::unique_ptr<HwTestHandle> setupPeerWithDefaultTimers() {
    auto handle = setupTestHandle(createVlanInterfaceConfig());
    sw_->linkStateChanged(PortID(PORT_ID), true, cfg::PortType::INTERFACE_PORT);
    waitForStateUpdates(sw_);
    waitForNeighborCacheThread(sw_);
    return handle;
  }
};

TEST_F(NdpReachableTimeoutTest, FastProbingDemotesSilentPeer) {
  constexpr auto kMaxReachableLifetime = std::chrono::milliseconds(4500);
  constexpr int kMaxUnicastProbes = 5;
  constexpr auto kProbeWindow = std::chrono::seconds(1);
  constexpr auto kSchedulingSlack = std::chrono::seconds(5);
  constexpr auto kDemotionBudget = kMaxReachableLifetime +
      kMaxUnicastProbes * kProbeWindow + kSchedulingSlack;
  constexpr auto kPollInterval = std::chrono::milliseconds(100);
  // The first retry attempt polls immediately, without waiting an interval.
  constexpr int kMaxAttempts = kDemotionBudget / kPollInterval + 1;

  FLAGS_ndp_fast_gpu_neighbor_probing = true;
  FLAGS_ndp_demote_unresponsive_desired_peer = true;
  auto handle = setupPeerWithDefaultTimers();

  const auto start = std::chrono::steady_clock::now();
  receiveAdvertisement();
  auto entry = cachedPeer();
  ASSERT_TRUE(entry.has_value());
  ASSERT_EQ(*entry->state(), "REACHABLE");
  EXPECT_GT(*entry->ttl(), 0);
  EXPECT_LE(*entry->ttl(), kMaxReachableLifetime.count());

  WITH_RETRIES_N_TIMED(kMaxAttempts, kPollInterval, {
    auto cached = cachedPeer();
    ASSERT_EVENTUALLY_TRUE(cached.has_value());
    EXPECT_EVENTUALLY_EQ(*cached->state(), "INCOMPLETE");
    auto programmed = programmedPeer();
    ASSERT_EVENTUALLY_NE(programmed, nullptr);
    EXPECT_EVENTUALLY_TRUE(programmed->isPending());
  });
  const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
      std::chrono::steady_clock::now() - start);
  RecordProperty("demotion_latency_ms", static_cast<int>(elapsed.count()));
  EXPECT_LT(elapsed, kDemotionBudget);
}

TEST_F(NdpReachableTimeoutTest, DisabledFastProbingKeepsReachableTimeout) {
  FLAGS_ndp_fast_gpu_neighbor_probing = false;
  FLAGS_ndp_demote_unresponsive_desired_peer = true;
  auto handle = setupPeerWithDefaultTimers();
  receiveAdvertisement();

  auto entry = cachedPeer();
  ASSERT_TRUE(entry.has_value());
  ASSERT_EQ(*entry->state(), "REACHABLE");
  EXPECT_GT(*entry->ttl(), 29000);
  EXPECT_LE(*entry->ttl(), 90000);
  CHECK_HOLDS_FOR_DURATION(std::chrono::seconds(10), [&] {
    auto cached = cachedPeer();
    auto programmed = programmedPeer();
    return cached && *cached->state() == "REACHABLE" && programmed &&
        !programmed->isPending();
  });
}

TEST_F(NdpResolvedDesiredPeerTest, ReachableAfterFirstUnansweredProbe) {
  FLAGS_ndp_demote_unresponsive_desired_peer = true;
  auto handle = setupResolvedPeer();
  WITH_RETRIES_N_TIMED(50, std::chrono::milliseconds(100), {
    auto entry = cachedPeer();
    ASSERT_EVENTUALLY_TRUE(entry.has_value());
    EXPECT_EVENTUALLY_NE(*entry->state(), "REACHABLE");
    EXPECT_EVENTUALLY_EQ(*entry->probesLeft(), kMaxNeighborProbes - 1);
  });
  waitForStateUpdates(sw_);
  auto entry = cachedPeer();
  ASSERT_TRUE(entry.has_value());
  EXPECT_EQ(*entry->state(), "PROBE");
  EXPECT_EQ(*entry->probesLeft(), kMaxNeighborProbes - 1);
  auto nbr = programmedPeer();
  ASSERT_NE(nbr, nullptr);
  EXPECT_EQ(nbr->getState(), NeighborState::REACHABLE);
  EXPECT_EQ(nbr->getMac(), peerMac());
  EXPECT_EQ(nbr->getPort(), PortDescriptor(PortID(PORT_ID)));
}

TEST_F(NdpResolvedDesiredPeerTest, UnresponsivePeerMarkedPending) {
  FLAGS_ndp_demote_unresponsive_desired_peer = true;
  auto handle = setupResolvedPeer();
  // Reachable lifetime is at most 1.5s, then legacy probes run at 1s intervals.
  WITH_RETRIES_N_TIMED(50, std::chrono::milliseconds(100), {
    auto entry = cachedPeer();
    ASSERT_EVENTUALLY_TRUE(entry.has_value());
    EXPECT_EVENTUALLY_EQ(*entry->state(), "INCOMPLETE");
    auto nbr = programmedPeer();
    ASSERT_EVENTUALLY_NE(nbr, nullptr);
    EXPECT_EVENTUALLY_TRUE(nbr->isPending());
  });

  // The peer answers again: it is programmed reachable with its MAC.
  receiveAdvertisement();
  auto nbr = programmedPeer();
  ASSERT_NE(nbr, nullptr);
  EXPECT_FALSE(nbr->isPending());
  EXPECT_EQ(nbr->getMac(), peerMac());
  auto entry = cachedPeer();
  ASSERT_TRUE(entry.has_value());
  EXPECT_EQ(*entry->state(), "REACHABLE");
  EXPECT_EQ(*entry->probesLeft(), kMaxNeighborProbes);
}

TEST_F(NdpResolvedDesiredPeerTest, DisabledDemotionKeepsPeerReachable) {
  FLAGS_ndp_demote_unresponsive_desired_peer = false;
  auto handle = setupResolvedPeer();
  // Wait until the probes are exhausted and slow retries started.
  WITH_RETRIES_N_TIMED(50, std::chrono::milliseconds(100), {
    auto entry = cachedPeer();
    ASSERT_EVENTUALLY_TRUE(entry.has_value());
    EXPECT_EVENTUALLY_EQ(*entry->state(), "PROBE");
    EXPECT_EVENTUALLY_EQ(*entry->probesLeft(), 1);
  });
  waitForProbeWindow();
  auto nbr = programmedPeer();
  ASSERT_NE(nbr, nullptr);
  EXPECT_FALSE(nbr->isPending());
  EXPECT_EQ(nbr->getMac(), peerMac());
}

TEST_F(NdpResolvedDesiredPeerTest, StaticNeighborsDisabledAfterSlowRetries) {
  FLAGS_ndp_demote_unresponsive_desired_peer = false;
  auto handle = setupResolvedPeer();
  waitForSlowRetries();
  ASSERT_FALSE(HasFatalFailure());

  sw_->getNeighborCacheEvb()->runInEventBaseThreadAndWait([] {
    FLAGS_ndp_static_neighbor = false;
    FLAGS_ndp_demote_unresponsive_desired_peer = true;
  });
  verifyPeerNotDemotedAtExhaustion();
}

TEST_F(NdpResolvedDesiredPeerTest, DesiredPeerChangedAfterSlowRetries) {
  FLAGS_ndp_demote_unresponsive_desired_peer = false;
  auto handle = setupResolvedPeer();
  waitForSlowRetries();
  ASSERT_FALSE(HasFatalFailure());

  auto config = createVlanInterfaceConfig();
  config.maxNeighborProbes() = kMaxNeighborProbes;
  config.arpTimeoutSeconds() = 1;
  config.interfaces()[0].desiredPeerAddressIPv6() = "2001:db8:100::3/64";
  sw_->applyConfig("Change desired peer", config);
  waitForStateUpdates(sw_);
  waitForNeighborCacheThread(sw_);
  ASSERT_FALSE(sw_->hasQualifiedConfiguredDesiredPeer(
      InterfaceID(INTERFACE_ID), peer()));
  sw_->getNeighborCacheEvb()->runInEventBaseThreadAndWait(
      [] { FLAGS_ndp_demote_unresponsive_desired_peer = true; });
  verifyPeerNotDemotedAtExhaustion();
}

TEST_F(NdpResolvedDesiredPeerTest, NonDesiredPeerNotMarkedPending) {
  FLAGS_ndp_demote_unresponsive_desired_peer = true;
  auto config = createVlanInterfaceConfig();
  config.maxNeighborProbes() = kMaxNeighborProbes;
  config.arpTimeoutSeconds() = 1;
  config.interfaces()[0].desiredPeerAddressIPv6().reset();
  auto handle = setupTestHandle(config);
  sw_->linkStateChanged(PortID(PORT_ID), true, cfg::PortType::INTERFACE_PORT);
  waitForStateUpdates(sw_);
  waitForNeighborCacheThread(sw_);
  receiveAdvertisement();
  ASSERT_NE(programmedPeer(), nullptr);
  // Without a desired peer the entry expires and is flushed, never pending.
  // Reachable lifetime is at most 1.5s, then 3 legacy probes at 1s each.
  WITH_RETRIES_N_TIMED(100, std::chrono::milliseconds(100), {
    auto nbr = programmedPeer();
    if (nbr) {
      EXPECT_FALSE(nbr->isPending());
    }
    EXPECT_EVENTUALLY_EQ(nbr, nullptr);
  });
}

TEST_F(NdpResolvedDesiredPeerTest, FastProbingPreservesSmallerUnicastBudget) {
  FLAGS_ndp_fast_gpu_neighbor_probing = true;
  FLAGS_ndp_demote_unresponsive_desired_peer = true;
  auto handle = setupResolvedPeer();
  ASSERT_TRUE(sw_->hasQualifiedConfiguredDesiredPeer(
      InterfaceID(INTERFACE_ID), peer()));

  WITH_RETRIES_N_TIMED(25, std::chrono::milliseconds(100), {
    auto entry = cachedPeer();
    ASSERT_EVENTUALLY_TRUE(entry.has_value());
    EXPECT_EVENTUALLY_EQ(*entry->state(), "PROBE");
    EXPECT_EVENTUALLY_EQ(*entry->probesLeft(), kMaxNeighborProbes - 1);
  });
}

class FastGpuNdpTest : public PortUpdateHandlerNDPTest {
 protected:
  static constexpr int kConfiguredMaxNeighborProbes = 20;

  void SetUp() override {
    PortUpdateHandlerNDPTest::SetUp();
    FLAGS_ndp_fast_gpu_neighbor_probing = true;
    FLAGS_max_punt_neighbor_probes = 0;
  }

  std::unique_ptr<HwTestHandle> setupPendingNeighbor(
      const folly::IPAddressV6& ip) {
    auto config = createVlanInterfaceConfig();
    config.maxNeighborProbes() = kConfiguredMaxNeighborProbes;
    config.interfaces()[0].ipAddresses()->emplace_back("10.0.0.1/24");
    auto handle = setupTestHandle(config);
    sw_->linkStateChanged(PortID(PORT_ID), true, cfg::PortType::INTERFACE_PORT);
    waitForStateUpdates(sw_);
    waitForNeighborCacheThread(sw_);
    sw_->getNeighborUpdater()
        ->flushEntryForIntf(InterfaceID(INTERFACE_ID), ip)
        .get();
    sw_->getNeighborUpdater()
        ->resolveNdpForIntf(InterfaceID(INTERFACE_ID), ip, PortID(PORT_ID))
        .get();
    return handle;
  }

  void verifyPendingBudget(
      const auto& entries,
      const auto& ip,
      int expectedMaxProbes) {
    const auto entry =
        std::find_if(entries.begin(), entries.end(), [&](const auto& nbr) {
          return nbr.ip() == facebook::network::toBinaryAddress(ip);
        });
    ASSERT_NE(entry, entries.end());
    EXPECT_EQ(*entry->state(), "INCOMPLETE");
    EXPECT_EQ(*entry->maxNeighborProbes(), expectedMaxProbes);
    EXPECT_LT(*entry->probesLeft(), expectedMaxProbes);
  }

  void verifyNdpPendingBudget(
      const folly::IPAddressV6& ip,
      int expectedMaxProbes) {
    verifyPendingBudget(
        sw_->getNeighborUpdater()->getNdpCacheDataForIntf().get(),
        ip,
        expectedMaxProbes);
  }

 private:
  gflags::FlagSaver flagSaver_;
};

TEST_F(FastGpuNdpTest, DisabledFeaturePreservesProbeBudget) {
  FLAGS_ndp_fast_gpu_neighbor_probing = false;
  const folly::IPAddressV6 peer("2001:db8:100::2");
  auto handle = setupPendingNeighbor(peer);
  verifyNdpPendingBudget(peer, kConfiguredMaxNeighborProbes);
}

TEST_F(FastGpuNdpTest, DisabledStaticNeighborsPreservesProbeBudget) {
  FLAGS_ndp_static_neighbor = false;
  const folly::IPAddressV6 peer("2001:db8:100::2");
  auto handle = setupPendingNeighbor(peer);
  verifyNdpPendingBudget(peer, kConfiguredMaxNeighborProbes);
}

TEST_F(FastGpuNdpTest, NonGpuNeighborPreservesProbeBudget) {
  const folly::IPAddressV6 nonPeer("2001:db8:100::3");
  auto handle = setupPendingNeighbor(nonPeer);
  verifyNdpPendingBudget(nonPeer, kConfiguredMaxNeighborProbes);
}

TEST_F(FastGpuNdpTest, Ipv4NeighborPreservesProbeBudget) {
  const folly::IPAddressV6 peer("2001:db8:100::2");
  auto handle = setupPendingNeighbor(peer);
  const folly::IPAddressV4 ip("10.0.0.2");
  auto* updater = sw_->getNeighborUpdater();
  updater->sentArpRequestForIntf(InterfaceID(INTERFACE_ID), ip).get();
  verifyPendingBudget(
      updater->getArpCacheDataForIntf().get(),
      ip,
      kConfiguredMaxNeighborProbes);
}

// Test that NDP solicitation is NOT called when desiredPeerAddressIPv6 is
// missing
TEST_F(PortUpdateHandlerNDPTest, VlanInterfaceNoDesiredPeer) {
  auto config = createVlanInterfaceConfig();
  // Remove desiredPeerAddressIPv6
  config.interfaces()[0].desiredPeerAddressIPv6().reset();

  auto handle = setupTestHandle(config);

  // Initially set port to DOWN
  sw_->linkStateChanged(PortID(PORT_ID), false, cfg::PortType::INTERFACE_PORT);

  // Bring port UP - should NOT trigger NDP solicitation due to missing
  // desiredPeerAddressIPv6
  sw_->linkStateChanged(PortID(PORT_ID), true, cfg::PortType::INTERFACE_PORT);

  // Verify interface exists but lacks desiredPeerAddressIPv6
  auto state = sw_->getState();
  auto interfaces = state->getInterfaces();
  auto intf = interfaces->getNode(InterfaceID(100));
  EXPECT_NE(intf, nullptr);

  // Verify desiredPeerAddressIPv6 is not set
  auto desiredPeer = intf->getDesiredPeerAddressIPv6();
  EXPECT_FALSE(desiredPeer.has_value());
}

// Test VLAN interface handling
TEST_F(PortUpdateHandlerNDPTest, VlanInterfacePortUp) {
  auto config = createVlanInterfaceConfig();
  // The port enable during initial config apply also triggers handlePortUp,
  // so configure desiredPeerAddressIPv6 only once the port is DOWN.
  config.interfaces()[0].desiredPeerAddressIPv6().reset();
  auto handle = setupTestHandle(config);

  // Initially set port to DOWN
  sw_->linkStateChanged(PortID(PORT_ID), false, cfg::PortType::INTERFACE_PORT);
  config.interfaces()[0].desiredPeerAddressIPv6() = DESIRED_PEER_ADDRESS_IPV6_2;
  sw_->applyConfig("Add desiredPeerAddressIPv6", config);
  waitForStateUpdates(sw_);
  waitForNeighborCacheThread(sw_);
  {
    auto neighborCache =
        sw_->getNeighborUpdater()->getNdpCacheDataForIntf().get();
    EXPECT_EQ(neighborCache.size(), 0);
  }
  // Bring port UP
  sw_->linkStateChanged(PortID(PORT_ID), true, cfg::PortType::INTERFACE_PORT);

  // Verify behavior based on current implementation
  verifyNeighborSolicitation(
      sw_,
      InterfaceID(INTERFACE_ID),
      DESIRED_PEER_ADDRESS_IPV6_2,
      cfg::InterfaceType::VLAN);
}

TEST_F(PortUpdateHandlerNDPTest, SlowRetriesOnlyForDesiredPeer) {
  auto config = createVlanInterfaceConfig();
  *config.maxNeighborProbes() = 2;
  auto handle = setupTestHandle(config);
  sw_->linkStateChanged(PortID(PORT_ID), true, cfg::PortType::INTERFACE_PORT);
  waitForStateUpdates(sw_);
  auto peer = folly::IPAddressV6("2001:db8:100::2");
  auto nonPeer = folly::IPAddressV6("2001:db8:100::3");
  auto inCache = [&](const folly::IPAddressV6& ip) {
    auto entries = sw_->getNeighborUpdater()->getNdpCacheDataForIntf().get();
    return std::any_of(entries.begin(), entries.end(), [&](const auto& entry) {
      return entry.ip() == facebook::network::toBinaryAddress(ip);
    });
  };

  sw_->getNeighborUpdater()
      ->resolveNdpForIntf(InterfaceID(INTERFACE_ID), nonPeer, PortID(PORT_ID))
      .get();
  EXPECT_TRUE(inCache(nonPeer));

  WITH_RETRIES_N(10, { EXPECT_EVENTUALLY_FALSE(inCache(nonPeer)); });
  EXPECT_TRUE(inCache(peer));
}

// Test port UP but interface operationally DOWN
TEST_F(PortUpdateHandlerNDPTest, VlanUpInterfaceDown) {
  auto config = createVlanInterfaceConfig();
  auto handle = setupTestHandle(config);

  // Initially set port to DOWN and also disable it administratively
  sw_->linkStateChanged(PortID(PORT_ID), false, cfg::PortType::INTERFACE_PORT);

  // Update state to disable port administratively
  auto updateFn = [](const std::shared_ptr<SwitchState>& state) {
    auto newState = state->clone();
    auto port =
        newState->getPorts()->getNode(PortID(PORT_ID))->modify(&newState);
    port->setAdminState(cfg::PortState::DISABLED);
    return newState;
  };
  sw_->updateState("Disable port admin", updateFn);

  // Bring port UP operationally, but it's still disabled administratively
  sw_->linkStateChanged(PortID(PORT_ID), true, cfg::PortType::INTERFACE_PORT);
}

// Unit tests for system port interface handling
// Test SYSTEM_PORT interface handling
TEST_F(PortUpdateHandlerNDPTest, SystemPortInterfacePortUp) {
  auto config = createSystemPortInterfaceConfig();
  auto handle = setupTestHandle(config);

  // Initially set port to DOWN
  sw_->linkStateChanged(
      PortID(PORT_ID_5), false, cfg::PortType::INTERFACE_PORT);

  // Bring port UP - should trigger NDP solicitation for SYSTEM_PORT interface
  sw_->linkStateChanged(PortID(PORT_ID_5), true, cfg::PortType::INTERFACE_PORT);

  verifyNeighborSolicitation(
      sw_,
      InterfaceID(5),
      DESIRED_PEER_ADDRESS_IPV6,
      cfg::InterfaceType::SYSTEM_PORT);
}

TEST_F(PortUpdateHandlerNDPTest, SystemPortInterfaceUpdate) {
  auto config = testConfigA(cfg::SwitchType::VOQ);
  auto handle = setupTestHandle(config);

  { // Verify behavior based on current implementation
    auto state = sw_->getState();
    auto interfaces = state->getInterfaces();
    auto intf = interfaces->getNode(InterfaceID(5));
    EXPECT_NE(intf, nullptr);

    // For SYSTEM_PORT interfaces, verify configuration
    EXPECT_EQ(intf->getType(), cfg::InterfaceType::SYSTEM_PORT);
    EXPECT_TRUE(intf->getSystemPortID().has_value());

    // Check if desiredPeerAddressIPv6 is not configured
    auto desiredPeer = intf->getDesiredPeerAddressIPv6();
    EXPECT_FALSE(desiredPeer.has_value());
  }
  // set port to DOWN
  sw_->linkStateChanged(
      PortID(PORT_ID_5), false, cfg::PortType::INTERFACE_PORT);
  // update desiredPeerAddressIPv6
  config.interfaces()[0].desiredPeerAddressIPv6() = DESIRED_PEER_ADDRESS_IPV6;

  sw_->applyConfig("applyConfig", config);
  // Bring port UP - should trigger NDP solicitation for SYSTEM_PORT interface
  sw_->linkStateChanged(PortID(PORT_ID_5), true, cfg::PortType::INTERFACE_PORT);

  // verify
  verifyNeighborSolicitation(
      sw_,
      InterfaceID(5),
      DESIRED_PEER_ADDRESS_IPV6,
      cfg::InterfaceType::SYSTEM_PORT);
}
