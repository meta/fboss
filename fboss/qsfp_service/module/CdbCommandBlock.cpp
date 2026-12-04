// Copyright 2004-present Facebook. All Rights Reserved.

#include "fboss/qsfp_service/module/CdbCommandBlock.h"

#include <algorithm>
#include <chrono>

#include <fmt/core.h>
#include <folly/logging/xlog.h>
#include <gflags/gflags.h>

#include "fboss/qsfp_service/module/TransceiverImpl.h"

#include "fboss/qsfp_service/module/cmis/gen-cpp2/cmis_types.h"

// All the CDB commands finishes well within 2 seconds but one particular DSP
// firmware download takes too much time. During this each CDB command takes
// average 5 seconds, so setting timeout to 20 seconds.

// FR4 Lite requires increasing the CDB command timeout to 120s to allow modules
// that are currently failing upgrade to pass.
DEFINE_int32(
    cdb_command_timeout_usec,
    20000000,
    "Timeout (usec) for CDB command completion. When explicitly set, overrides "
    "MaxDurationWrite from CDB command 0x0041. When not set, "
    "MaxDurationWrite is used (capped at 120s).");

namespace facebook::fboss {

// CDB command definitions
static constexpr uint16_t kCdbCommandFirmwareDownloadStart = 0x0101;
static constexpr uint16_t kCdbCommandFirmwareDownloadImageLpl = 0x0103;
static constexpr uint16_t kCdbCommandFirmwareDownloadImageEpl = 0x0104;
static constexpr uint16_t kCdbCommandFirmwareDownloadComplete = 0x0107;
static constexpr uint16_t kCdbCommandFirmwareDownloadRun = 0x0109;
static constexpr uint16_t kCdbCommandFirmwareDownloadCommit = 0x010a;
static constexpr uint16_t kCdbCommandFirmwareDownloadFeature = 0x0041;
static constexpr uint16_t kCdbCommandGetFirmwareInfo = 0x0100;
static constexpr uint16_t kCdbCommandModuleQuery = 0x0000;
static constexpr uint16_t kCdbCommandSymbolErrorHistogram = 0x9000;
static constexpr uint16_t kCdbCommandRxErrorHistogram = 0x9001;
static constexpr uint16_t kCdbCommandVsCapabilitiesAdvertisement = 0xA040;
static constexpr uint16_t kCdbCommandSetPrecoding = 0xA082;
static constexpr uint16_t kCdbCommandGetPrecoding = 0xA083;

// SET_Precoding (0xA082) LPL layout: host Tx, host Rx, media Tx and media Rx
// fields of two bytes each, with two bits per lane
static constexpr uint8_t kCdbSetPrecodingLplLength = 8;
static constexpr int kCdbSetPrecodingHostTxOffset = 0;
static constexpr int kCdbSetPrecodingHostRxOffset = 2;
static constexpr int kCdbSetPrecodingMediaTxOffset = 4;
static constexpr int kCdbSetPrecodingMediaRxOffset = 6;
static constexpr uint8_t kCdbSetPrecodingEnable = 1;
static constexpr uint8_t kCdbSetPrecodingDisable = 2;
static constexpr int kCdbSetPrecodingNumLanes = 8;

// CDB command busy status values (internal to CDB polling loop)
static constexpr uint8_t kCdbCommandStatusReadFailureUnknown = 0x00;
static constexpr uint8_t kCdbCommandStatusBusyUnknown = 0x80;
static constexpr uint8_t kCdbCommandStatusBusyCmdCaptured = 0x81;
static constexpr uint8_t kCdbCommandStatusBusyCmdCheck = 0x82;
static constexpr uint8_t kCdbCommandStatusBusyCmdExec = 0x83;

constexpr int cdbCommandErrorIntervalUsec = 100000;
constexpr int cdbCommandStatusPollIntervalUsec = 10000;

constexpr int delayAfterFwCommitUsec = 200000; // 200 ms

// CMIS firmware related register offsets
constexpr uint8_t kCdbCommandStatusReg = 37;
constexpr uint8_t kModuleFlagReg = 8;
constexpr uint8_t kModulePasswordEntryReg = 122;
constexpr uint8_t kPageSelectReg = 127;
constexpr uint8_t kCdbCommandMsbReg = 128;
constexpr uint8_t kCdbCommandLsbReg = 129;
constexpr uint8_t kCdbRlplLengthReg = 134;
constexpr int kCdbEplFirstPage = 0xa0;
constexpr int kCdbEplStartReg = 128;

// CdbCmdCompleteFlag1 is at byte 8, bit 6 (page 00h lower memory)
constexpr uint8_t kCdbCmdCompleteFlag1Mask = 0x40;

// CMIS command
constexpr int kCmisCommand = static_cast<int>(CmisField::CDB_COMMAND);

/*
 * i2cWriteAndContinue
 * Local function to perform the i2c write to module and continue in case of
 * error. This is used during firmware upgrade where huge number of i2c
 * transactions are going on
 */
void CdbCommandBlock::i2cWriteAndContinue(
    TransceiverImpl* bus,
    uint8_t i2cAddress,
    int offset,
    int length,
    const uint8_t* buf,
    int page) {
  auto startTime = std::chrono::steady_clock::now();

  try {
    /* sleep override */
    bus->writeTransceiver(
        {i2cAddress, offset, length, page},
        buf,
        cdbWriteDelayUsec_,
        kCmisCommand);
  } catch (const std::exception& e) {
    XLOG(INFO) << "write() raised exception: Sleep for 100ms and continue: "
               << e.what();
    /* sleep override */
    usleep(cdbCommandErrorIntervalUsec);
  }

  auto writeTime = std::chrono::steady_clock::now() - startTime;
  memoryWriteTime_ +=
      std::chrono::duration_cast<std::chrono::milliseconds>(writeTime) -
      std::chrono::milliseconds(cdbWriteDelayUsec_ / 1000);
}

/*
 * cmisRunCdbCommand
 *
 * This function runs a CDB command on a CMIS module. The CDB command can be
 * accessed on page 0x9f. The command block except the op-code needs to be
 * written first. The command op-code gets written at offset 128, 128. The
 * write to 129 causes command to run. After this wait for command status to
 * become successful. For some command the result is returned in CDB LPL memory
 *
 * An optional timeout can be passed to override the default
 * FLAGS_cdb_command_timeout_usec (e.g. for firmware upgrade commands).
 */
bool CdbCommandBlock::cmisRunCdbCommand(
    TransceiverImpl* bus,
    std::optional<uint64_t> overrideTimeoutUsec,
    bool cdbCmdCompleteFlagSupported,
    uint32_t delayAfterFwDownloadCompleteSec) {
  // Command block length is 8 plus lpl memory length
  int len = this->cdbFields_.cdbLplLength + 8;

  uint8_t page = kCdbPage;
  bus->writeTransceiver(
      {TransceiverAccessParameter::ADDR_QSFP, kPageSelectReg, 1, kLowerPage},
      &page,
      POST_I2C_WRITE_NO_DELAY_US,
      kCmisCommand);

  // Since we are going to write byte 2 to len-1 in the module CDB memory
  // without interpreting it so let's take uint8_t* pointer here and do it
  const uint8_t* buf = (uint8_t*)this;
  uint8_t bufIndex = 2;
  uint8_t regOffset = 130;

  // As per the I2c bus files it looks like we can't write more than 63 bytes
  // in one go. So we will divide the write operation in the chunk of 32 bytes
  // and do the write. We will divide the buf[2] to buf[len-1] block in chunk
  // of 32 bytes do one write for each chunk. For last chunk we will do one
  // write
  int WRITE_BLOCK_SIZE = 32;
  int numBlock = (len - bufIndex) / WRITE_BLOCK_SIZE;

  for (int i = 0; i < numBlock; i++) {
    i2cWriteAndContinue(
        bus,
        TransceiverAccessParameter::ADDR_QSFP,
        regOffset,
        WRITE_BLOCK_SIZE,
        &buf[bufIndex],
        kCdbPage);

    regOffset += WRITE_BLOCK_SIZE;
    bufIndex += WRITE_BLOCK_SIZE;
  }

  // Write last chunk
  if (bufIndex < len) {
    i2cWriteAndContinue(
        bus,
        TransceiverAccessParameter::ADDR_QSFP,
        regOffset,
        len - bufIndex,
        &buf[bufIndex],
        kCdbPage);
  }

  // Now write the first two byte which is CDB command register. The write to
  // command register LSB will trigger the actual command

  i2cWriteAndContinue(
      bus,
      TransceiverAccessParameter::ADDR_QSFP,
      kCdbCommandMsbReg,
      1,
      &buf[0],
      kCdbPage);
  i2cWriteAndContinue(
      bus,
      TransceiverAccessParameter::ADDR_QSFP,
      kCdbCommandLsbReg,
      1,
      &buf[1],
      kCdbPage);

  // Special handling for COMMIT command
  if (this->cdbFields_.cdbCommandCode ==
      htons(kCdbCommandFirmwareDownloadCommit)) {
    /* Module could disable i2c after executing the commit command. So add a
     * delay before checking CDB status
     */
    /* sleep override */
    usleep(delayAfterFwCommitUsec);
  }

  uint64_t timeoutUsec =
      overrideTimeoutUsec.value_or(FLAGS_cdb_command_timeout_usec);

  // Now read the CDB command status register till the status becomes success
  // or fail
  uint8_t status = 0;
  const bool delayAfterFwDownloadComplete = this->cdbFields_.cdbCommandCode ==
          htons(kCdbCommandFirmwareDownloadComplete) &&
      delayAfterFwDownloadCompleteSec > 0;
  auto startTime = std::chrono::steady_clock::now();
  // The poll interval and the post-download-complete delay below are both
  // spent before the first status read, so they have to be added on top of
  // timeoutUsec - otherwise they eat into the polling budget and a delay
  // larger than the timeout would make the loop expire immediately.
  auto finishTime =
      startTime +
      std::chrono::microseconds(
          timeoutUsec + cdbCommandStatusPollIntervalUsec) +
      std::chrono::seconds(
          delayAfterFwDownloadComplete ? delayAfterFwDownloadCompleteSec : 0);
  /* sleep override */
  usleep(cdbCommandStatusPollIntervalUsec);

  if (delayAfterFwDownloadComplete) {
    XLOG(INFO) << fmt::format(
        "Sleeping for {:d} s after CDB command {:#06x} (Firmware Download Complete)",
        delayAfterFwDownloadCompleteSec,
        kCdbCommandFirmwareDownloadComplete);
    /* sleep override */
    sleep(delayAfterFwDownloadCompleteSec);
  }

  while (true) {
    // If CdbCmdCompleteFlag is supported, wait for it to be set before
    // reading the command status register
    bool cdbCmdCompleteFlagTimedOut = false;
    if (cdbCmdCompleteFlagSupported) {
      uint8_t moduleFlag = 0;
      try {
        bus->readTransceiver(
            {TransceiverAccessParameter::ADDR_QSFP,
             kModuleFlagReg,
             1,
             kLowerPage},
            &moduleFlag,
            kCmisCommand);
      } catch (const std::exception& e) {
        XLOG(INFO) << fmt::format(
            "cmisRunCdbCommand Mod{:d}: Failed to read CdbCmdCompleteFlag1: {}",
            bus->getNum(),
            e.what());
      }
      if (!(moduleFlag & kCdbCmdCompleteFlag1Mask)) {
        auto currTime = std::chrono::steady_clock::now();
        if (currTime > finishTime) {
          XLOG(INFO) << fmt::format(
              "cmisRunCdbCommand Mod{:d}: CdbCmdCompleteFlag1 not set, timed out, falling through to read status register",
              bus->getNum());
          cdbCmdCompleteFlagTimedOut = true;
        } else {
          /* sleep override */
          usleep(cdbCommandStatusPollIntervalUsec);
          continue;
        }
      }
    }

    try {
      bus->readTransceiver(
          {TransceiverAccessParameter::ADDR_QSFP,
           kCdbCommandStatusReg,
           1,
           kLowerPage},
          &status,
          kCmisCommand);
    } catch (const std::exception&) {
      XLOG(INFO) << fmt::format(
          "cmisRunCdbCommand Mod{:d}: read status raised exception: Sleep for 100ms and continue",
          bus->getNum());
      /* sleep override */
      usleep(cdbCommandErrorIntervalUsec);
      status = kCdbCommandStatusBusyCmdCaptured;
    }
    if (cdbCmdCompleteFlagTimedOut && status == kCdbCommandStatusSuccess) {
      XLOG(INFO) << fmt::format(
          "cmisRunCdbCommand Mod{:d}: CdbCmdCompleteFlag1 was not set but CDB status register reports success",
          bus->getNum());
    }
    if (status != kCdbCommandStatusBusyCmdCaptured &&
        status != kCdbCommandStatusBusyCmdCheck &&
        status != kCdbCommandStatusBusyCmdExec &&
        status != kCdbCommandStatusReadFailureUnknown &&
        status != kCdbCommandStatusBusyUnknown) {
      break;
    }

    auto currTime = std::chrono::steady_clock::now();
    if (currTime > finishTime) {
      XLOG(INFO) << fmt::format(
          "cmisRunCdbCommand Mod{:d}: Command status still busy, breaking out",
          bus->getNum());
      break;
    }
    /* sleep override */
    usleep(cdbCommandStatusPollIntervalUsec);
  }

  auto cdbWaitTime = std::chrono::steady_clock::now() - startTime;
  commandBlockCdbWaitTime_ +=
      std::chrono::duration_cast<std::chrono::milliseconds>(cdbWaitTime);

  lastCdbStatus_ = status;

  if (status != kCdbCommandStatusSuccess) {
    auto modId = bus->getNum();
    XLOG(INFO) << fmt::format(
        "cmisRunCdbCommand: Mod{:d}: CDB command {:#x}.{:#x} not successful, status {:#x}",
        modId,
        buf[0],
        buf[1],
        status);
    return false;
  }

  // Check if the CDB block has returned some information in the LPL memory

  bus->readTransceiver(
      {TransceiverAccessParameter::ADDR_QSFP, kCdbRlplLengthReg, 1, kCdbPage},
      &this->cdbFields_.cdbRlplLength,
      kCmisCommand);

  auto i2cReadWithRetry = [&](uint8_t i2cAddress,
                              int offset,
                              int length,
                              uint8_t* buf) {
    try {
      bus->readTransceiver(
          {i2cAddress, offset, length, kCdbPage}, buf, kCmisCommand);
    } catch (const std::exception&) {
      XLOG(INFO) << fmt::format(
          "cmisRunCdbCommand Mod{:d}: read generic raised exception: Sleep for 100ms and retry",
          bus->getNum());
      /* sleep override */
      usleep(cdbCommandErrorIntervalUsec);
      bus->readTransceiver(
          {i2cAddress, offset, length, kCdbPage}, buf, kCmisCommand);
    }
  };

  // If the CDB has returned some data (cdbRlplLength>0 indicates this) then
  // read the rlpl data from CDB's RLPL memory to the same given structure
  if (this->cdbFields_.cdbRlplLength > 0) {
    // While reading we can read upto 128 bytes so there no need to do
    // chunk of read here
    // Read the CDB's LPL memory content in our commandBlocks->cdbLplMemory
    uint8_t replyLength =
        std::min(this->cdbFields_.cdbRlplLength, kCdbLplMemoryLength);

    i2cReadWithRetry(
        TransceiverAccessParameter::ADDR_QSFP,
        136,
        replyLength,
        this->cdbFields_.cdbLplMemory.cdbLplFlatMemory);
  }
  return true;
}

/*
 * createCdbCmdFwDownloadStart
 *
 * Creates CDB firmware download start command block. This command puts the
 * image header in command block lpl memory, overall image length. The function
 * returns the current image offset after reading the header
 */
void CdbCommandBlock::createCdbCmdFwDownloadStart(
    uint8_t startCommandPayloadSize,
    int imageLen,
    int& imageOffset,
    const uint8_t* imageBuf) {
  resetCdbBlock();
  cdbFields_.cdbCommandCode = htons(kCdbCommandFirmwareDownloadStart);
  cdbFields_.cdbEplLength = 0;

  // Clamp imageChunkLen to prevent stack buffer overflow:
  // startCommandPayloadSize comes from module CDB reply (uint8_t, max 255) but
  // cdbImageHeader is only 112 bytes.
  int imageChunkLen = std::min(
      static_cast<int>(startCommandPayloadSize),
      static_cast<int>(kCdbFwDnldStartMaxHeaderLen));
  cdbFields_.cdbLplLength = imageChunkLen + 8;

  cdbFields_.cdbLplMemory.cdbFwDnldStartData.cdbImageSize = htonl(imageLen);

  for (imageOffset = 0; imageOffset < imageChunkLen; imageOffset++) {
    cdbFields_.cdbLplMemory.cdbFwDnldStartData.cdbImageHeader[imageOffset] =
        imageBuf[imageOffset];
  }

  cdbFields_.cdbChecksum = onesComplementSum();
}

/*
 * createCdbCmdFwDownloadImageLpl
 *
 * This function creates CDB command block for firmware image download. Upto
 * 116 bytes of firmware image is put in the lpl_memory region of this command
 * block. The image offset after reading the given number of bytes is returned
 * from this function.
 */
void CdbCommandBlock::createCdbCmdFwDownloadImageLpl(
    uint8_t startCommandPayloadSize,
    int imageLen,
    const uint8_t* imageBuf,
    int& imageOffset,
    int& imageChunkLen) {
  resetCdbBlock();
  cdbFields_.cdbCommandCode = htons(kCdbCommandFirmwareDownloadImageLpl);
  cdbFields_.cdbEplLength = 0;

  imageChunkLen = (imageLen - imageOffset > 116) ? 116 : imageLen - imageOffset;
  cdbFields_.cdbLplLength = imageChunkLen + 4;
  cdbFields_.cdbLplMemory.cdbFwDnldImageData.address =
      htonl(imageOffset - startCommandPayloadSize);

  for (int i = 0; i < imageChunkLen; i++, imageOffset++) {
    cdbFields_.cdbLplMemory.cdbFwDnldImageData.image[i] = imageBuf[imageOffset];
  }

  cdbFields_.cdbChecksum = onesComplementSum();
}

/*
 * createCdbCmdFwDownloadImageEpl
 *
 * This function creates CDB command block for firmware image download. This
 * function assumes that the firmware download will happen through module
 * EPL memory which is 2048 bytes external SRAM (faster) block.
 */
void CdbCommandBlock::createCdbCmdFwDownloadImageEpl(
    uint8_t startCommandPayloadSize,
    int imageLen,
    int& imageOffset,
    int& imageChunkLen) {
  resetCdbBlock();
  cdbFields_.cdbCommandCode = htons(kCdbCommandFirmwareDownloadImageEpl);

  imageChunkLen =
      (imageLen - imageOffset > 2048) ? 2048 : imageLen - imageOffset;
  cdbFields_.cdbEplLength = htons(imageChunkLen);

  cdbFields_.cdbLplLength = 4;
  cdbFields_.cdbLplMemory.cdbFwDnldImageData.address =
      htonl(imageOffset - startCommandPayloadSize);

  cdbFields_.cdbChecksum = onesComplementSum();
}

/*
 * writeEplPayload
 *
 * This function writes the image to EPL payload memory which is extrenal to
 * CDB but used by CDB. This memory needs to be written prior to issuing the
 * CDB command
 */
void CdbCommandBlock::writeEplPayload(
    TransceiverImpl* bus,
    const uint8_t* imageBuf,
    int& imageOffset,
    int imageChunkLen) {
  int WRITE_BLOCK_SIZE = 32;
  int finalImageOffset = imageOffset + imageChunkLen;
  uint8_t currPage = 0xa0;
  int currPageOffset = 128;

  // Set the page as 0xa0
  i2cWriteAndContinue(
      bus,
      TransceiverAccessParameter::ADDR_QSFP,
      kPageSelectReg,
      1,
      &currPage,
      kLowerPage);

  while (imageOffset < finalImageOffset) {
    // If the cuurent page offset has gone above 256 then move over to the
    // next page [a0..af]
    if (currPageOffset >= 256) {
      currPageOffset = 128;
      currPage++;
      i2cWriteAndContinue(
          bus,
          TransceiverAccessParameter::ADDR_QSFP,
          kPageSelectReg,
          1,
          &currPage,
          kLowerPage);
    }
    int i2cChunk = ((finalImageOffset - imageOffset) > WRITE_BLOCK_SIZE)
        ? WRITE_BLOCK_SIZE
        : (finalImageOffset - imageOffset);
    i2cWriteAndContinue(
        bus,
        TransceiverAccessParameter::ADDR_QSFP,
        currPageOffset,
        i2cChunk,
        &imageBuf[imageOffset],
        currPage);

    imageOffset += i2cChunk;
    currPageOffset += i2cChunk;
  }
}

/*
 * createCdbCmdFwDownloadComplete
 *
 * This function creates the CDB command block for firmware download complete
 * command.
 */
void CdbCommandBlock::createCdbCmdFwDownloadComplete() {
  resetCdbBlock();
  cdbFields_.cdbCommandCode = htons(kCdbCommandFirmwareDownloadComplete);
  cdbFields_.cdbEplLength = 0;

  cdbFields_.cdbLplLength = 0;
  cdbFields_.cdbChecksum = onesComplementSum();
}

/*
 * createCdbCmdFwImageRun
 *
 * This function creates the CDB command block for the new firmware image run
 * command. This creates "run immediate" command with a configurable delay
 * before reset occurs.
 *
 * Per OIF-CMIS-05.3 Table 9-28:
 * - Byte 136 (cdbLplFlatMemory[0]): Reserved = 0
 * - Byte 137 (cdbLplFlatMemory[1]): ImageToRun = 0 (Traffic affecting Reset)
 * - Bytes 138-139 (cdbLplFlatMemory[2-3]): DelayToReset (U16, big-endian)
 *   Indicates the delay in ms after receiving this command before a reset
 *   will occur.
 */
void CdbCommandBlock::createCdbCmdFwImageRun() {
  resetCdbBlock();
  cdbFields_.cdbCommandCode = htons(kCdbCommandFirmwareDownloadRun);
  cdbFields_.cdbEplLength = 0;

  cdbFields_.cdbLplLength = 4;

  // DelayToReset = 0x1388 (5000ms, 5 seconds) in big-endian format
  // This gives the host time to read the CdbStatus message before reset
  constexpr uint16_t delayToResetMs = 5000;
  cdbFields_.cdbLplMemory.cdbLplFlatMemory[2] =
      (delayToResetMs >> 8) & 0xFF; // High byte = 0x13
  cdbFields_.cdbLplMemory.cdbLplFlatMemory[3] =
      delayToResetMs & 0xFF; // Low byte = 0x88

  cdbFields_.cdbChecksum = onesComplementSum();
}

/*
 * createCdbCmdFwCommit
 *
 * This function creates the firmware commit command. This will commit the
 * previously downloaded image to module's memory. Thsi command works
 * differently in different module.
 */
void CdbCommandBlock::createCdbCmdFwCommit() {
  resetCdbBlock();
  cdbFields_.cdbCommandCode = htons(kCdbCommandFirmwareDownloadCommit);
  cdbFields_.cdbEplLength = 0;

  cdbFields_.cdbLplLength = 0;
  cdbFields_.cdbChecksum = onesComplementSum();
}

/*
 * createCdbCmdModuleQuery
 *
 * Creates CDB Module query command. This command returns the data with module
 * and its firmware related information.
 * Note: When the module firmware is corrupted or it is in bootloader mode
 * then this command may fail.
 */
void CdbCommandBlock::createCdbCmdModuleQuery() {
  resetCdbBlock();
  cdbFields_.cdbCommandCode = htons(kCdbCommandModuleQuery);
  cdbFields_.cdbEplLength = 0;

  cdbFields_.cdbLplLength = 2;
  cdbFields_.cdbChecksum = onesComplementSum();
}

/*
 * createCdbCmdGetFwFeatureInfo
 *
 * Creates CDB Firmware Feature Info get command block. This command returns
 * important information about firmware upgrade feature on the module.
 * Note: When the module firmware is corrupted or it is in bootloader mode
 * then this command may fail.
 */
void CdbCommandBlock::createCdbCmdGetFwFeatureInfo() {
  resetCdbBlock();
  cdbFields_.cdbCommandCode = htons(kCdbCommandFirmwareDownloadFeature);
  cdbFields_.cdbEplLength = 0;

  cdbFields_.cdbLplLength = 0;
  cdbFields_.cdbChecksum = onesComplementSum();
}

/*
 * createCdbCmdGetFirmwareInfo
 *
 * Creates CDB Get Firmware Info command block (CMD 0x0100). This command
 * returns the firmware versions and firmware default running images that
 * reside in the module. The reply data includes firmware images A, B and
 * either a factory or boot firmware image version.
 * Reply Data (LPL):
 *   Byte 136: FirmwareStatus - Bitmask for FW Status (Bank A/B)
 *   Byte 137: ImageInformation - Bit flags for image info availability
 *   Byte 138-139: Image A Major/Minor revision
 *   Bytes 140-141: Image A build number
 *   Bytes 142-173: Image A extra string
 *   Byte 174-175: Image B Major/Minor revision
 *   Bytes 176-177: Image B build number
 *   Bytes 178-209: Image B extra string
 *   Byte 210-211: Factory/Boot Major/Minor revision
 *   Bytes 212-213: Factory/Boot build number
 *   Bytes 214-245: Factory/Boot extra string
 */
void CdbCommandBlock::createCdbCmdGetFirmwareInfo() {
  resetCdbBlock();
  cdbFields_.cdbCommandCode = htons(kCdbCommandGetFirmwareInfo);
  cdbFields_.cdbEplLength = 0;

  cdbFields_.cdbLplLength = 0;
  cdbFields_.cdbChecksum = onesComplementSum();
}

/*
 * createCdbCmdSymbolErrorHistogram
 *
 * This function creates the CDB command block to get the Symbol Error Histogram
 * data for a data path on Media/Host side. The datapath id is 0 based and
 * corresponds to the software port
 */
void CdbCommandBlock::createCdbCmdSymbolErrorHistogram(
    uint8_t datapathId,
    bool mediaSide) {
  resetCdbBlock();
  cdbFields_.cdbCommandCode = htons(kCdbCommandSymbolErrorHistogram);
  cdbFields_.cdbEplLength = 0;
  cdbFields_.cdbLplLength = 3;

  cdbFields_.cdbLplMemory.cdbLplFlatMemory[1] = datapathId;
  cdbFields_.cdbLplMemory.cdbLplFlatMemory[2] = mediaSide ? 0x0 : 0x1;
  cdbFields_.cdbChecksum = onesComplementSum();
}

/*
 * createCdbCmdRxErrorHistogram
 *
 * This function creates the CDB command block to get the Rx Error Histogram
 * data for a lane on Media/Host side
 */
void CdbCommandBlock::createCdbCmdRxErrorHistogram(
    uint8_t laneId,
    bool mediaSide) {
  resetCdbBlock();
  cdbFields_.cdbCommandCode = htons(kCdbCommandRxErrorHistogram);
  cdbFields_.cdbEplLength = 0;
  cdbFields_.cdbLplLength = 4;

  cdbFields_.cdbLplMemory.cdbLplFlatMemory[1] = laneId;
  cdbFields_.cdbLplMemory.cdbLplFlatMemory[2] = mediaSide ? 0x0 : 0x1;
  cdbFields_.cdbChecksum = onesComplementSum();
}

/*
 * createCdbCmdPrecodingCapabilitiesAdvertisement
 *
 * Creates the vendor-specific Capabilities Advertisement command (CMD 0xA040)
 * asking the module whether it implements the SET_Precoding (0xA082) and
 * GET_Precoding (0xA083) commands. The reply is a bitmask with one bit per
 * command, starting at the requested CdbCodeRangeStart.
 * Command Data (LPL):
 *   Bytes 136-137: CdbCodeRangeStart (0xA082)
 *   Bytes 138-139: RangeLength (2)
 */
void CdbCommandBlock::createCdbCmdPrecodingCapabilitiesAdvertisement() {
  resetCdbBlock();
  cdbFields_.cdbCommandCode = htons(kCdbCommandVsCapabilitiesAdvertisement);
  cdbFields_.cdbEplLength = 0;
  cdbFields_.cdbLplLength = 4;

  constexpr uint16_t kRangeLength = 2;
  auto* lpl = cdbFields_.cdbLplMemory.cdbLplFlatMemory;
  lpl[0] = kCdbCommandSetPrecoding >> 8;
  lpl[1] = kCdbCommandSetPrecoding & 0xff;
  lpl[2] = kRangeLength >> 8;
  lpl[3] = kRangeLength & 0xff;
  cdbFields_.cdbChecksum = onesComplementSum();
}

/*
 * createCdbCmdGetPrecoding
 *
 * Creates the vendor-specific GET_Precoding command (CMD 0xA083). The reply
 * carries the precoding override capabilities and the operational per-lane
 * precoding of the host and media side.
 */
void CdbCommandBlock::createCdbCmdGetPrecoding() {
  resetCdbBlock();
  cdbFields_.cdbCommandCode = htons(kCdbCommandGetPrecoding);
  cdbFields_.cdbEplLength = 0;

  cdbFields_.cdbLplLength = 0;
  cdbFields_.cdbChecksum = onesComplementSum();
}

/*
 * Fills one two byte SET_Precoding field: enable on the owned lanes set in
 * enabledLanes, disable on the other owned lanes and no change on the rest.
 */
static void fillSetPrecodingField(
    uint8_t* field,
    uint8_t ownedLanes,
    uint8_t enabledLanes) {
  for (int lane = 0; lane < kCdbSetPrecodingNumLanes; lane++) {
    if (!(ownedLanes & (1 << lane))) {
      continue;
    }
    const uint8_t value = (enabledLanes & (1 << lane))
        ? kCdbSetPrecodingEnable
        : kCdbSetPrecodingDisable;
    field[lane / 4] |= value << ((lane % 4) * 2);
  }
}

/*
 * createCdbCmdSetPrecoding
 *
 * Creates the vendor-specific SET_Precoding command (CMD 0xA082) that sets the
 * host and media side Tx and Rx precoding in one command, as described in
 * PrecodingLaneSettings. The module stores the setting and only applies it on
 * the next ApplyDPInit or ApplyImmediate.
 * Command Data (LPL), two bits per lane (0: no change, 1: enable, 2: disable):
 *   Bytes 136-137: host Tx, Bytes 138-139: host Rx
 *   Bytes 140-141: media Tx, Bytes 142-143: media Rx
 * Within each two byte field, the first byte carries lanes 3..0 and the second
 * byte carries lanes 7..4, with the lowest lane in bits [1:0].
 */
void CdbCommandBlock::createCdbCmdSetPrecoding(
    const PrecodingLaneSettings& settings) {
  resetCdbBlock();
  cdbFields_.cdbCommandCode = htons(kCdbCommandSetPrecoding);
  cdbFields_.cdbEplLength = 0;
  cdbFields_.cdbLplLength = kCdbSetPrecodingLplLength;

  auto* lpl = cdbFields_.cdbLplMemory.cdbLplFlatMemory;
  fillSetPrecodingField(
      &lpl[kCdbSetPrecodingHostTxOffset],
      settings.hostLanes,
      settings.hostTxLanes);
  fillSetPrecodingField(
      &lpl[kCdbSetPrecodingHostRxOffset],
      settings.hostLanes,
      settings.hostRxLanes);
  fillSetPrecodingField(
      &lpl[kCdbSetPrecodingMediaTxOffset],
      settings.mediaLanes,
      settings.mediaTxLanes);
  fillSetPrecodingField(
      &lpl[kCdbSetPrecodingMediaRxOffset],
      settings.mediaLanes,
      settings.mediaRxLanes);
  cdbFields_.cdbChecksum = onesComplementSum();
}

/*
 * getPrecodingSupportMask
 *
 * Returns the CDB command support bitmask from the CDB command 0xA040 reply.
 */
std::optional<uint8_t> CdbCommandBlock::getPrecodingSupportMask() const {
  if (cdbFields_.cdbRlplLength < 1 ||
      cdbFields_.cdbRlplLength > kCdbLplMemoryLength) {
    return std::nullopt;
  }
  return cdbFields_.cdbLplMemory.cdbLplFlatMemory[0];
}

/*
 * readPrecodingSupportMaskFromEpl
 *
 * Reads the CDB command support bitmask of the CDB command 0xA040 reply from
 * the first byte of the EPL (page A0h byte 128). Some modules reply there and
 * report an RLPLLen above the LPL size.
 */
uint8_t CdbCommandBlock::readPrecodingSupportMaskFromEpl(TransceiverImpl* bus) {
  uint8_t page = kCdbEplFirstPage;
  bus->writeTransceiver(
      {TransceiverAccessParameter::ADDR_QSFP, kPageSelectReg, 1, kLowerPage},
      &page,
      POST_I2C_WRITE_NO_DELAY_US,
      kCmisCommand);
  uint8_t supportMask = 0;
  bus->readTransceiver(
      {TransceiverAccessParameter::ADDR_QSFP,
       kCdbEplStartReg,
       1,
       kCdbEplFirstPage},
      &supportMask,
      kCmisCommand);
  return supportMask;
}

/*
 * getPrecodingInfo
 *
 * Returns the precoding capabilities and operational status from the CDB
 * command 0xA083 reply.
 */
std::optional<CdbPrecodingInfo> CdbCommandBlock::getPrecodingInfo() const {
  if (cdbFields_.cdbRlplLength < kCdbPrecodingMinRlplLength) {
    return std::nullopt;
  }
  const uint8_t* resp = cdbFields_.cdbLplMemory.cdbLplFlatMemory;
  const uint8_t capability = resp[kCdbPrecodingCapabilityOffset];

  CdbPrecodingInfo info;
  info.hostPrecodingOverrideSupported =
      (capability & kCdbPrecodingHostOverrideSupportedMask) != 0;
  info.mediaPrecodingOverrideSupported =
      (capability & kCdbPrecodingMediaOverrideSupportedMask) != 0;
  if (capability & kCdbPrecodingHostOperationalValidMask) {
    info.hostTxLanes = resp[kCdbPrecodingOperHostTxOffset];
    info.hostRxLanes = resp[kCdbPrecodingOperHostRxOffset];
  }
  if (capability & kCdbPrecodingMediaOperationalValidMask) {
    info.mediaTxLanes = resp[kCdbPrecodingOperMediaTxOffset];
    info.mediaRxLanes = resp[kCdbPrecodingOperMediaRxOffset];
  }
  return info;
}

/*
 * createCdbCmdGeneric
 *
 * Creates CDB firmware download start command block. This command puts the
 * image header in command block lpl memory, overall image length. The function
 * returns the current image offset after reading the header
 */
void CdbCommandBlock::createCdbCmdGeneric(
    uint16_t commandCode,
    std::vector<uint8_t>& lplData) {
  resetCdbBlock();
  cdbFields_.cdbCommandCode = htons(commandCode);
  cdbFields_.cdbEplLength = 0;

  cdbFields_.cdbLplLength = lplData.size();

  int memIndex = 0;
  for (auto& lplByte : lplData) {
    cdbFields_.cdbLplMemory.cdbLplFlatMemory[memIndex++] = lplByte;
  }

  cdbFields_.cdbChecksum = onesComplementSum();
}

/*
 * getResponseData
 *
 * Get the CDB response data from module and return to caller.
 */
uint8_t CdbCommandBlock::getResponseData(uint8_t** pResponse) {
  *pResponse = cdbFields_.cdbLplMemory.cdbLplFlatMemory;
  return std::min(cdbFields_.cdbRlplLength, kCdbLplMemoryLength);
}

/*
 * onesComplementSum
 *
 * This function provides one's complemenet sum for a range of bytes. This is
 * required for the CDB command because the whole CDB block is protected by one
 * complement sum
 */
uint8_t CdbCommandBlock::onesComplementSum() {
  uint8_t* buf = (uint8_t*)&cdbFields_;
  uint16_t sum = 0;
  uint8_t result;
  int i;
  int len = cdbFields_.cdbLplLength + 8;

  for (i = 0; i < len; i++) {
    sum += buf[i];
  }
  sum = ~sum;
  result = sum & 0xff;
  return result;
}

/*
 * selectCdbPage
 *
 * Selects the CDB page (0x9f) for the module
 */
void CdbCommandBlock::selectCdbPage(TransceiverImpl* bus) {
  uint8_t page = kCdbPage;
  bus->writeTransceiver(
      {TransceiverAccessParameter::ADDR_QSFP, kPageSelectReg, 1, kLowerPage},
      &page,
      POST_I2C_WRITE_NO_DELAY_US,
      kCmisCommand);
}

/*
 * setMsaPassword
 *
 * Sets the MSA password for the module. The caller needs to send 4 byte
 * password in big-endian format
 */
void CdbCommandBlock::setMsaPassword(TransceiverImpl* bus, uint32_t msaPw) {
  std::array<uint8_t, 4> msaPwArray;
  for (int i = 0; i < 4; i++) {
    msaPwArray[i] = (msaPw >> (3 - i) * 8) & 0xFF;
  }
  bus->writeTransceiver(
      {TransceiverAccessParameter::ADDR_QSFP,
       kModulePasswordEntryReg,
       4,
       kLowerPage},
      msaPwArray.data(),
      POST_I2C_WRITE_NO_DELAY_US,
      kCmisCommand);
}

} // namespace facebook::fboss
