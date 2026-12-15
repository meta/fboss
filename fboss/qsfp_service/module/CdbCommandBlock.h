// Copyright 2004-present Facebook. All Rights Reserved.

#pragma once

#include <chrono>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

#include "fboss/qsfp_service/module/TransceiverImpl.h"

namespace facebook::fboss {

class TransceiverImpl;

// CDB command status values (from CMIS spec, register 00h:37/38)
constexpr uint8_t kCdbCommandStatusSuccess = 0x01;
constexpr uint8_t kCdbCommandStatusFailed =
    0x40; // 01 000000b: failed, no specific failure
constexpr uint8_t kCdbCommandStatusPasswordError =
    0x46; // 01 000110b: failed, password related error

// Definitions for CDB Get Firmware Info (CMD 0x0100) reply data
// FirmwareStatus byte offset and bitmasks
constexpr int kCdbFwInfoFwStatusOffset = 0;
constexpr uint8_t kCdbFwInfoBankARunningMask = 0x01;
constexpr uint8_t kCdbFwInfoBankBRunningMask = 0x10;
// Image A build number offsets (2 bytes, big-endian)
constexpr int kCdbFwInfoImageABuildHiOffset = 4;
constexpr int kCdbFwInfoImageABuildLoOffset = 5;
// Image B build number offsets (2 bytes, big-endian)
constexpr int kCdbFwInfoImageBBuildHiOffset = 40;
constexpr int kCdbFwInfoImageBBuildLoOffset = 41;
// Minimum reply length needed to read Image B build number
constexpr int kCdbFwInfoMinRlplLength = 42;

// CDB command 0x0041 (Firmware Management Features) LPL offsets
// MaxDurationCoding at byte 137, bit 3 (LPL offset 1)
constexpr int kCdbFwFeatureMaxDurationCodingOffset = 1;
constexpr uint8_t kCdbFwFeatureMaxDurationCodingMask = 0x08;
// MaxDurationWrite at bytes 148-149 (LPL offset 12-13, U16 big-endian)
constexpr int kCdbFwFeatureMaxDurationWriteHiOffset = 12;
constexpr int kCdbFwFeatureMaxDurationWriteLoOffset = 13;
// Minimum reply length needed to read MaxDurationWrite
constexpr int kCdbFwFeatureMinRlplLength = 14;

// Vendor-specific CDB command 0xA040 (Capabilities Advertisement) reply bits
// when queried for the range starting at 0xA082 with length 2
constexpr uint8_t kCdbVsCapSetPrecodingMask = 0x01; // CMD 0xA082
constexpr uint8_t kCdbVsCapGetPrecodingMask = 0x02; // CMD 0xA083

// Vendor-specific CDB command 0xA083 (GET_Precoding) reply LPL offsets
// Capability mask at byte 136 (LPL offset 0)
constexpr int kCdbPrecodingCapabilityOffset = 0;
constexpr uint8_t kCdbPrecodingHostOverrideSupportedMask = 0x01;
constexpr uint8_t kCdbPrecodingMediaOverrideSupportedMask = 0x02;
constexpr uint8_t kCdbPrecodingHostOperationalValidMask = 0x04;
constexpr uint8_t kCdbPrecodingMediaOperationalValidMask = 0x08;
// Operational per-lane precoding bitmasks at bytes 138-141 (LPL offset 2-5)
constexpr int kCdbPrecodingOperHostTxOffset = 2;
constexpr int kCdbPrecodingOperHostRxOffset = 3;
constexpr int kCdbPrecodingOperMediaTxOffset = 4;
constexpr int kCdbPrecodingOperMediaRxOffset = 5;
// Minimum reply length needed to read all the operational bitmasks
constexpr int kCdbPrecodingMinRlplLength = 6;

/*
 * Parsed reply of the vendor-specific CDB command 0xA083 (GET_Precoding).
 * The operational per-lane bitmasks (bit n = lane n) are only populated when
 * the module reports the operational precoding of that side as valid.
 */
struct CdbPrecodingInfo {
  bool hostPrecodingOverrideSupported{false};
  bool mediaPrecodingOverrideSupported{false};
  std::optional<uint8_t> hostTxLanes;
  std::optional<uint8_t> hostRxLanes;
  std::optional<uint8_t> mediaTxLanes;
  std::optional<uint8_t> mediaRxLanes;
};

/*
 * Per-lane settings (bit n = lane n) of the vendor-specific CDB command 0xA082
 * (SET_Precoding). Precoding is enabled on the owned lanes of a side that are
 * set in that direction's mask and disabled on its other owned lanes. Lanes
 * that aren't owned are left unchanged.
 */
struct PrecodingLaneSettings {
  uint8_t hostLanes{0};
  uint8_t mediaLanes{0};
  uint8_t hostTxLanes{0};
  uint8_t hostRxLanes{0};
  uint8_t mediaTxLanes{0};
  uint8_t mediaRxLanes{0};

