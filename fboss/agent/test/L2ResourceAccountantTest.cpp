// Copyright (c) Meta Platforms, Inc. and affiliates.

#include <gtest/gtest.h>

#include "fboss/agent/L2ResourceAccountant.h"
#include "fboss/agent/state/MacEntry.h"
#include "fboss/agent/state/MacTable.h"
#include "fboss/agent/state/StateDelta.h"
#include "fboss/agent/state/SwitchState.h"
#include "fboss/agent/state/Vlan.h"
#include "fboss/agent/test/TestUtils.h"

namespace facebook::fboss {

TEST(L2ResourceAccountantTest, l2EntriesCountedByType) {
  const VlanID vlanId(1);
  const PortDescriptor port(PortID(1));
  const auto dynamicMac = folly::MacAddress("02:00:00:00:00:01");
  const auto staticMac = folly::MacAddress("02:00:00:00:00:02");
  auto macTable = [&](std::shared_ptr<SwitchState>* state) {
    return (*state)->getVlans()->getNode(vlanId)->getMacTable()->modify(
        vlanId, state);
  };

  L2ResourceAccountant accountant;
  auto state0 = testStateA();
  state0->publish();
  auto state1 = state0->clone();
  macTable(&state1)->addEntry(std::make_shared<MacEntry>(dynamicMac, port));
  macTable(&state1)->addEntry(
      std::make_shared<MacEntry>(
          staticMac,
          port,
          std::optional<cfg::AclLookupClass>(std::nullopt),
          MacEntryType::STATIC_ENTRY));
  state1->publish();
  EXPECT_TRUE(accountant.isValidUpdate(StateDelta(state0, state1)));
  EXPECT_EQ(accountant.dynamicL2Entries_, 1);
  EXPECT_EQ(accountant.staticL2Entries_, 1);

  // A dynamic entry that becomes static moves between the counts
  auto state2 = state1->clone();
  macTable(&state2)->updateEntry(
      dynamicMac, port, std::nullopt, MacEntryType::STATIC_ENTRY);
  state2->publish();
  EXPECT_TRUE(accountant.isValidUpdate(StateDelta(state1, state2)));
  EXPECT_EQ(accountant.dynamicL2Entries_, 0);
  EXPECT_EQ(accountant.staticL2Entries_, 2);

  auto state3 = state2->clone();
  macTable(&state3)->removeEntry(staticMac);
  state3->publish();
  EXPECT_TRUE(accountant.isValidUpdate(StateDelta(state2, state3)));
  EXPECT_EQ(accountant.dynamicL2Entries_, 0);
  EXPECT_EQ(accountant.staticL2Entries_, 1);
  EXPECT_EQ(accountant.getUsage(), 1);
}

} // namespace facebook::fboss
