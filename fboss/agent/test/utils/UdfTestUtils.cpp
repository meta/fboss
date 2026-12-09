// (c) Meta Platforms, Inc. and affiliates. Confidential and proprietary.

#include "fboss/agent/test/utils/UdfTestUtils.h"
#include "fboss/agent/gen-cpp2/switch_config_constants.h"

namespace facebook::fboss::utility {

static cfg::UdfConfig addUdfConfig(
    std::map<std::string, cfg::UdfGroup>& udfMap,
    std::map<std::string, cfg::UdfPacketMatcher>& udfPacketMatcherMap,
    const std::string& udfGroup,
    const int offsetBytes,
    const int fieldSizeBytes,
    cfg::UdfGroupType udfType,
    const std::string& matcherName = kUdfL4UdpRocePktMatcherName,
    const int l4DstPort = kUdfL4DstPort) {
  cfg::UdfConfig udfCfg;
  cfg::UdfGroup udfGroupEntry;
  cfg::UdfPacketMatcher matchCfg;

  matchCfg.name() = matcherName;
  matchCfg.l4PktType() = cfg::UdfMatchL4Type::UDF_L4_PKT_TYPE_UDP;
  matchCfg.UdfL4DstPort() = l4DstPort;

  udfGroupEntry.name() = udfGroup;
  udfGroupEntry.header() = cfg::UdfBaseHeaderType::UDF_L4_HEADER;
  udfGroupEntry.startOffsetInBytes() = offsetBytes;
  udfGroupEntry.fieldSizeInBytes() = fieldSizeBytes;
  // has to be the same as in matchCfg
  udfGroupEntry.udfPacketMatcherIds() = {matcherName};
  udfGroupEntry.type() = udfType;

  udfMap.insert(std::make_pair(*udfGroupEntry.name(), udfGroupEntry));
  udfPacketMatcherMap.insert(std::make_pair(*matchCfg.name(), matchCfg));
  udfCfg.udfGroups() = udfMap;
  udfCfg.udfPacketMatcher() = udfPacketMatcherMap;
  return udfCfg;
}

cfg::UdfConfig addUdfAclConfig(int udfType) {
  std::map<std::string, cfg::UdfGroup> udfMap;
  std::map<std::string, cfg::UdfPacketMatcher> udfPacketMatcherMap;
  cfg::UdfConfig udfCfg;
  if ((udfType & kUdfOffsetBthOpcode) == kUdfOffsetBthOpcode) {
    udfCfg = addUdfConfig(
        udfMap,
        udfPacketMatcherMap,
        kUdfAclRoceOpcodeGroupName,
        kUdfAclRoceOpcodeStartOffsetInBytes,
        kUdfAclRoceOpcodeFieldSizeInBytes,
        cfg::UdfGroupType::ACL);
  }
  if ((udfType & kUdfOffsetBthReserved) == kUdfOffsetBthReserved) {
    udfCfg = addUdfConfig(
        udfMap,
        udfPacketMatcherMap,
        kRoceUdfFlowletGroupName,
        kRoceUdfFlowletStartOffsetInBytes,
        kRoceUdfFlowletFieldSizeInBytes,
        cfg::UdfGroupType::ACL);
  }
  if ((udfType & kUdfOffsetAethSyndrome) == kUdfOffsetAethSyndrome) {
    udfCfg = addUdfConfig(
        udfMap,
        udfPacketMatcherMap,
        kUdfAclAethNakGroupName,
        kUdfAclAethNakStartOffsetInBytes,
        kUdfAclAethNakFieldSizeInBytes,
        cfg::UdfGroupType::ACL);
  }
  if ((udfType & kUdfOffsetRethDmaLength) == kUdfOffsetRethDmaLength) {
    udfCfg = addUdfConfig(
        udfMap,
        udfPacketMatcherMap,
        kUdfAclRethWrImmZeroGroupName,
        kUdfAclRethDmaLenOffsetInBytes,
        kUdfAclRethDmaLenFieldSizeInBytes,
        cfg::UdfGroupType::ACL);
  }
  struct VxlanUdfGroupSpec {
    int flag;
    std::string group;
    int offsetBytes;
    int fieldSizeBytes;
  };
  static const VxlanUdfGroupSpec kVxlanUdfGroups[] = {
      {kUdfOffsetVxlanBthOpcode,
       kUdfAclVxlanRoceOpcodeGroupName,
       kUdfAclVxlanRoceOpcodeStartOffsetInBytes,
       kUdfAclRoceOpcodeFieldSizeInBytes},
      {kUdfOffsetVxlanInnerUdpDstPort,
       kUdfAclVxlanInnerUdpDstPortGroupName,
       kUdfAclVxlanInnerUdpDstPortStartOffsetInBytes,
       kUdfAclVxlanInnerUdpDstPortFieldSizeInBytes},
      {kUdfOffsetVxlanBthReserved,
       kUdfAclVxlanBthReservedGroupName,
       kUdfAclVxlanBthReservedStartOffsetInBytes,
       kUdfAclVxlanBthReservedFieldSizeInBytes},
  };
  for (const auto& spec : kVxlanUdfGroups) {
    if ((udfType & spec.flag) == spec.flag) {
      udfCfg = addUdfConfig(
          udfMap,
          udfPacketMatcherMap,
          spec.group,
          spec.offsetBytes,
          spec.fieldSizeBytes,
          cfg::UdfGroupType::ACL,
          kUdfL4UdpVxlanPktMatcherName,
          cfg::switch_config_constants::kVxlanDefaultPort());
    }
  }
  return udfCfg;
}

static cfg::AclUdfEntry vxlanRoceOpcodeUdfEntry(int opcode) {
  cfg::AclUdfEntry opcodeEntry;
  opcodeEntry.udfGroup() = kUdfAclVxlanRoceOpcodeGroupName;
  opcodeEntry.roceBytes() = {static_cast<int8_t>(opcode)};
  opcodeEntry.roceMask() = {kUdfRoceOpcodeMask};
  return opcodeEntry;
}

static cfg::AclUdfEntry vxlanInnerUdpDstPortUdfEntry() {
  cfg::AclUdfEntry dstPortEntry;
  dstPortEntry.udfGroup() = kUdfAclVxlanInnerUdpDstPortGroupName;
  dstPortEntry.roceBytes() = {
      static_cast<int8_t>((kUdfL4DstPort >> 8) & 0xFF),
      static_cast<int8_t>(kUdfL4DstPort & 0xFF)};
  dstPortEntry.roceMask() = {
      static_cast<int8_t>(0xFF), static_cast<int8_t>(0xFF)};
  return dstPortEntry;
}

std::vector<cfg::AclUdfEntry> vxlanRoceUdfTableEntries() {
  cfg::AclUdfEntry reservedEntry;
  reservedEntry.udfGroup() = kUdfAclVxlanBthReservedGroupName;
  reservedEntry.roceBytes() = {kRoceReserved};
  reservedEntry.roceMask() = {kRoceReserved};
  return {
      vxlanRoceOpcodeUdfEntry(kUdfRoceOpcodeWriteImmediate),
      vxlanInnerUdpDstPortUdfEntry(),
      reservedEntry};
}

std::vector<cfg::AclUdfEntry> vxlanRoceAckUdfTableEntries() {
  return {
      vxlanRoceOpcodeUdfEntry(kUdfRoceOpcodeAck),
      vxlanInnerUdpDstPortUdfEntry()};
}

cfg::UdfConfig addUdfHashConfig(cfg::AsicType asicType) {
  std::map<std::string, cfg::UdfGroup> udfMap;
  std::map<std::string, cfg::UdfPacketMatcher> udfPacketMatcherMap;
  if (asicType == cfg::AsicType::ASIC_TYPE_CHENAB ||
      asicType == cfg::AsicType::ASIC_TYPE_CHENAB2) {
    return addUdfConfig(
        udfMap,
        udfPacketMatcherMap,
        kUdfHashDstQueuePairGroupName,
        kChenabUdfHashDstQueuePairStartOffsetInBytes,
        kChenabUdfHashDstQueuePairFieldSizeInBytes,
        cfg::UdfGroupType::HASH);
  }
  return addUdfConfig(
      udfMap,
      udfPacketMatcherMap,
      kUdfHashDstQueuePairGroupName,
      kUdfHashDstQueuePairStartOffsetInBytes,
      kUdfHashDstQueuePairFieldSizeInBytes,
      cfg::UdfGroupType::HASH);
}

cfg::UdfConfig addUdfHashAclConfig(cfg::AsicType asicType) {
  std::map<std::string, cfg::UdfGroup> udfMap;
  std::map<std::string, cfg::UdfPacketMatcher> udfPacketMatcherMap;
  if (asicType == cfg::AsicType::ASIC_TYPE_CHENAB ||
      asicType == cfg::AsicType::ASIC_TYPE_CHENAB2) {
    addUdfConfig(
        udfMap,
        udfPacketMatcherMap,
        kUdfHashDstQueuePairGroupName,
        kChenabUdfHashDstQueuePairStartOffsetInBytes,
        kChenabUdfHashDstQueuePairFieldSizeInBytes,
        cfg::UdfGroupType::HASH);

  } else {
    addUdfConfig(
        udfMap,
        udfPacketMatcherMap,
        kUdfHashDstQueuePairGroupName,
        kUdfHashDstQueuePairStartOffsetInBytes,
        kUdfHashDstQueuePairFieldSizeInBytes,
        cfg::UdfGroupType::HASH);
  }
  return addUdfConfig(
      udfMap,
      udfPacketMatcherMap,
      kUdfAclRoceOpcodeGroupName,
      kUdfAclRoceOpcodeStartOffsetInBytes,
      kUdfAclRoceOpcodeFieldSizeInBytes,
      cfg::UdfGroupType::ACL);
}

} // namespace facebook::fboss::utility