  bool operator==(const PrecodingLaneSettings&) const = default;
};

// Maximum CDB command timeout guardrail (120 seconds in microseconds).
// Prevents indefinite waits even if a module misreports MaxDurationWrite.
constexpr uint64_t kMaxCdbTimeoutUsec = 120000000;

// CMIS page numbers for I2C transaction logging
constexpr int kCdbPage = 0x9f;
constexpr int kLowerPage = -1;

/*
 * This class represents the CDB block which is written to the CMIS optics
 * CDB memory to trigger the CDB operation like firmware download.
 */
class CdbCommandBlock {
 public:
  static constexpr uint8_t kCdbLplMemoryLength = 120;
  static constexpr uint8_t kCdbFwDnldStartMaxHeaderLen = 112;

  // Constructor to initialize data block from 0
  explicit CdbCommandBlock(
      uint64_t cdbWriteDelayUsec = POST_I2C_WRITE_DELAY_CDB_US)
      : cdbWriteDelayUsec_(cdbWriteDelayUsec) {
    resetCdbBlock();
  }

  // Create Firmware download start command
  void createCdbCmdFwDownloadStart(
      uint8_t startCommandPayloadSize,
      int imageLen,
      int& imageOffset,
      const uint8_t* imageBuf);
  // Create Firmware download image command
  void createCdbCmdFwDownloadImageLpl(
      uint8_t startCommandPayloadSize,
      int imageLen,
      const uint8_t* imageBuf,
      int& imageOffset,
      int& imageChunkLen);
  void createCdbCmdFwDownloadImageEpl(
      uint8_t startCommandPayloadSize,
      int imageLen,
      int& imageOffset,
      int& imageChunkLen);
  void writeEplPayload(
      TransceiverImpl* bus,
      const uint8_t* imageBuf,
      int& imageOffset,
      int imageChunkLen);
  // Create Firmware download complete command
  void createCdbCmdFwDownloadComplete();
  // Create Firmware image Run command
  void createCdbCmdFwImageRun();
  // Create Firmwae commit command
  void createCdbCmdFwCommit();
  // Create module general query command
  void createCdbCmdModuleQuery();
  // Create firmware feature info query command
  void createCdbCmdGetFwFeatureInfo();
  // Create firmware info query command (CMD 0x0100)
  void createCdbCmdGetFirmwareInfo();
  // Create Symbol Error Histogram command
  void createCdbCmdSymbolErrorHistogram(uint8_t datapathId, bool mediaSide);
  // Create Rx Error Histogram command
  void createCdbCmdRxErrorHistogram(uint8_t laneId, bool mediaSide);
  // Create vendor-specific Capabilities Advertisement command (CMD 0xA040)
  // querying support for the precoding commands 0xA082-0xA083
  void createCdbCmdPrecodingCapabilitiesAdvertisement();
  // Create vendor-specific GET_Precoding command (CMD 0xA083)
  void createCdbCmdGetPrecoding();
  // Create vendor-specific SET_Precoding command (CMD 0xA082) setting the host
  // and media side Tx and Rx precoding in one command
  void createCdbCmdSetPrecoding(const PrecodingLaneSettings& settings);
  // Create generic command structure
  void createCdbCmdGeneric(uint16_t commandCode, std::vector<uint8_t>& lplData);

  // Public function to run the CDB command on the module. An optional
  // timeout can be passed to override the default
  // FLAGS_cdb_command_timeout_usec.
  // cdbCmdCompleteFlagSupported enables polling the CdbCmdCompleteFlag1 before
  // reading command status.
  // delayAfterFwDownloadCompleteSec, when non-zero, is how long to wait after
  // issuing Firmware Download Complete and before polling for its status. It
  // is added on top of the command timeout rather than spent out of it. Kept
  // in whole seconds, and as uint32_t so it feeds sleep() without narrowing.
  bool cmisRunCdbCommand(
      TransceiverImpl* bus,
      std::optional<uint64_t> overrideTimeoutUsec = std::nullopt,
      bool cdbCmdCompleteFlagSupported = false,
      uint32_t delayAfterFwDownloadCompleteSec = 0);
  // Provide response data to caller
  uint8_t getResponseData(uint8_t** pResponse);

  // Utility functions for caller of this class
  void selectCdbPage(TransceiverImpl* bus);
  void setMsaPassword(TransceiverImpl* bus, uint32_t msaPw);

  // CDB block access functions for command code
  uint16_t getCdbCommandCode() const {
    return cdbFields_.cdbCommandCode;
  }
  // CDB block access functions for LPL length
  uint8_t getCdbLplLength() const {
    return cdbFields_.cdbLplLength;
  }
  // CDB block access functions for RLPL length
  uint8_t getCdbRlplLength() const {
    return cdbFields_.cdbRlplLength;
  }
  // CDB block access functions for LPL memory (120 Bytes)
  const uint8_t* getCdbLplFlatMemory() const {
    return cdbFields_.cdbLplMemory.cdbLplFlatMemory;
  }

