// Copyright (c) Meta Platforms, Inc. and affiliates.

#include "fboss/agent/ApplyThriftConfig.h"
#include "fboss/agent/FbossError.h"
#include "fboss/agent/hw/mock/MockPlatform.h"
#include "fboss/agent/state/IsolationGroup.h"
#include "fboss/agent/state/Port.h"
#include "fboss/agent/state/SwitchState.h"
#include "fboss/agent/test/TestUtils.h"

#include <gtest/gtest.h>

#include <set>

using namespace facebook::fboss;
using std::make_shared;

namespace {

HwSwitchMatcher scope() {
  return HwSwitchMatcher{std::unordered_set<SwitchID>{SwitchID(0)}};
}

constexpr auto kGroupName = "isolationGroup";

cfg::IsolationGroup makeIsolationGroup(const std::set<int32_t>& memberPorts) {
  cfg::IsolationGroup group;
  group.type() = cfg::IsolationGroupType::PORT;
  group.memberPorts() = memberPorts;
  return group;
}

// Four ports: port 1 is the ingress port, 2-4 are candidate members.
std::shared_ptr<SwitchState> makeFourPortState() {
  auto state = make_shared<SwitchState>();
  for (int i = 1; i <= 4; ++i) {
    registerPort(state, PortID(i), folly::to<std::string>("port", i), scope());
  }
  return state;
}

void setAsicType(cfg::SwitchConfig& config, cfg::AsicType asicType) {
  config.switchSettings()->switchIdToSwitchInfo() = {
      {0, createSwitchInfo(cfg::SwitchType::NPU, asicType)}};
}

cfg::SwitchConfig makeFourPortConfig() {
  cfg::SwitchConfig config;
  config.ports()->resize(4);
  for (int i = 0; i < 4; ++i) {
    preparedMockPortConfig(config.ports()[i], i + 1);
  }
  return config;
}

} // namespace

// A group lands in the SwitchState map and the referencing port records its
// name.
TEST(IsolationGroupTest, resolveOntoPort) {
  auto platform = createMockPlatform();
  auto stateV0 = makeFourPortState();

  auto config = makeFourPortConfig();
  config.isolationGroups() = {{kGroupName, makeIsolationGroup({2, 3, 4})}};
  config.ports()[0].isolationGroup() = kGroupName;

  auto stateV1 = publishAndApplyConfig(stateV0, &config, platform.get());
  ASSERT_NE(nullptr, stateV1);

  auto port = stateV1->getPorts()->getNodeIf(PortID(1));
  ASSERT_NE(nullptr, port);
  ASSERT_TRUE(port->getIsolationGroup().has_value());
  EXPECT_EQ(*port->getIsolationGroup(), kGroupName);

  auto groups = stateV1->getIsolationGroups();
  ASSERT_NE(nullptr, groups);
  auto node = groups->getNodeIf(kGroupName);
  ASSERT_NE(nullptr, node);
  EXPECT_EQ(node->getID(), kGroupName);
  EXPECT_EQ(node->getType(), cfg::IsolationGroupType::PORT);
  EXPECT_EQ(node->getMemberPorts(), std::set<int32_t>({2, 3, 4}));

  // Ports that do not reference the group are unaffected.
  EXPECT_FALSE(stateV1->getPorts()
                   ->getNodeIf(PortID(2))
                   ->getIsolationGroup()
                   .has_value());
}

// One group may be referenced by more than one port.
TEST(IsolationGroupTest, sharedByMultiplePorts) {
  auto platform = createMockPlatform();
  auto stateV0 = makeFourPortState();

  auto config = makeFourPortConfig();
  config.isolationGroups() = {{kGroupName, makeIsolationGroup({4})}};
  config.ports()[0].isolationGroup() = kGroupName;
  config.ports()[1].isolationGroup() = kGroupName;

  auto stateV1 = publishAndApplyConfig(stateV0, &config, platform.get());
  ASSERT_NE(nullptr, stateV1);
  EXPECT_EQ(
      *stateV1->getPorts()->getNodeIf(PortID(1))->getIsolationGroup(),
      kGroupName);
  EXPECT_EQ(
      *stateV1->getPorts()->getNodeIf(PortID(2))->getIsolationGroup(),
      kGroupName);
  EXPECT_EQ(stateV1->getIsolationGroups()->numNodes(), 1);
}

