// Copyright (c) Meta Platforms, Inc. and affiliates.

// Micas M2-W6940-64OC (TH5, 64x OSFP + 2x SFP28) BSP mapping for qsfp_service.
//
// The reset and presence lines of the transceivers are in CPLDs, and every
// cage has its own I2C bus. platform_manager publishes them under the usual
// devmap names:
//
//   /run/devmap/xcvrs/xcvr_io_<N>                      I2C bus of cage N
//   /run/devmap/xcvrs/xcvr_ctrl_<N>/xcvr_reset_<N>     (1 = held in reset)
//   /run/devmap/xcvrs/xcvr_ctrl_<N>/xcvr_present_<N>   (1 = module present)
//
// so this mapping carries no bus numbers.

#include "fboss/lib/bsp/m2w694064oc/M2w694064ocBspPlatformMapping.h"

#include <fmt/format.h>
#include <thrift/lib/cpp2/protocol/Serializer.h>

#include "fboss/lib/bsp/gen-cpp2/bsp_platform_mapping_types.h"

namespace facebook::fboss {

namespace {

// Front-panel cages 1-64 are OSFP, 65-66 are SFP28.
constexpr int kNumTransceivers = 66;
constexpr int kPimId = 1;

BspPlatformMappingThrift buildMapping() {
  BspPimMapping pim;
  pim.pimID() = kPimId;

  for (int tcvr = 1; tcvr <= kNumTransceivers; ++tcvr) {
    BspResetPinInfo reset;
    reset.sysfsPath() =
        fmt::format("/run/devmap/xcvrs/xcvr_ctrl_{0}/xcvr_reset_{0}", tcvr);
    reset.mask() = 1;
    reset.gpioOffset() = 0;
    reset.resetHoldHi() = 1;

    BspPresencePinInfo presence;
    presence.sysfsPath() =
        fmt::format("/run/devmap/xcvrs/xcvr_ctrl_{0}/xcvr_present_{0}", tcvr);
    presence.mask() = 1;
    presence.gpioOffset() = 0;
    presence.presentHoldHi() = 1;

    BspTransceiverAccessControllerInfo accessControl;
    accessControl.controllerId() = std::to_string(tcvr);
    accessControl.type() = ResetAndPresenceAccessType::CPLD;
    accessControl.reset() = std::move(reset);
    accessControl.presence() = std::move(presence);
    accessControl.gpioChip() = "";

    BspTransceiverIOControllerInfo io;
    io.controllerId() = std::to_string(tcvr);
    io.type() = TransceiverIOType::I2C;
    io.devicePath() = fmt::format("/run/devmap/xcvrs/xcvr_io_{}", tcvr);

    BspTransceiverMapping tcvrMapping;
    tcvrMapping.tcvrId() = tcvr;
    tcvrMapping.accessControl() = std::move(accessControl);
    tcvrMapping.io() = std::move(io);
    // Port LEDs are not driven through led_service on this board.
    tcvrMapping.tcvrLaneToLedId() = {};

    pim.tcvrMapping()[tcvr] = std::move(tcvrMapping);
  }

  BspPlatformMappingThrift mapping;
  mapping.pimMapping()[kPimId] = std::move(pim);
  return mapping;
}

} // namespace

M2w694064ocBspPlatformMapping::M2w694064ocBspPlatformMapping()
    : BspPlatformMapping(buildMapping()) {}

M2w694064ocBspPlatformMapping::M2w694064ocBspPlatformMapping(
    const std::string& platformMappingStr)
    : BspPlatformMapping(
          apache::thrift::SimpleJSONSerializer::deserialize<
              BspPlatformMappingThrift>(platformMappingStr)) {}

} // namespace facebook::fboss
