/*
 *  Copyright (c) Meta Platforms, Inc. and affiliates.
 *  All rights reserved.
 *
 *  This source code is licensed under the BSD-style license found in the
 *  LICENSE file in the root directory of this source tree. An additional grant
 *  of patent rights can be found in the PATENTS file in the same directory.
 *
 */

#include "fboss/agent/test/utils/ScaleTestUtils.h"
#include "fboss/agent/gen-cpp2/switch_config_types.h"
#include "fboss/agent/hw/switch_asics/Tomahawk4Asic.h"
#include "fboss/agent/hw/switch_asics/Tomahawk5Asic.h"
#include "fboss/agent/hw/switch_asics/Tomahawk6Asic.h"

#include <gtest/gtest.h>

#include <cstdint>
#include <memory>
#include <vector>

namespace facebook::fboss {

namespace {

constexpr uint32_t kTomahawkEntriesPerUcmpMember = 4;

cfg::SwitchInfo makeNpuSwitchInfo() {
  cfg::SwitchInfo switchInfo;
  switchInfo.switchType() = cfg::SwitchType::NPU;
  switchInfo.switchMac() = "02:00:00:00:0F:0B";
  switchInfo.switchIndex() = 0;
  return switchInfo;
}

} // namespace

TEST(ScaleTestUtilsTest, TomahawkUcmpBudgetFillsMemberTableAtWeightedCost) {
  const auto th4 = std::make_unique<Tomahawk4Asic>(0, makeNpuSwitchInfo());
  const auto th5 = std::make_unique<Tomahawk5Asic>(0, makeNpuSwitchInfo());
  const auto th6 = std::make_unique<Tomahawk6Asic>(0, makeNpuSwitchInfo());
  const std::vector<const HwAsic*> asicList{th4.get(), th5.get(), th6.get()};
  for (const HwAsic* asic : asicList) {
    const std::vector<const HwAsic*> asics{asic};
    const auto ucmpMembers = utility::getMaxUcmpMembers(asics);
    const auto memberTableSize = utility::getMaxEcmpMembers(asics);
    EXPECT_LE(kTomahawkEntriesPerUcmpMember * ucmpMembers, memberTableSize)
        << "ASIC type " << static_cast<int>(asic->getAsicType());
    EXPECT_GT(
        kTomahawkEntriesPerUcmpMember * (ucmpMembers + 1), memberTableSize)
        << "ASIC type " << static_cast<int>(asic->getAsicType());
  }
}

} // namespace facebook::fboss