// Clearing a port's reference drops it from the Port node.
TEST(IsolationGroupTest, unconfigureClearsPort) {
  auto platform = createMockPlatform();
  auto stateV0 = makeFourPortState();

  auto config = makeFourPortConfig();
  config.isolationGroups() = {{kGroupName, makeIsolationGroup({2, 3, 4})}};
  config.ports()[0].isolationGroup() = kGroupName;

  auto stateV1 = publishAndApplyConfig(stateV0, &config, platform.get());
  ASSERT_NE(nullptr, stateV1);
  ASSERT_TRUE(stateV1->getPorts()
                  ->getNodeIf(PortID(1))
                  ->getIsolationGroup()
                  .has_value());

  config.ports()[0].isolationGroup().reset();
  auto stateV2 = publishAndApplyConfig(stateV1, &config, platform.get());
  ASSERT_NE(nullptr, stateV2);
  EXPECT_FALSE(stateV2->getPorts()
                   ->getNodeIf(PortID(1))
                   ->getIsolationGroup()
                   .has_value());
  // The group itself survives; only the reference went away.
  EXPECT_NE(nullptr, stateV2->getIsolationGroups()->getNodeIf(kGroupName));
}

// Removing the groups from config empties the map.
TEST(IsolationGroupTest, removeGroups) {
  auto platform = createMockPlatform();
  auto stateV0 = makeFourPortState();

  auto config = makeFourPortConfig();
  config.isolationGroups() = {{kGroupName, makeIsolationGroup({2, 3, 4})}};

  auto stateV1 = publishAndApplyConfig(stateV0, &config, platform.get());
  ASSERT_NE(nullptr, stateV1);
  EXPECT_EQ(stateV1->getIsolationGroups()->numNodes(), 1);

  config.isolationGroups().reset();
  auto stateV2 = publishAndApplyConfig(stateV1, &config, platform.get());
  ASSERT_NE(nullptr, stateV2);
  EXPECT_EQ(stateV2->getIsolationGroups()->numNodes(), 0);
}

// Changing membership produces a new state, so the delta reaches hardware even
// though no Port node changed.
TEST(IsolationGroupTest, membershipChangeIsAStateChange) {
  auto platform = createMockPlatform();
  auto stateV0 = makeFourPortState();

  auto config = makeFourPortConfig();
  config.isolationGroups() = {{kGroupName, makeIsolationGroup({2, 3})}};
  config.ports()[0].isolationGroup() = kGroupName;

  auto stateV1 = publishAndApplyConfig(stateV0, &config, platform.get());
  ASSERT_NE(nullptr, stateV1);

  config.isolationGroups() = {{kGroupName, makeIsolationGroup({2, 3, 4})}};
  auto stateV2 = publishAndApplyConfig(stateV1, &config, platform.get());
  ASSERT_NE(nullptr, stateV2);
  EXPECT_EQ(
      stateV2->getIsolationGroups()->getNodeIf(kGroupName)->getMemberPorts(),
      std::set<int32_t>({2, 3, 4}));
  // The port's reference is by name, so the Port node itself is untouched.
  EXPECT_EQ(
      stateV1->getPorts()->getNodeIf(PortID(1)),
      stateV2->getPorts()->getNodeIf(PortID(1)));
}

/*
 * The intended model: one group holds every port in an isolation domain, and
 * is then attached to whichever of those ports should be isolated. So a port
 * may be a member of the group it references, and that must be accepted or the
 * shared-group model cannot be expressed.
 */
TEST(IsolationGroupTest, selfMembershipAllowed) {
  auto platform = createMockPlatform();
  auto stateV0 = makeFourPortState();

  auto config = makeFourPortConfig();
  // One group holding all four downlinks...
  config.isolationGroups() = {{kGroupName, makeIsolationGroup({1, 2, 3, 4})}};
  // ...attached selectively to two of them.
  config.ports()[0].isolationGroup() = kGroupName;
  config.ports()[2].isolationGroup() = kGroupName;

  auto stateV1 = publishAndApplyConfig(stateV0, &config, platform.get());
  ASSERT_NE(nullptr, stateV1);
  EXPECT_EQ(
      *stateV1->getPorts()->getNodeIf(PortID(1))->getIsolationGroup(),
      kGroupName);
  EXPECT_EQ(
      *stateV1->getPorts()->getNodeIf(PortID(3))->getIsolationGroup(),
      kGroupName);
  EXPECT_FALSE(stateV1->getPorts()
                   ->getNodeIf(PortID(2))
                   ->getIsolationGroup()
                   .has_value());
  EXPECT_EQ(
      stateV1->getIsolationGroups()->getNodeIf(kGroupName)->getMemberPorts(),
      std::set<int32_t>({1, 2, 3, 4}));
}