  // Parse MaxDurationWrite from CDB command 0x0041 response
  // Returns the timeout in microseconds derived from MaxDurationWrite (bytes
  // 148-149) and MaxDurationCoding (byte 137, bit 3) per OIF-CMIS-05.3
  // specification. Returns 0 if the response doesn't contain sufficient data.
  uint64_t getMaxDurationWriteUsec() const {
    if (cdbFields_.cdbRlplLength < kCdbFwFeatureMinRlplLength) {
      return 0;
    }

    // MaxDurationCoding bit 3: 0 = 1ms multiplier, 1 = 10ms multiplier
    uint8_t maxDurationCoding =
        cdbFields_.cdbLplMemory
            .cdbLplFlatMemory[kCdbFwFeatureMaxDurationCodingOffset];
    uint32_t multiplierMs =
        (maxDurationCoding & kCdbFwFeatureMaxDurationCodingMask) ? 10 : 1;

    // MaxDurationWrite U16 big-endian
    uint16_t maxDurationWrite =
        (static_cast<uint16_t>(
             cdbFields_.cdbLplMemory
                 .cdbLplFlatMemory[kCdbFwFeatureMaxDurationWriteHiOffset])
         << 8) |
        static_cast<uint16_t>(
            cdbFields_.cdbLplMemory
                .cdbLplFlatMemory[kCdbFwFeatureMaxDurationWriteLoOffset]);

    // Convert to microseconds: maxDurationWrite * multiplierMs * 1000
    return static_cast<uint64_t>(maxDurationWrite) * multiplierMs * 1000;
  }

  uint64_t getCdbWaitTimeMsec() {
    return commandBlockCdbWaitTime_.count();
  }

  uint64_t getMemoryWriteTimeMsec() {
    return memoryWriteTime_.count();
  }

  // Returns the CDB command status from the last cmisRunCdbCommand() call
  uint8_t getLastCdbStatus() const {
    return lastCdbStatus_;
  }

  // Parse firmware build number from CDB command 0x0100 response.
  // Returns the build number of the running firmware bank, or std::nullopt
  // if the response is too short or neither bank is marked as running.
  std::optional<uint16_t> getFwBuildNumber() const {
    if (cdbFields_.cdbRlplLength < kCdbFwInfoMinRlplLength) {
      return std::nullopt;
    }
    const uint8_t* resp = cdbFields_.cdbLplMemory.cdbLplFlatMemory;
    uint8_t fwStatus = resp[kCdbFwInfoFwStatusOffset];
    bool bankARunning = (fwStatus & kCdbFwInfoBankARunningMask) != 0;
    bool bankBRunning = (fwStatus & kCdbFwInfoBankBRunningMask) != 0;
    if (bankARunning) {
      return (resp[kCdbFwInfoImageABuildHiOffset] << 8) |
          resp[kCdbFwInfoImageABuildLoOffset];
    } else if (bankBRunning) {
      return (resp[kCdbFwInfoImageBBuildHiOffset] << 8) |
          resp[kCdbFwInfoImageBBuildLoOffset];
    }
    return std::nullopt;
  }

  // Parse the CDB command support bitmask from CDB command 0xA040 response.
  // Returns std::nullopt if the response is empty or RLPLLen is above the LPL
  // size.
  std::optional<uint8_t> getPrecodingSupportMask() const;

  // Read the CDB command 0xA040 support bitmask from the EPL (page A0h)
  static uint8_t readPrecodingSupportMaskFromEpl(TransceiverImpl* bus);

  // Parse precoding capabilities and operational status from CDB command
  // 0xA083 response. Returns std::nullopt if the response is too short.
  std::optional<CdbPrecodingInfo> getPrecodingInfo() const;

 private:
  // Data block
  struct __attribute__((__packed__)) {
    uint16_t cdbCommandCode; // Reg 128-129
    uint16_t cdbEplLength; // Reg 130-131
    uint8_t cdbLplLength; // Reg 132
    uint8_t cdbChecksum; // Reg 133
    uint8_t cdbRlplLength; // Reg 134
    uint8_t cdbRlplChecksum; // Reg 135
    union {
      uint8_t cdbLplFlatMemory[kCdbLplMemoryLength]; // Reg 136-255
      struct {
        uint32_t cdbImageSize; // Reg 136-139
        uint32_t reserved;
        uint8_t cdbImageHeader[kCdbFwDnldStartMaxHeaderLen]; // Reg 144-255
      } cdbFwDnldStartData;

      struct {
        uint32_t address; // Reg 136-139
        uint8_t image[116]; // Reg 140-255
      } cdbFwDnldImageData;
    } cdbLplMemory;
  } cdbFields_;

  std::chrono::duration<uint32_t, std::milli> commandBlockCdbWaitTime_{0};
  std::chrono::duration<uint32_t, std::milli> memoryWriteTime_{0};
  uint8_t lastCdbStatus_{0};
  uint64_t cdbWriteDelayUsec_;

  // Utility function to compute the One's complement sum
  uint8_t onesComplementSum();

  // Function to reset this data block
  void resetCdbBlock() {
    memset(&cdbFields_, 0, sizeof(cdbFields_));
  }

  void i2cWriteAndContinue(
      TransceiverImpl* bus,
      uint8_t i2cAddress,
      int offset,
      int length,
      const uint8_t* buf,
      int page);
};

} // namespace facebook::fboss
