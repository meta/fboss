// Copyright (c) Meta Platforms, Inc. and affiliates.

#include <gflags/gflags.h>
#include <gtest/gtest.h>

#include "fboss/agent/AgentFeatures.h"
#include "fboss/agent/L2ResourceAccountant.h"
#include "fboss/agent/state/MacEntry.h"
#include "fboss/agent/state/MacTable.h"
#include "fboss/agent/state/StateDelta.h"
#include "fboss/agent/state/StateUtils.h"
#include "fboss/agent/state/SwitchSettings.h"
#include "fboss/agent/state/SwitchState.h"
#include "fboss/agent/state/Vlan.h"
#include "fboss/agent/test/ResourceAccountantTestBase.h"
#include "fboss/agent/test/TestUtils.h"

namespace facebook::fboss {

class L2ResourceAccountantTest : public ResourceAccountantTestBase {
 protected:
  std::shared_ptr<SwitchState> l2StateWithEviction(bool enabled) {
    auto state = testStateA();
    auto switchSettings = std::make_shared<SwitchSettings>();
    switchSettings->setStaticFdbEvictDynamic(enabled);
    auto multiSwitchSettings = std::make_shared<MultiSwitchSettings>();
    multiSwitchSettings->addNode(getScope().matcherString(), switchSettings);
    state->resetSwitchSettings(multiSwitchSettings);
    state->publish();
    return state;
  }

  std::shared_ptr<SwitchState> setEviction(
      const std::shared_ptr<SwitchState>& state,
      bool enabled) {
    auto newState = state->clone();
    utility::getFirstNodeIf(newState->getSwitchSettings())
        ->modify(&newState)
        ->setStaticFdbEvictDynamic(enabled);
    newState->publish();
    return newState;
  }

  // Adds `count` MACs of `type` on port 1 in VLAN 1, the i-th one from `first`
  std::shared_ptr<SwitchState> addL2Entries(
      const std::shared_ptr<SwitchState>& state,
      int first,
      int count,
      MacEntryType type) {
    auto newState = state->clone();
    auto* macTable =
        newState->getVlans()->getNode(kL2Vlan)->getMacTable()->modify(
            kL2Vlan, &newState);
    for (int i = first; i < first + count; ++i) {
      macTable->addEntry(
          std::make_shared<MacEntry>(
              l2Mac(i),
              kL2Port,
              std::optional<cfg::AclLookupClass>(std::nullopt),
              type));
    }
    newState->publish();
    return newState;
  }

  std::shared_ptr<SwitchState> removeL2Entry(
      const std::shared_ptr<SwitchState>& state,
      int i) {
    auto newState = state->clone();
    newState->getVlans()
        ->getNode(kL2Vlan)
        ->getMacTable()
        ->modify(kL2Vlan, &newState)
        ->removeEntry(l2Mac(i));
    newState->publish();
    return newState;
  }

  std::shared_ptr<SwitchState> setL2EntryType(
      const std::shared_ptr<SwitchState>& state,
      int i,
      MacEntryType type) {
    auto newState = state->clone();
    newState->getVlans()
        ->getNode(kL2Vlan)
        ->getMacTable()
        ->modify(kL2Vlan, &newState)
        ->updateEntry(l2Mac(i), kL2Port, std::nullopt, type);
    newState->publish();
    return newState;
  }

  static folly::MacAddress l2Mac(int i) {
    return folly::MacAddress::fromHBO(0x020000000000 + i);
  }