// A port referencing a group that was never declared is a config error.
TEST(IsolationGroupTest, undeclaredGroupRejected) {
  auto platform = createMockPlatform();
  auto stateV0 = makeFourPortState();

  auto config = makeFourPortConfig();
  config.ports()[0].isolationGroup() = "noSuchGroup";

  EXPECT_THROW(
      publishAndApplyConfig(stateV0, &config, platform.get()), FbossError);
}

// A member port that is not in the port map is a config error.
TEST(IsolationGroupTest, unknownMemberPortRejected) {
  auto platform = createMockPlatform();
  auto stateV0 = makeFourPortState();

  auto config = makeFourPortConfig();
  config.isolationGroups() = {{kGroupName, makeIsolationGroup({2, 99})}};

  EXPECT_THROW(
      publishAndApplyConfig(stateV0, &config, platform.get()), FbossError);
}

// Only interface ports can be isolation group members.
TEST(IsolationGroupTest, nonInterfaceMemberRejected) {
  auto platform = createMockPlatform();
  auto stateV0 = makeFourPortState();

  auto config = makeFourPortConfig();
  config.ports()[1].portType() = cfg::PortType::MANAGEMENT_PORT;
  auto stateV1 = publishAndApplyConfig(stateV0, &config, platform.get());
  ASSERT_NE(nullptr, stateV1);

  config.isolationGroups() = {{kGroupName, makeIsolationGroup({2})}};
  EXPECT_THROW(
      publishAndApplyConfig(stateV1, &config, platform.get()), FbossError);
}

// Only interface ports can attach an isolation group.
TEST(IsolationGroupTest, nonInterfaceAttachRejected) {
  auto platform = createMockPlatform();
  auto stateV0 = makeFourPortState();

  auto config = makeFourPortConfig();
  config.ports()[0].portType() = cfg::PortType::MANAGEMENT_PORT;
  config.isolationGroups() = {{kGroupName, makeIsolationGroup({2})}};
  auto stateV1 = publishAndApplyConfig(stateV0, &config, platform.get());
  ASSERT_NE(nullptr, stateV1);

  config.ports()[0].isolationGroup() = kGroupName;
  EXPECT_THROW(
      publishAndApplyConfig(stateV1, &config, platform.get()), FbossError);
}

/*
 * On an ASIC that cannot program isolation groups, attaching one is rejected at
 * config time rather than accepted and silently not honoured by hardware.
 */
TEST(IsolationGroupTest, unsupportedAsicRejected) {
  auto platform = createMockPlatform();
  auto stateV0 = makeFourPortState();

  auto config = makeFourPortConfig();
  setAsicType(config, cfg::AsicType::ASIC_TYPE_TOMAHAWK4);
  config.isolationGroups() = {{kGroupName, makeIsolationGroup({2, 3, 4})}};
  config.ports()[0].isolationGroup() = kGroupName;

  EXPECT_THROW(
      publishAndApplyConfig(stateV0, &config, platform.get()), FbossError);
}

// A declared group is programmed even if no port attaches it, so it is
// rejected on an ASIC that cannot program it.
TEST(IsolationGroupTest, unattachedGroupRejectedOnUnsupportedAsic) {
  auto platform = createMockPlatform();
  auto stateV0 = makeFourPortState();

  auto config = makeFourPortConfig();
  setAsicType(config, cfg::AsicType::ASIC_TYPE_TOMAHAWK4);
  config.isolationGroups() = {{kGroupName, makeIsolationGroup({2, 3, 4})}};

  EXPECT_THROW(
      publishAndApplyConfig(stateV0, &config, platform.get()), FbossError);
}
