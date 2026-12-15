// Copyright (c) Meta Platforms, Inc. and affiliates.

#include "fboss/agent/gen-cpp2/switch_config_types.h"
#include "fboss/agent/hw/switch_asics/Qumran4DAsic.h"

#include <gtest/gtest.h>
#include <memory>

using namespace facebook::fboss;

class Qumran4DAsicTest : public ::testing::Test {
 public:
  void SetUp() override {
    cfg::Range64 sysPortRange;
    sysPortRange.minimum() = 100;
    sysPortRange.maximum() = 144;
    cfg::SwitchInfo switchInfo;
    switchInfo.systemPortRanges()->systemPortRanges()->push_back(sysPortRange);
    switchInfo.switchType() = cfg::SwitchType::VOQ;
    switchInfo.switchMac() = "02:00:00:00:0F:0B";
    switchInfo.switchIndex() = 0;
    asic_ = std::make_unique<Qumran4DAsic>(0, switchInfo);
  }
  std::unique_ptr<Qumran4DAsic> asic_;
};

TEST_F(Qumran4DAsicTest, EcmpHashFieldsSupportedOnHardware) {
  if (asic_->getAsicMode() == HwAsic::AsicMode::ASIC_MODE_SIM) {
    GTEST_SKIP() << "hash field customization is off on the simulator";
  }
  EXPECT_TRUE(asic_->isSupported(HwAsic::Feature::HASH_FIELDS_CUSTOMIZATION));
  EXPECT_TRUE(asic_->isSupported(HwAsic::Feature::ECMP_HASH_V4));
  EXPECT_TRUE(asic_->isSupported(HwAsic::Feature::ECMP_HASH_V6));
  EXPECT_FALSE(asic_->isSupported(HwAsic::Feature::SAI_LAG_HASH));
}