  const VlanID kL2Vlan{1};
  const PortDescriptor kL2Port{PortID(1)};
  static constexpr auto kDynamic = MacEntryType::DYNAMIC_ENTRY;
  static constexpr auto kStatic = MacEntryType::STATIC_ENTRY;
};

TEST_F(L2ResourceAccountantTest, l2EntriesCountedByType) {
  L2ResourceAccountant accountant(asicTable_.get());
  auto state0 = testStateA();
  state0->publish();
  auto state1 =
      addL2Entries(addL2Entries(state0, 0, 1, kDynamic), 1, 1, kStatic);
  EXPECT_TRUE(accountant.isValidUpdate(StateDelta(state0, state1)));
  EXPECT_EQ(accountant.dynamicL2Entries_, 1);
  EXPECT_EQ(accountant.staticL2Entries_, 1);

  // A dynamic entry that becomes static moves between the counts
  auto state2 = setL2EntryType(state1, 0, kStatic);
  EXPECT_TRUE(accountant.isValidUpdate(StateDelta(state1, state2)));
  EXPECT_EQ(accountant.dynamicL2Entries_, 0);
  EXPECT_EQ(accountant.staticL2Entries_, 2);

  auto state3 = removeL2Entry(state2, 1);
  EXPECT_TRUE(accountant.isValidUpdate(StateDelta(state2, state3)));
  EXPECT_EQ(accountant.dynamicL2Entries_, 0);
  EXPECT_EQ(accountant.staticL2Entries_, 1);
  EXPECT_EQ(accountant.getUsage(), 1);
}

TEST_F(L2ResourceAccountantTest, l2EvictionAcceptsStaticsOnFullTable) {
  gflags::FlagSaver flagSaver;
  FLAGS_max_l2_entries = 2;
  L2ResourceAccountant accountant(asicTable_.get());
  auto evictOn = l2StateWithEviction(true);
  auto fullOfDynamic = addL2Entries(evictOn, 0, 2, kDynamic);
  auto withStatics = addL2Entries(fullOfDynamic, 2, 2, kStatic);

  EXPECT_TRUE(accountant.isValidUpdate(StateDelta(evictOn, fullOfDynamic)));
  EXPECT_TRUE(accountant.isValidUpdate(StateDelta(fullOfDynamic, withStatics)));
  // A dynamic add has nothing to evict
  EXPECT_FALSE(accountant.isValidUpdate(
      StateDelta(withStatics, addL2Entries(withStatics, 4, 1, kDynamic))));
}

TEST_F(
    L2ResourceAccountantTest,
    l2EvictionAcceptsStaticTurningDynamicOverLimit) {
  gflags::FlagSaver flagSaver;
  FLAGS_max_l2_entries = 2;
  L2ResourceAccountant accountant(asicTable_.get());
  auto evictOn = l2StateWithEviction(true);
  auto fullOfDynamic = addL2Entries(evictOn, 0, 2, kDynamic);
  auto withStatics = addL2Entries(fullOfDynamic, 2, 2, kStatic);
  ASSERT_TRUE(accountant.isValidUpdate(StateDelta(evictOn, fullOfDynamic)));
  ASSERT_TRUE(accountant.isValidUpdate(StateDelta(fullOfDynamic, withStatics)));

  EXPECT_TRUE(accountant.isValidUpdate(
      StateDelta(withStatics, setL2EntryType(withStatics, 2, kDynamic))));
}

TEST_F(L2ResourceAccountantTest, l2EvictionRejectsStaticsOverLimit) {
  gflags::FlagSaver flagSaver;
  FLAGS_max_l2_entries = 2;
  L2ResourceAccountant accountant(asicTable_.get());
  auto evictOn = l2StateWithEviction(true);

  EXPECT_FALSE(accountant.isValidUpdate(
      StateDelta(evictOn, addL2Entries(evictOn, 0, 3, kStatic))));
}

TEST_F(L2ResourceAccountantTest, l2StaticsCountTowardTotalWithoutEviction) {
  gflags::FlagSaver flagSaver;
  FLAGS_max_l2_entries = 2;
  L2ResourceAccountant accountant(asicTable_.get());
  auto evictOff = l2StateWithEviction(false);
  auto fullOfDynamic = addL2Entries(evictOff, 0, 2, kDynamic);

  EXPECT_TRUE(accountant.isValidUpdate(StateDelta(evictOff, fullOfDynamic)));
  EXPECT_FALSE(accountant.isValidUpdate(
      StateDelta(fullOfDynamic, addL2Entries(fullOfDynamic, 2, 1, kStatic))));
}

TEST_F(L2ResourceAccountantTest, l2StaticsCountTowardTotalWithoutAsicEviction) {
  gflags::FlagSaver flagSaver;
  FLAGS_max_l2_entries = 2;
  L2ResourceAccountant accountant(asicTable_.get());
  accountant.staticFdbEvictDynamicSupported_ = false;
  auto evictOn = l2StateWithEviction(true);
  auto fullOfDynamic = addL2Entries(evictOn, 0, 2, kDynamic);

  EXPECT_TRUE(accountant.isValidUpdate(StateDelta(evictOn, fullOfDynamic)));
  EXPECT_FALSE(accountant.isValidUpdate(
      StateDelta(fullOfDynamic, addL2Entries(fullOfDynamic, 2, 1, kStatic))));
}

// Turning eviction off with the total over the limit must not lock out every
// later update: updates that don't grow the total are accepted.
TEST_F(
    L2ResourceAccountantTest,
    l2DisablingEvictionOverLimitAcceptsNonGrowingUpdates) {
  gflags::FlagSaver flagSaver;
  FLAGS_max_l2_entries = 2;
  L2ResourceAccountant accountant(asicTable_.get());
  auto evictOn = l2StateWithEviction(true);
  auto fullOfDynamic = addL2Entries(evictOn, 0, 2, kDynamic);
  auto overLimit = addL2Entries(fullOfDynamic, 2, 2, kStatic);
  ASSERT_TRUE(accountant.isValidUpdate(StateDelta(evictOn, fullOfDynamic)));
  ASSERT_TRUE(accountant.isValidUpdate(StateDelta(fullOfDynamic, overLimit)));

  auto evictOff = setEviction(overLimit, false);
  EXPECT_TRUE(accountant.isValidUpdate(StateDelta(overLimit, evictOff)));
  auto drained = removeL2Entry(evictOff, 0);
  EXPECT_TRUE(accountant.isValidUpdate(StateDelta(evictOff, drained)));
  EXPECT_FALSE(accountant.isValidUpdate(
      StateDelta(drained, addL2Entries(drained, 4, 1, kDynamic))));
}

} // namespace facebook::fboss
