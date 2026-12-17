// Copyright 2004-present Facebook. All Rights Reserved.

#pragma once

#include <thrift/lib/cpp/util/EnumUtils.h>
#include "fboss/agent/AgentFeatures.h"
#include "fboss/agent/FbossError.h"
#include "fboss/agent/hw/switch_asics/BroadcomXgsAsic.h"

namespace facebook::fboss {

class Tomahawk3Asic : public BroadcomXgsAsic {
 public:
  using BroadcomXgsAsic::BroadcomXgsAsic;
  bool isSupported(Feature) const override;
  cfg::AsicType getAsicType() const override {
    return cfg::AsicType::ASIC_TYPE_TOMAHAWK3;
  }
  phy::DataPlanePhyChipType getDataPlanePhyChipType() const override {
    return phy::DataPlanePhyChipType::IPHY;
  }
  cfg::PortSpeed getMaxPortSpeed() const override {
    return cfg::PortSpeed::FOURHUNDREDG;
  }
  int getDefaultNumPortQueues(
      cfg::StreamType streamType,
      cfg::PortType portType) const override;
  uint32_t getMaxLabelStackDepth() const override {
    return 9;
  }
  uint64_t getMMUSizeBytes() const override {
    return 64 * 1024 * 1024;
  }
  uint64_t getSramSizeBytes() const override {
    // No HBM!
    return getMMUSizeBytes();
  }
  uint32_t getMMUCellSize() const {
    return 254;
  }
  uint32_t getNumCellsAvailable(PlatformType platformType) const override {
    if (platformType == PlatformType::PLATFORM_DARWIN ||
        platformType == PlatformType::PLATFORM_DARWIN48V) {
      return 130665;
    }
    if (platformType == PlatformType::PLATFORM_WEDGE400 ||
        platformType == PlatformType::PLATFORM_WEDGE400_GRANDTETON) {
      return 130217;
    }
    if (platformType == PlatformType::PLATFORM_MINIPACK ||
        platformType == PlatformType::PLATFORM_YAMP) {
      return 127977;
    }
    throw FbossError(
        "Unsupported platform for Tomahawk3 num cells available: ",
        apache::thrift::util::enumNameSafe(platformType));
  }
  std::optional<uint64_t> getDefaultReservedBytes(
      cfg::StreamType /*streamType*/,
      cfg::PortType portType) const override {
    return portType == cfg::PortType::CPU_PORT ? 1778 : 0;
  }
  std::optional<cfg::MMUScalingFactor> getDefaultScalingFactor(
      cfg::StreamType /*streamType*/,
      bool /*cpu*/) const override {
    return cfg::MMUScalingFactor::TWO;
  }
  int getMaxNumLogicalPorts() const override {
    return 160;
  }
  uint16_t getMirrorTruncateSize() const override {
    return 214;
  }
  uint32_t getMaxWideEcmpSize() const override {
    return 512;
  }
  uint32_t getMaxLagMemberSize() const override {
    return 64;
  }
  uint32_t getPacketBufferUnitSize() const override {
    return 254;
  }
  uint32_t getPacketBufferDescriptorSize() const override {
    return 40;
  }
  uint32_t getMaxVariableWidthEcmpSize() const override {
    return 128;
  }
  uint32_t getMaxEcmpSize() const override {
    return 4096;
  }
  std::optional<uint32_t> getMaxEcmpGroups() const override {
    // CS00012328553
    return 2048;
  }
  std::optional<uint32_t> getMaxEcmpMembers() const override {
    return 64000;
  }
  std::optional<uint32_t> getMaxVrfs() const override {
    // The VRF id field (L3_IIF.VRF) is 11 bits, but
    // the TH3 bcm config runs combined ALPM (l3_alpm_enable=2) with
    // num_ipv6_lpm_128b_entries=768. In combined ALPM brcm-sai adds a 0/0 and
    // a ::/0 drop route to every new VRF (_brcm_sai_create_default_route), and
    // each VRF's ::/0 takes one of the 768 IPv6 128b LPM entries.
    return 768;
  }
  uint32_t getStaticQueueLimitBytes() const override {
    // Per ITM buffers limits the queue size
    return getMMUSizeBytes() / 2;
  }
  uint32_t getNumMemoryBuffers() const override {
    return 2;
  }
  std::optional<uint32_t> getMaxAclTables() const override {
    return 7;
  }
  std::optional<uint32_t> getMaxAclEntries() const override {
    // Max ACL entries per ACL table
    return 256;
  }
  std::optional<uint32_t> getMaxNdpTableSize() const override {
    // TBD(vsp): Details here - D75211129
    return 5154;
  }

  std::optional<uint32_t> getMaxArpTableSize() const override {
    return 16384;
  }
  std::optional<uint32_t> getMaxArsGroups() const override;
  std::optional<uint32_t> getArsBaseIndex() const override;
  std::optional<uint32_t> getMaxArsWidth() const override;
};

} // namespace facebook::fboss
