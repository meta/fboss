// Copyright 2004-present Facebook. All Rights Reserved.

#include "fboss/qsfp_service/module/FirmwareUpgrader.h"

#include <algorithm>
#include <chrono>
#include <utility>

#include <fmt/core.h>
#include <folly/Conv.h>
#include <folly/File.h>
#include <folly/FileUtil.h>
#include <folly/init/Init.h>
#include <folly/io/IOBuf.h>
#include <folly/logging/xlog.h>
#include <gflags/gflags.h>
#include <glog/logging.h>

#include "fboss/qsfp_service/module/TransceiverImpl.h"

#include "fboss/qsfp_service/module/cmis/gen-cpp2/cmis_types.h"

using folly::MutableByteRange;
using folly::StringPiece;
using std::make_pair;
using std::pair;
using std::chrono::seconds;
using std::chrono::steady_clock;
using namespace facebook::fboss;

DECLARE_int32(cdb_command_timeout_usec);

namespace facebook::fboss {

// CMIS firmware related register offsets
constexpr uint8_t kfirmwareVersionReg = 39;
constexpr uint8_t kModulePasswordEntryReg = 122;
constexpr uint8_t kPageSelectReg = 127;

// MEDIA_INTERFACE_TECHNOLOGY register (Page 00h, Byte 212)
constexpr uint8_t kMediaInterfaceTechnologyReg = 212;
constexpr uint8_t kPage0 = 0x00;
constexpr uint8_t kCBandTunableLaser = 0x10;
constexpr uint8_t kLBandTunableLaser = 0x11;
constexpr uint8_t kCdbAdvertisementReg = 163;
constexpr uint8_t kCdbAdvertisementPage = 0x01;

// CDB advertisement byte 163, bits 7-6 indicate CdbInstancesSupported
constexpr uint8_t kCdbInstancesSupportedMask = 0xc0;
constexpr uint8_t kCdbInstancesSupportedShift = 6;
constexpr uint8_t kCdbOneCdbInstance = 0x01;

constexpr int moduleDatapathInitDurationUsec = 5000000;

constexpr int moduleReadyAfterFirmwareRunUsec = 100 * 1000; // 100ms

// Tunable (coherent) modules need a settling period after Firmware Download
// Complete before their CDB status can be polled
constexpr uint32_t kDelayAfterFwDownloadCompleteSec = 30;

// Module ready state polling constants
constexpr int kModuleReadyPollTimeoutUsec = 120 * 1000 * 1000; // 120 seconds
constexpr int kModuleReadyPollIntervalUsec = 500 * 1000; // 0.5 seconds
constexpr uint8_t kModuleStateReg = 3; // Page 0, byte 3
constexpr uint8_t kModuleStateMask = 0x0E; // Bits 1-3
constexpr uint8_t kModuleStateBitshift = 1;
constexpr uint8_t kModuleStateReady = 0x03; // ModuleReady state value

// CMIS FW Upgrade
constexpr int kFwUpgrade = static_cast<int>(CmisField::FW_UPGRADE);

/*
 * CmisFirmwareUpgrader
 *
 * This is one of the two constructor and it will be invoked if the upgrader
 * is called from qsfp_service process. The caller will get the FbossFirmware
 * object and using that this CmisFirmwareUpgrader will be created. This
 * function will load the image file to IOBuf and get image pointer to use in
 * loading the firmware
 */
CmisFirmwareUpgrader::CmisFirmwareUpgrader(
    TransceiverImpl* bus,
    unsigned int modId,
    FbossFirmware* fbossFirmware,
    uint8_t cmisMajorRevision,
    uint64_t cdbWriteDelayUsec)
    : bus_(bus),
      moduleId_(modId),
      fbossFirmware_(fbossFirmware),
      cmisMajorRevision_(cmisMajorRevision),
      msaPasswordRequired_(
          cmisMajorRevision < kMsaPasswordRequiredBelowCmisMajorRev),
      cdbWriteDelayUsec_(cdbWriteDelayUsec) {
  XLOG(INFO) << fmt::format(
      "Transceiver:{:d} CmisFirmwareUpgrader: Module complies with CMIS {:d}.x",
      moduleId_,
      cmisMajorRevision_);

  // Check the FbossFirmware object first
  if (fbossFirmware_ == nullptr) {
    XLOG(ERR) << "FbossFirmware object is null, returning...";
    return;
  }
  // Load the image
  fbossFirmware_->load();
  // Get the image pointer
  imageCursor_ = fbossFirmware_->getImage();

  // Get the header length of image
  std::string hdrLen = fbossFirmware_->getProperty("header_length");
  imageHeaderLen_ = folly::to<uint32_t>(hdrLen);

  // Get the msa password
  std::string msaPwStr = fbossFirmware_->getProperty("msa_password");
  uint32_t msaPwVal;
  if (msaPwStr.compare(0, 2, "0x") == 0) {
    msaPwVal = std::stoull(msaPwStr, nullptr, 16);
  } else {
    msaPwVal = std::stoull(msaPwStr);
  }
  msaPassword_[0] = (msaPwVal & 0xFF000000) >> 24;
  msaPassword_[1] = (msaPwVal & 0x00FF0000) >> 16;
  msaPassword_[2] = (msaPwVal & 0x0000FF00) >> 8;
  msaPassword_[3] = (msaPwVal & 0x000000FF);

  // Get the image type
  std::string imageTypeStr = fbossFirmware_->getProperty("image_type");
  appImage_ = (imageTypeStr == "application") ? true : false;
}

/*
 * resolveFwUpgradeCdbTimeout
 *
 * Resolves the effective CDB command timeout for firmware upgrade commands.
 * Priority: explicit gflag > MaxDurationWrite (capped) > gflag default.
 * commandBlock must contain a valid 0x0041 response (call after
 * createCdbCmdGetFwFeatureInfo() + cmisRunCdbCommand()).
 */
uint64_t CmisFirmwareUpgrader::resolveFwUpgradeCdbTimeout(
    CdbCommandBlock& commandBlock) {
  gflags::CommandLineFlagInfo flagInfo;
  bool flagExplicitlySet =
      gflags::GetCommandLineFlagInfo("cdb_command_timeout_usec", &flagInfo) &&
      !flagInfo.is_default;

  if (flagExplicitlySet) {
    XLOG(INFO) << fmt::format(
        "resolveFwUpgradeCdbTimeout: Mod{:d}: Using explicit gflag timeout of {:d} usec",
        moduleId_,
        FLAGS_cdb_command_timeout_usec);
    return FLAGS_cdb_command_timeout_usec;
  }

  uint64_t maxDurationWriteUsec = commandBlock.getMaxDurationWriteUsec();
  if (maxDurationWriteUsec > 0 && isTunableModule()) {
    uint64_t timeoutUsec = std::min(maxDurationWriteUsec, kMaxCdbTimeoutUsec);
    if (maxDurationWriteUsec > kMaxCdbTimeoutUsec) {
      XLOG(INFO) << fmt::format(
          "resolveFwUpgradeCdbTimeout: Mod{:d}: MaxDurationWrite {:d} usec exceeds max, capped to {:d} usec",
          moduleId_,
          maxDurationWriteUsec,
          kMaxCdbTimeoutUsec);
    } else {
      XLOG(INFO) << fmt::format(
          "resolveFwUpgradeCdbTimeout: Mod{:d}: Using MaxDurationWrite timeout of {:d} usec",
          moduleId_,
          timeoutUsec);
    }
    return timeoutUsec;
  }

  XLOG(INFO) << fmt::format(
      "resolveFwUpgradeCdbTimeout: Mod{:d}: MaxDurationWrite not available, using default timeout of {:d} usec",
      moduleId_,
      FLAGS_cdb_command_timeout_usec);
  return FLAGS_cdb_command_timeout_usec;
}

bool CmisFirmwareUpgrader::isTunableModule() const {
  try {
    uint8_t page = kPage0;
    bus_->writeTransceiver(
        {TransceiverAccessParameter::ADDR_QSFP, kPageSelectReg, 1, kLowerPage},
        &page,
        POST_I2C_WRITE_NO_DELAY_US,
        kFwUpgrade);
    uint8_t techValue = 0;
    bus_->readTransceiver(
        {TransceiverAccessParameter::ADDR_QSFP,
         kMediaInterfaceTechnologyReg,
         1,
         kPage0},
        &techValue,
        kFwUpgrade);
    return techValue == kCBandTunableLaser || techValue == kLBandTunableLaser;
  } catch (const std::exception& e) {
    XLOG(INFO) << fmt::format(
        "isTunableModule: Mod{:d}: Failed to read MEDIA_INTERFACE_TECHNOLOGY: {}",
        moduleId_,
        e.what());
    return false;
  }
}

/*
 * writeMsaPasswordIfNeeded
 *
 * Writes the given value to the module password entry register - either the
 * MSA password, to let the privileged operation of firmware download, or an
 * all-zero value to revert it. Modules complying with CMIS 5.0 and later allow
 * the firmware download without the password, so for them both the write and
 * the revert that undoes it are skipped, unless runFwDownloadCdbCommand found
 * that the module needs it after all.
 */
void CmisFirmwareUpgrader::writeMsaPasswordIfNeeded(
    const std::array<uint8_t, 4>& password) {
  if (!msaPasswordRequired_) {
    XLOG(INFO) << fmt::format(
        "Transceiver:{:d} writeMsaPasswordIfNeeded: Skipping module password write for CMIS {:d}.x module",
        moduleId_,
        cmisMajorRevision_);
    return;
  }

  bus_->writeTransceiver(
      {TransceiverAccessParameter::ADDR_QSFP,
       kModulePasswordEntryReg,
       4,
       kLowerPage},
      password.data(),
      POST_I2C_WRITE_NO_DELAY_US,
      kFwUpgrade);
}

bool CmisFirmwareUpgrader::runFwDownloadCdbCommand(
    CdbCommandBlock& commandBlock,
    std::optional<uint64_t> timeoutUsec,
    bool cdbCmdCompleteFlagSupported,
    uint32_t delayAfterFwDownloadCompleteSec) {
  if (commandBlock.cmisRunCdbCommand(
          bus_,
          timeoutUsec,
          cdbCmdCompleteFlagSupported,
          delayAfterFwDownloadCompleteSec)) {
    return true;
  }
  if (msaPasswordRequired_ ||
      commandBlock.getLastCdbStatus() != kCdbCommandStatusPasswordError) {
    return false;
  }

  XLOG(INFO) << fmt::format(
      "Transceiver:{:d} runFwDownloadCdbCommand: CMIS {:d}.x module rejected the command with a password error, retrying with the module password",
      moduleId_,
      cmisMajorRevision_);
  msaPasswordRequired_ = true;
  writeMsaPasswordIfNeeded(msaPassword_);
  return commandBlock.cmisRunCdbCommand(
      bus_,
      timeoutUsec,
      cdbCmdCompleteFlagSupported,
      delayAfterFwDownloadCompleteSec);
}

bool CmisFirmwareUpgrader::isCdbCmdCompleteFlagSupported() const {
  try {
    uint8_t cdbAdvPage = kCdbAdvertisementPage;
    bus_->writeTransceiver(
        {TransceiverAccessParameter::ADDR_QSFP, kPageSelectReg, 1, kLowerPage},
        &cdbAdvPage,
        POST_I2C_WRITE_NO_DELAY_US,
        kFwUpgrade);
    uint8_t cdbAdv = 0;
    bus_->readTransceiver(
        {TransceiverAccessParameter::ADDR_QSFP,
         kCdbAdvertisementReg,
         1,
         kCdbAdvertisementPage},
        &cdbAdv,
        kFwUpgrade);
    uint8_t cdbInstances =
        (cdbAdv & kCdbInstancesSupportedMask) >> kCdbInstancesSupportedShift;
    if (cdbInstances == kCdbOneCdbInstance) {
      XLOG(INFO) << fmt::format(
          "isCdbCmdCompleteFlagSupported: Mod{:d}: CdbCmdCompleteFlag supported",
          moduleId_);
      return true;
    }
    XLOG(INFO) << fmt::format(
        "isCdbCmdCompleteFlagSupported: Mod{:d}: CdbCmdCompleteFlag not supported, cdbAdv={:#x}, cdbInstances={:#x}",
        moduleId_,
        cdbAdv,
        cdbInstances);
    return false;
  } catch (const std::exception& e) {
    XLOG(INFO) << fmt::format(
        "isCdbCmdCompleteFlagSupported: Mod{:d}: Failed to read CDB advertisement: {}",
        moduleId_,
        e.what());
    return false;
  }
}

/*
 * cmisModuleFirmwareDownload
 *
 * This function runs the firmware download operation for a module. This takes
 * the image buffer as input. This is basic function to do firmware download
 * and it can be run in any context - single thread, multiple thread etc
 */
bool CmisFirmwareUpgrader::cmisModuleFirmwareDownload(
    const uint8_t* imageBuf,
    int imageLen) {
  uint8_t startCommandPayloadSize = 0;
  bool status;
  int imageOffset, imageChunkLen;
  bool eplSupported = false;
  bool isTunable = isTunableModule();

  XLOG(INFO) << fmt::format(
      "cmisModuleFirmwareDownload: Mod{:d}: Starting to download the image with length {:d}, cdbWriteDelay {:d} us",
      moduleId_,
      imageLen,
      cdbWriteDelayUsec_);

  // Start the IO profiling
  bus_->i2cTimeProfilingStart();

  writeMsaPasswordIfNeeded(msaPassword_);

  CdbCommandBlock commandBlockBuf(cdbWriteDelayUsec_);
  CdbCommandBlock* commandBlock = &commandBlockBuf;

  bool cdbCmdCompleteFlagSupported = isCdbCmdCompleteFlagSupported();
  // Basic validation first. Check if the firmware download is allowed by
  // issuing the Query command to CDB
  commandBlock->createCdbCmdModuleQuery();
  // Run the CDB command
  status = commandBlock->cmisRunCdbCommand(
      bus_, std::nullopt, cdbCmdCompleteFlagSupported);
  if (status) {
    // Query result will be in LPL memory at byte offset 2
    if (commandBlock->getCdbRlplLength() >= 3) {
      if (commandBlock->getCdbLplFlatMemory()[2] == 0) {
        // This should not happen because before calling this function
        // we supply the password to module to allow privileged
        // operation. But still download feature is not available here
        // so return false here
        XLOG(INFO) << fmt::format(
            "cmisModuleFirmwareDownload: Mod{:d}: The firmware download feature is locked by vendor",
            moduleId_);
        return false;
      }
    }
  } else {
    // The QUERY command can fail if the module is in bootloader mode
    // Not able to determine CDB module status but don't return from here
    XLOG(INFO) << fmt::format(
        "cmisModuleFirmwareDownload: Mod{:d}: Could not get result from CDB Query command",
        moduleId_);
  }

  // Step 0: Retrieve the Start Command Payload Size (the image header size)
  // Done by sending Firmware upgrade feature command to CDB
  commandBlock->createCdbCmdGetFwFeatureInfo();
  // Run the CDB command
  status = runFwDownloadCdbCommand(
      *commandBlock, std::nullopt, cdbCmdCompleteFlagSupported);

  // If the CDB command is successful then the Start Command Payload Size is
  // returned by CDB in LPL memory at offset 2

  if (status && commandBlock->getCdbRlplLength() >= 3) {
    // Get the firmware header size from CDB
    startCommandPayloadSize = commandBlock->getCdbLplFlatMemory()[2];

    // Check if EPL memory is supported
    if (commandBlock->getCdbLplFlatMemory()[5] == 0x10 ||
        commandBlock->getCdbLplFlatMemory()[5] == 0x11 ||
        commandBlock->getCdbLplFlatMemory()[5] == 0x3) {
      /* Per the spec, the valid values for this register (page 9F, offset 141)
       * are 00h: Both LPL and EPL are not supported 01h: LPL supported 10h: EPL
       * supported 11h: Both LPL and EPL are supported Certain vendors (vendor
       * for 400G-XDR4 GEN1 modules) have incorrectly advertised their
       * capability as 0x3 instead of 0x11. As a workaround, also check for 0x3
       * to see if EPL is supported or not. We don't expect any other vendor to
       * have it incorrectly advertised as 0x3, thus it should be safe to add
       * this additional check as a workaround for this vendor
       */
      eplSupported = true;
      XLOG(INFO) << fmt::format(
          "cmisModuleFirmwareDownload: Mod{:d} will use EPL memory for firmware download",
          moduleId_);
    }
  } else {
    XLOG(INFO) << fmt::format(
        "cmisModuleFirmwareDownload: Mod{:d}: Could not get result from CDB Firmware Update Feature command",
        moduleId_);

    // Sometime when the optics is  in boot loader mode, this CDB command
    // fails. So fill in the header size if it is a known optics otherwise
    // return false
    startCommandPayloadSize = imageHeaderLen_;
    XLOG(INFO) << fmt::format(
        "cmisModuleFirmwareDownload: Mod{:d}: Setting the module startCommandPayloadSize as {:d}",
        moduleId_,
        startCommandPayloadSize);
  }

  // startCommandPayloadSize (from the module CDB reply or the known-optics
  // fallback) is later copied into the fixed-size cdbImageHeader buffer. Reject
  // an oversized value here to prevent a stack buffer overflow.
  if (startCommandPayloadSize > CdbCommandBlock::kCdbFwDnldStartMaxHeaderLen) {
    XLOG(ERR) << fmt::format(
        "cmisModuleFirmwareDownload: Mod{:d}: startCommandPayloadSize {:d} exceeds maximum {:d}, aborting",
        moduleId_,
        startCommandPayloadSize,
        CdbCommandBlock::kCdbFwDnldStartMaxHeaderLen);
    return false;
  }

  XLOG(INFO) << fmt::format(
      "cmisModuleFirmwareDownload: Mod{:d}: Step 0: Got Start Command Payload Size as {:d}",
      moduleId_,
      startCommandPayloadSize);

  // Resolve effective CDB command timeout from gflag override,
  // MaxDurationWrite, or default. Pass this to all subsequent cmisRunCdbCommand
  // calls during firmware download.
  auto fwUpgradeCdbTimeoutUsec = resolveFwUpgradeCdbTimeout(*commandBlock);

  // Validate if the image length is greater than this. If not then our new
  // image is bad
  if (imageLen < startCommandPayloadSize) {
    XLOG(INFO) << fmt::format(
        "cmisModuleFirmwareDownload: Mod{:d}: The image length {:d} is smaller than startCommandPayloadSize {:d}",
        moduleId_,
        imageLen,
        startCommandPayloadSize);
    return false;
  }

  // Step 1: Issue CDB command: Firmware Download start
  imageChunkLen = startCommandPayloadSize;
  commandBlock->createCdbCmdFwDownloadStart(
      startCommandPayloadSize, imageLen, imageOffset, imageBuf);

  // Run the CDB command
  status = runFwDownloadCdbCommand(
      *commandBlock, fwUpgradeCdbTimeoutUsec, cdbCmdCompleteFlagSupported);
  if (!status) {
    // DOWNLOAD_START command failed
    XLOG(INFO) << fmt::format(
        "cmisModuleFirmwareDownload: Mod{:d}: Could not run the CDB Firmware Download Start command",
        moduleId_);
    return false;
  }

  XLOG(INFO) << fmt::format(
      "cmisModuleFirmwareDownload: Mod{:d}: Step 1: Issued Firmware download start command successfully",
      moduleId_);

  // Step 2: Issue CDB command: Firmware Download image

  XLOG(INFO) << fmt::format(
      "cmisModuleFirmwareDownload: Mod{:d}: Step 2: Issuing Firmware Download Image command. Starting offset: {:d}",
      moduleId_,
      imageOffset);

  while (imageOffset < imageLen) {
    if (!eplSupported) {
      // Create CDB command block using internal LPL memory
      commandBlock->createCdbCmdFwDownloadImageLpl(
          startCommandPayloadSize,
          imageLen,
          imageBuf,
          imageOffset,
          imageChunkLen);
    } else {
      // Create CDB command block assuming external EPL memory
      commandBlock->createCdbCmdFwDownloadImageEpl(
          startCommandPayloadSize, imageLen, imageOffset, imageChunkLen);

      // Write the image payload to external EPL before invoking the command
      commandBlock->writeEplPayload(bus_, imageBuf, imageOffset, imageChunkLen);
    }

    // Run the CDB command
    status = runFwDownloadCdbCommand(
        *commandBlock, fwUpgradeCdbTimeoutUsec, cdbCmdCompleteFlagSupported);
    if (!status) {
      // DOWNLOAD_IMAGE command failed
      XLOG(INFO) << fmt::format(
          "cmisModuleFirmwareDownload: Mod{:d}: Could not run the CDB Firmware Download Image command",
          moduleId_);
      return false;
    }
    XLOG(INFO) << fmt::format(
        "cmisModuleFirmwareDownload: Mod{:d}: Image wrote, offset: {:d} .. {:d}. Progress: {:d} %",
        moduleId_,
        imageOffset - imageChunkLen,
        imageOffset,
        (imageOffset * 100) / imageLen);
  }
  XLOG(INFO) << fmt::format(
      "cmisModuleFirmwareDownload: Mod{:d}: Step 2: Issued Firmware Download Image successfully. Downloaded file size {:d}",
      moduleId_,
      imageOffset);

  // Step 3: Issue CDB command: Firmware download complete
  commandBlock->createCdbCmdFwDownloadComplete();

  const uint32_t delayAfterFwDownloadCompleteSec =
      isTunable ? kDelayAfterFwDownloadCompleteSec : 0;

  // Run the CDB command
  status = runFwDownloadCdbCommand(
      *commandBlock,
      fwUpgradeCdbTimeoutUsec,
      cdbCmdCompleteFlagSupported,
      delayAfterFwDownloadCompleteSec);

  if (!status) {
    // DOWNLOAD_COMPLETE command failed
    XLOG(INFO) << fmt::format(
        "cmisModuleFirmwareDownload: Mod{:d}: Could not run the CDB Firmware Download Complete command",
        moduleId_);
    // Send the DOWNLOAD_ABORT command to CDB and return.
    return false;
  }

  XLOG(INFO) << fmt::format(
      "cmisModuleFirmwareDownload: Mod{:d}: Step 3: Issued Firmware download complete command successfully",
      moduleId_);

  // Non App images like DSP image don't need last 2 steps (Run, Commit) for the
  // firmware download
  if (!appImage_) {
    return true;
  }

  // Step 4: Issue CDB command: Run the downloaded firmware
  commandBlock->createCdbCmdFwImageRun();

  // Run the CDB command
  // No need to check status because RUN command issues soft reset to CDB
  // so we can't check status here
  status = runFwDownloadCdbCommand(
      *commandBlock, fwUpgradeCdbTimeoutUsec, cdbCmdCompleteFlagSupported);

  XLOG(INFO) << fmt::format(
      "cmisModuleFirmwareDownload: Mod{:d}: Step 4: Issued Firmware download Run command successfully",
      moduleId_);

  usleep(2 * moduleDatapathInitDurationUsec);

  // Poll for module ready state after firmware run.
  // Limiting this to cmis version >= 5.0 for now to reduce the scope of
  // testing. No real reason to not poll for module ready on older modules.
  if (cmisMajorRevision_ >= kMinCmisMajorRevForModuleReadyPoll) {
    pollForModuleReady();
  }

  writeMsaPasswordIfNeeded(msaPassword_);

  /* After the firmware starts running, module may disable I2C for a short time
   * while it updates the different pages of its eeprom. Adding a delay here
   * avoids this issue */
  /* sleep override */
  usleep(moduleReadyAfterFirmwareRunUsec);

  // Step 5: Issue CDB command: Commit the downloaded firmware
  commandBlock->createCdbCmdFwCommit();

  // Run the CDB command
  status = runFwDownloadCdbCommand(
      *commandBlock, fwUpgradeCdbTimeoutUsec, cdbCmdCompleteFlagSupported);

  if (!status) {
    XLOG(INFO) << fmt::format(
        "cmisModuleFirmwareDownload: Mod{:d}: Step 5: Issued Firmware commit command failed",
        moduleId_);
  } else {
    XLOG(INFO) << fmt::format(
        "cmisModuleFirmwareDownload: Mod{:d}: Step 5: Issued Firmware commit command successful",
        moduleId_);
  }

  XLOG(INFO) << fmt::format(
      "cmisModuleFirmwareDownload: Mod{:d}: CDB wait time = {:d} ms, Memory write time = {:d} ms",
      moduleId_,
      commandBlock->getCdbWaitTimeMsec(),
      commandBlock->getMemoryWriteTimeMsec());

  usleep(10 * moduleDatapathInitDurationUsec);

  writeMsaPasswordIfNeeded(msaPassword_);

  // Print IO profiling info
  auto ioTiming = bus_->getI2cTimeProfileMsec();
  XLOG(INFO) << fmt::format(
      "cmisModuleFirmwareDownload: Mod{:d}: Total IO access - Read time = {:d} ms, Write time = {:d} ms",
      moduleId_,
      ioTiming.first,
      ioTiming.second);
  bus_->i2cTimeProfilingEnd();

  return true;
}

/*
 * cmisModuleFirmwareUpgrade
 *
 * This function triggers the firmware download to a module. This specific
 * function does the firmware download for a module in a single thread under
 * the context of calling thread. This function validates the image file and
 * calls the above cmisModuleFirmwareDownload function to do firmware upgrade
 */
bool CmisFirmwareUpgrader::cmisModuleFirmwareUpgrade() {
  std::array<uint8_t, 2> versionNumber;
  bool result;

  XLOG(INFO) << fmt::format(
      "cmisModuleFirmwareUpgrade: Mod{:d}: Called for port {:d}",
      moduleId_,
      moduleId_);

  // Call the firmware download operation with this image content
  result = cmisModuleFirmwareDownload(
      imageCursor_.data(), imageCursor_.totalLength());
  // Always revert the MSA password at the end. Certain commands like releasing
  // low power don't work when certain modules (like xdr4) are still in the CDB
  // mode which is the mode that's activated when the msa password is written
  // during firmware upgrade. This is a no-op on the modules we never wrote the
  // password to.
  const std::array<uint8_t, 4> resetPassword{0, 0, 0, 0};
  writeMsaPasswordIfNeeded(resetPassword);
  if (!result) {
    // If the download failed then print the message and return. No need
    // to do any recovery here
    XLOG(INFO) << fmt::format(
        "cmisModuleFirmwareUpgrade: Mod{:d}: Firmware download function failed for the module",
        moduleId_);

    return false;
  }

  // Find out the current version running on module
  bus_->readTransceiver(
      {TransceiverAccessParameter::ADDR_QSFP,
       kfirmwareVersionReg,
       2,
       kLowerPage},
      versionNumber.data(),
      kFwUpgrade);
  // Fetch build number via CDB now that the new firmware is running.
  std::optional<uint16_t> buildNumber;
  try {
    CdbCommandBlock fwInfoBlock;
    fwInfoBlock.createCdbCmdGetFirmwareInfo();
    auto fwInfoRet = fwInfoBlock.cmisRunCdbCommand(bus_);
    buildNumber = fwInfoRet ? fwInfoBlock.getFwBuildNumber() : std::nullopt;
  } catch (const std::exception& ex) {
    XLOG(WARN) << fmt::format(
        "cmisModuleFirmwareUpgrade: Mod{:d}: Failed to fetch build number: {}",
        moduleId_,
        ex.what());
  }
  if (buildNumber.has_value()) {
    XLOG(INFO) << fmt::format(
        "cmisModuleFirmwareUpgrade: Mod{:d}: Module Active Firmware Revision now: {:d}.{:d}.{:d}",
        moduleId_,
        versionNumber[0],
        versionNumber[1],
        buildNumber.value());
  } else {
    XLOG(INFO) << fmt::format(
        "cmisModuleFirmwareUpgrade: Mod{:d}: Module Active Firmware Revision now: {:d}.{:d} (build number unavailable)",
        moduleId_,
        versionNumber[0],
        versionNumber[1]);
  }

  return true;
}

/*
 * pollForModuleReady
 *
 * Polls the module state register until the module reaches the ready state
 * or the timeout expires. The module may take time to initialize after a
 * firmware run command. I2C exceptions during the reset period are handled
 * gracefully.
 */
bool CmisFirmwareUpgrader::pollForModuleReady() {
  XLOG(INFO) << fmt::format(
      "pollForModuleReady: Mod{:d}: Polling for module ready state (timeout: {:d} sec, interval: {:d} ms)",
      moduleId_,
      kModuleReadyPollTimeoutUsec / 1000000,
      kModuleReadyPollIntervalUsec / 1000);

  auto pollStartTime = std::chrono::steady_clock::now();
  auto pollFinishTime =
      pollStartTime + std::chrono::microseconds(kModuleReadyPollTimeoutUsec);

  while (std::chrono::steady_clock::now() < pollFinishTime) {
    /* sleep override */
    usleep(kModuleReadyPollIntervalUsec);

    try {
      uint8_t moduleState = 0;
      bus_->readTransceiver(
          {TransceiverAccessParameter::ADDR_QSFP,
           kModuleStateReg,
           1,
           kFwUpgrade},
          &moduleState,
          kFwUpgrade);

      uint8_t stateValue =
          (moduleState & kModuleStateMask) >> kModuleStateBitshift;

      if (stateValue == kModuleStateReady) {
        auto elapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                             std::chrono::steady_clock::now() - pollStartTime)
                             .count();
        XLOG(INFO) << fmt::format(
            "pollForModuleReady: Mod{:d}: Module is in READY state after {:d} ms",
            moduleId_,
            elapsedMs);
        return true;
      }
    } catch (const std::exception& e) {
      // I2C access may fail while module is resetting, continue polling
      XLOG(WARN) << fmt::format(
          "pollForModuleReady: Mod{:d}: Exception while reading module state: {}. Continuing to poll...",
          moduleId_,
          e.what());
    }
  }

  XLOG(ERR) << fmt::format(
      "pollForModuleReady: Mod{:d}: Module did not reach READY state within {:d} seconds",
      moduleId_,
      kModuleReadyPollTimeoutUsec / 1000000);
  return false;
}

} // namespace facebook::fboss
