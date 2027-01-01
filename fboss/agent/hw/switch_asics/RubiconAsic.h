// Copyright (c) Meta Platforms, Inc. and affiliates.

#pragma once

#include "fboss/agent/hw/switch_asics/HwAsic.h"

namespace facebook::fboss {

// Rubicon NPU.
class RubiconAsic : public HwAsic {
 public:
  using HwAsic::HwAsic;

  cfg::AsicType getAsicType() const override {
    return cfg::AsicType::ASIC_TYPE_RUBICON;
  }
  cfg::AsicVendor getAsicVendor() const override {
    return cfg::AsicVendor::ASIC_VENDOR_UPSCALE;
  }
  std::string getVendor() const override {
    return "upscale";
  }
  phy::DataPlanePhyChipType getDataPlanePhyChipType() const override {
    return phy::DataPlanePhyChipType::IPHY;
  }
  cfg::PortSpeed getMaxPortSpeed() const override {
    return cfg::PortSpeed::TWOHUNDREDG;
  }
  std::set<cfg::StreamType> getQueueStreamTypes(
      cfg::PortType portType) const override;
  int getDefaultNumPortQueues(
      cfg::StreamType streamType,
      cfg::PortType portType) const override;
  // Loopback tests use PHY loopback.
  const std::map<cfg::PortType, cfg::PortLoopbackMode>& desiredLoopbackModes()
      const override {
    static const std::map<cfg::PortType, cfg::PortLoopbackMode> kLoopbackMode =
        {{cfg::PortType::INTERFACE_PORT, cfg::PortLoopbackMode::PHY}};
    return kLoopbackMode;
  }
  uint32_t getMaxLabelStackDepth() const override {
    return 0;
  }
  // Total MMU size. The egress buffer pool is capped below this by
  // getNumCellsAvailable(); see SaiBufferManager::getMaxEgressPoolBytes.
  uint64_t getMMUSizeBytes() const override {
    return 72ULL * 1024 * 1024;
  }
  // MMU cell size in bytes.
  uint32_t getMMUCellSize() const {
    return 64;
  }
  // Cells the egress buffer pool can hold; its size field is 17 bits.
  uint32_t getNumCellsAvailable(PlatformType /*platformType*/) const override {
    return 0x1FFFF;
  }
  uint64_t getSramSizeBytes() const override {
    return getMMUSizeBytes();
  }
  uint32_t getMaxMirrors() const override {
    return 4;
  }
  // Fixed in hardware.
  uint16_t getMirrorTruncateSize() const override {
    return 112;
  }
  int getMaxNumLogicalPorts() const override {
    return 288;
  }
  uint32_t getMaxWideEcmpSize() const override {
    return 256;
  }
  uint32_t getMaxLagMemberSize() const override {
    return 64;
  }
  uint32_t getSflowShimHeaderSize() const override {
    return 0;
  }
  std::optional<uint32_t> getPortSerdesPreemphasis() const override {
    return std::nullopt;
  }
  uint32_t getPacketBufferUnitSize() const override {
    return 64;
  }
  uint32_t getPacketBufferDescriptorSize() const override {
    return 24;
  }
  uint32_t getMaxVariableWidthEcmpSize() const override {
    return 256;
  }
  uint32_t getMaxEcmpSize() const override {
    return 256;
  }
  // ARP and NDP share one neighbor table.
  std::optional<uint32_t> getMaxNdpTableSize() const override {
    return 24576;
  }
  std::optional<uint32_t> getMaxArpTableSize() const override {
    return 24576;
  }
  std::optional<uint32_t> getMaxUnifiedNeighborTableSize() const override {
    return 24576;
  }
  uint32_t getNumCores() const override {
    return 1;
  }
  bool scalingFactorBasedDynamicThresholdSupported() const override {
    return true;
  }
  uint32_t getStaticQueueLimitBytes() const override {
    return 6 * 1024 * 1024;
  }
  uint32_t getNumMemoryBuffers() const override {
    return 1;
  }
  std::optional<uint64_t> getDefaultReservedBytes(
      cfg::StreamType /*streamType*/,
      cfg::PortType /*portType*/) const override {
    return std::nullopt;
  }
  std::optional<cfg::MMUScalingFactor> getDefaultScalingFactor(
      cfg::StreamType /*streamType*/,
      bool /*cpu*/) const override {
    return std::nullopt;
  }
  int getMidPriCpuQueueId() const override {
    return 2;
  }
  int getHiPriCpuQueueId() const override {
    return 3;
  }
  std::optional<uint32_t> getMaxArsGroups() const override {
    return std::nullopt;
  }
  std::optional<uint32_t> getArsBaseIndex() const override {
    return std::nullopt;
  }
  bool isSupported(Feature feature) const override;
};

} // namespace facebook::fboss
