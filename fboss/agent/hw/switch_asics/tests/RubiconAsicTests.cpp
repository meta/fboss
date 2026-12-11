// Copyright (c) Meta Platforms, Inc. and affiliates.

#include "fboss/agent/FbossError.h"
#include "fboss/agent/gen-cpp2/switch_config_types.h"
#include "fboss/agent/hw/switch_asics/RubiconAsic.h"

#include <gtest/gtest.h>
#include <set>

using namespace facebook::fboss;

namespace {
cfg::SwitchInfo npuSwitchInfo() {
  cfg::SwitchInfo switchInfo;
  switchInfo.switchType() = cfg::SwitchType::NPU;
  switchInfo.switchMac() = "02:00:00:00:0F:0B";
  switchInfo.switchIndex() = 0;
  return switchInfo;
}
} // namespace

class RubiconAsicTest : public ::testing::Test {
 protected:
  RubiconAsic asic_{0, npuSwitchInfo()};
};

TEST_F(RubiconAsicTest, identity) {
  EXPECT_EQ(asic_.getAsicType(), cfg::AsicType::ASIC_TYPE_RUBICON);
  EXPECT_EQ(asic_.getAsicVendor(), cfg::AsicVendor::ASIC_VENDOR_UPSCALE);
  EXPECT_EQ(asic_.getVendor(), "upscale");
}

TEST_F(RubiconAsicTest, fourQueuesOfStreamTypeAll) {
  for (auto streamType : {cfg::StreamType::UNICAST, cfg::StreamType::ALL}) {
    EXPECT_EQ(
        asic_.getDefaultNumPortQueues(
            streamType, cfg::PortType::INTERFACE_PORT),
        4);
  }
  EXPECT_EQ(
      asic_.getDefaultNumPortQueues(
          cfg::StreamType::UNICAST, cfg::PortType::CPU_PORT),
      4);
  EXPECT_THROW(
      asic_.getDefaultNumPortQueues(
          cfg::StreamType::MULTICAST, cfg::PortType::INTERFACE_PORT),
      FbossError);

  for (auto portType :
       {cfg::PortType::INTERFACE_PORT,
        cfg::PortType::CPU_PORT,
        cfg::PortType::MANAGEMENT_PORT}) {
    EXPECT_EQ(
        asic_.getQueueStreamTypes(portType),
        std::set<cfg::StreamType>{cfg::StreamType::ALL});
  }
  for (auto portType :
       {cfg::PortType::FABRIC_PORT, cfg::PortType::RECYCLE_PORT}) {
    EXPECT_THROW(asic_.getQueueStreamTypes(portType), FbossError);
  }
}

TEST_F(RubiconAsicTest, warmBootNotAdvertised) {
  EXPECT_FALSE(asic_.isSupported(HwAsic::Feature::WARMBOOT));
}

TEST_F(RubiconAsicTest, bufferPoolCapValues) {
  EXPECT_EQ(asic_.getMaxBufferPoolCells(), 0x1FFFF);
  EXPECT_EQ(asic_.getPacketBufferUnitSize(), 64);
}
