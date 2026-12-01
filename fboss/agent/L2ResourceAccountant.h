// Copyright (c) Meta Platforms, Inc. and affiliates.

#pragma once

#include <gtest/gtest_prod.h>

#include <cstdint>

namespace facebook::fboss {

class HwAsicTable;
class StateDelta;

class L2ResourceAccountant {
 public:
  explicit L2ResourceAccountant(const HwAsicTable* asicTable);
  void stateChanged(const StateDelta& delta);
  bool isValidUpdate(const StateDelta& delta);
  // Dynamic and static entries
  uint32_t getUsage() const;

 private:
  bool staticFdbEvictDynamicSupported_{false};
  uint32_t dynamicL2Entries_{0};
  uint32_t staticL2Entries_{0};

  FRIEND_TEST(L2ResourceAccountantTest, l2EntriesCountedByType);
  FRIEND_TEST(
      L2ResourceAccountantTest,
      l2StaticsCountTowardTotalWithoutAsicEviction);
};

} // namespace facebook::fboss
