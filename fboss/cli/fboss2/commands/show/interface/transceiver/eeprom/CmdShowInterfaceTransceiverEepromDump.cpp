// (c) Meta Platforms, Inc. and affiliates. Confidential and proprietary.

#include "fboss/cli/fboss2/commands/show/interface/transceiver/eeprom/CmdShowInterfaceTransceiverEepromDump.h"
#include "fboss/cli/fboss2/CmdHandler.cpp"
#include "fboss/cli/fboss2/CmdLocalOptions.h"

#include "fboss/agent/FbossError.h"
#include "fboss/agent/if/gen-cpp2/FbossCtrl.h"
#include "fboss/agent/if/gen-cpp2/ctrl_types.h"
#include "fboss/qsfp_service/if/gen-cpp2/QsfpService.h"
#include "fboss/qsfp_service/if/gen-cpp2/transceiver_types.h"

#include <fmt/format.h>
#include <fmt/ranges.h>
#include <folly/MapUtil.h>
#include <folly/io/IOBuf.h>

#include <array>
#include <exception>
#include <optional>
#include <span>
#include <string_view>

namespace facebook::fboss {

namespace {

using PageReadConfig = CmdShowInterfaceTransceiverEepromDump::PageReadConfig;
using CmisPageSupport = CmdShowInterfaceTransceiverEepromDump::CmisPageSupport;

// SFF-8024 transceiver identifiers
constexpr uint8_t kIdentifierQsfpDD = 0x18;
constexpr uint8_t kIdentifierOsfp = 0x19;
constexpr uint8_t kIdentifierQsfpPlusCmis = 0x1E;

constexpr int kLowerMemory = -1;
constexpr int kLastPage = 0xFF;
constexpr int kPageSize = 128;

constexpr int kCmisMemoryModelOffset = 2;
constexpr uint8_t kCmisFlatMemMask = 1 << 7;
constexpr int kCmisAdvertisingPage = 0x01;
constexpr int kCmisSupportedPagesOffset = 142;
constexpr int kCmisModuleCharacteristicsOffset = 145;
constexpr int kCmisSupportedControlsOffset = 155;
constexpr int kCmisCdbSupportOffset = 163;
constexpr uint8_t kCmisNetworkPathPagesSupported = 1 << 7;
constexpr uint8_t kCmisVdmPagesSupported = 1 << 6;
constexpr uint8_t kCmisDiagnosticPagesSupported = 1 << 5;
constexpr uint8_t kCmisPage05hSupported = 1 << 3;
constexpr uint8_t kCmisPage03hSupported = 1 << 2;
constexpr uint8_t kCmisTimingPage15hSupported = 1 << 3;
constexpr uint8_t kCmisTransmitterIsTunable = 1 << 6;
constexpr uint8_t kCmisCdbInstancesMask = 0xC0;
constexpr uint8_t kCmisCdbMaxPagesEplMask = 0x0F;
constexpr int kCmisVdmAdvertisingPage = 0x2F;
constexpr int kCmisVdmSupportOffset = 128;
constexpr uint8_t kCmisVdmGroupsMask = 0x03;
constexpr int kCmisVdmFirstPage = 0x20;
constexpr int kCmisVdmLastGroupPage = 0x2B;
constexpr int kCmisVdmLastPage = 0x2F;
constexpr int kCmisVdmPagesPerGroupType = 4;
constexpr int kCmisCdbPage = 0x9F;
constexpr int kCmisCdbFirstEplPage = 0xA0;
constexpr int kCmisCdbLastEplPage = 0xAF;
// Indexed by CdbMaxPagesEPL (01h:163.3-0); larger values are reserved
constexpr std::array<int, 8> kCmisCdbEplPageCounts = {0, 1, 2, 3, 4, 8, 12, 16};

constexpr int kSffStatusOffset = 2;
constexpr uint8_t kSffFlatMemMask = 1 << 2;
constexpr int kSffOptionsOffset = 195;
constexpr uint8_t kSffPage02Provided = 1 << 7;
constexpr uint8_t kSffPage01Provided = 1 << 6;

constexpr CmisPageSupport kCmisAllPagesSupported{
    .supportedPages = 0xFF,
    .moduleCharacteristics = 0xFF,
    .supportedControls = 0xFF,
    .cdbSupport = 0xFF,
    .vdmSupport = 0xFF,
};
constexpr uint8_t kSffAllPagesProvided = 0xFF;

struct PageRange {
  int first;
  int last;
  std::string_view description;
};

constexpr std::array kCmisPageDescriptions = {
    PageRange{
        0x00,
        0x00,
        "Administrative information (vendor, PN, SN, date code)"},
    PageRange{0x01, 0x01, "Advertising"},
    PageRange{0x02, 0x02, "Thresholds"},
    PageRange{0x03, 0x03, "User EEPROM"},
    PageRange{0x04, 0x04, "Laser capabilities advertising"},
    PageRange{0x05, 0x05, "Form factor specific"},
    PageRange{0x06, 0x0F, "Reserved"},
    PageRange{0x10, 0x10, "Lane and data path control"},
    PageRange{0x11, 0x11, "Lane and data path status"},
    PageRange{0x12, 0x12, "Tunable laser control and status"},
    PageRange{0x13, 0x13, "Performance diagnostics control"},
    PageRange{0x14, 0x14, "Performance diagnostics results"},
    PageRange{0x15, 0x15, "Timing characteristics"},
    PageRange{0x16, 0x16, "Network path control and status"},
    PageRange{0x17, 0x17, "Flags and masks"},
    PageRange{0x18, 0x18, "Lane and data path control extensions"},
    PageRange{0x19, 0x19, "Lane and data path status extensions"},
    PageRange{0x1A, 0x1D, "Reserved"},
    PageRange{0x1E, 0x1F, "Custom"},
    PageRange{0x20, 0x23, "VDM descriptors"},
    PageRange{0x24, 0x27, "VDM samples"},
    PageRange{0x28, 0x2B, "VDM thresholds"},
    PageRange{0x2C, 0x2C, "VDM flags"},
    PageRange{0x2D, 0x2D, "VDM masks"},
    PageRange{0x2E, 0x2E, "Reserved"},
    PageRange{0x2F, 0x2F, "VDM advertisement and controls"},
    PageRange{0x30, 0x4F, "C-CMIS"},
    PageRange{0x50, 0x9E, "Reserved"},
    PageRange{0x9F, 0x9F, "CDB command and reply"},
    PageRange{0xA0, 0xAF, "CDB extended payload"},
    PageRange{0xB0, 0xFF, "Custom"},
};

constexpr std::array kSff8636PageDescriptions = {
    PageRange{0x00, 0x00, "Serial ID (vendor, PN, SN, date code)"},
    PageRange{0x01, 0x01, "Application select table"},
    PageRange{0x02, 0x02, "User EEPROM"},
    PageRange{0x03, 0x03, "Thresholds and channel controls"},
};

PageReadConfig upperPage(int page, std::span<const PageRange> descriptions) {
  auto name = fmt::format("Page 0x{:02X} (bytes 128-255)", page);
  for (const auto& range : descriptions) {
    if (page >= range.first && page <= range.last) {
      name += fmt::format(" - {}", range.description);
      break;
    }
  }
  return {std::move(name), page, kPageSize, kPageSize};
}

bool isVdmPageSupported(const CmisPageSupport& support, int page) {
  if (!(support.supportedPages & kCmisVdmPagesSupported)) {
    return false;
  }
  if (page > kCmisVdmLastGroupPage) {
    return true;
  }
  const int groups = (support.vdmSupport & kCmisVdmGroupsMask) + 1;
  return (page - kCmisVdmFirstPage) % kCmisVdmPagesPerGroupType < groups;
}

bool isCdbPageSupported(const CmisPageSupport& support, int page) {
  if (!(support.cdbSupport & kCmisCdbInstancesMask)) {
    return false;
  }
  const size_t eplCode = support.cdbSupport & kCmisCdbMaxPagesEplMask;
  if (page == kCmisCdbPage || eplCode >= kCmisCdbEplPageCounts.size()) {
    return true;
  }
  return page - kCmisCdbFirstEplPage < kCmisCdbEplPageCounts[eplCode];
}

// Pages that no support bit covers (reserved, custom, C-CMIS, 17h-19h) are
// always read. Note: reserved page 2Eh falls under the VDM bit (01h:142 bit 6
// covers 20h-2Fh)
bool isCmisPageSupported(const CmisPageSupport& support, int page) {
  if (page == 0x00) {
    return true;
  }
  if (support.flatMem) {
    return false;
  }
  switch (page) {
    case 0x03:
      return support.supportedPages & kCmisPage03hSupported;
    case 0x04:
    case 0x12:
      return support.supportedControls & kCmisTransmitterIsTunable;
    case 0x05:
      return support.supportedPages & kCmisPage05hSupported;
    case 0x13:
    case 0x14:
      return support.supportedPages & kCmisDiagnosticPagesSupported;
    case 0x15:
      return support.moduleCharacteristics & kCmisTimingPage15hSupported;
    case 0x16:
      return support.supportedPages & kCmisNetworkPathPagesSupported;
    default:
      break;
  }
  if (page >= kCmisVdmFirstPage && page <= kCmisVdmLastPage) {
    return isVdmPageSupported(support, page);
  }
  if (page >= kCmisCdbPage && page <= kCmisCdbLastEplPage) {
    return isCdbPageSupported(support, page);
  }
  return true;
}

bool isSff8636PageSupported(bool flatMem, uint8_t options, int page) {
  if (page == 0x00) {
    return true;
  }
  if (flatMem) {
    return false;
  }
  switch (page) {
    case 0x01:
      return options & kSffPage01Provided;
    case 0x02:
      return options & kSffPage02Provided;
    default:
      return true;
  }
}

std::string skippedPageRanges(const std::vector<PageReadConfig>& pages) {
  std::array<bool, kLastPage + 1> read{};
  for (const auto& page : pages) {
    if (page.page != kLowerMemory) {
      read[page.page] = true;
    }
  }
  std::vector<std::string> ranges;
  for (int first = 0; first <= kLastPage; first++) {
    if (read[first]) {
      continue;
    }
    int last = first;
    while (last < kLastPage && !read[last + 1]) {
      last++;
    }
    ranges.push_back(
        first == last ? fmt::format("0x{:02X}", first)
                      : fmt::format("0x{:02X}-0x{:02X}", first, last));
    first = last;
  }
  return ranges.empty() ? "none" : fmt::format("{}", fmt::join(ranges, ", "));
}

folly::IOBuf readRegister(
    apache::thrift::Client<QsfpService>& qsfpService,
    int32_t transceiverId,
    int page,
    int offset,
    int length) {
  ReadRequest req;
  TransceiverIOParameters param;
  req.ids() = {transceiverId};
  param.offset() = offset;
  param.length() = length;
  if (page >= 0) {
    param.page() = page;
  }
  req.parameter() = param;

  std::map<int32_t, ReadResponse> resp;
  qsfpService.sync_readTransceiverRegister(resp, req);

  auto* respPtr = folly::get_ptr(resp, transceiverId);
  if (!respPtr) {
    throw FbossError("No response for transceiver");
  }
  if (!*respPtr->valid()) {
    throw FbossError("Read failed (module not present or I2C error)");
  }
  return std::move(*respPtr->data());
}

folly::IOBuf readRegisterExact(
    apache::thrift::Client<QsfpService>& qsfpService,
    int32_t transceiverId,
    int page,
    int offset,
    int length) {
  auto data = readRegister(qsfpService, transceiverId, page, offset, length);
  if (data.length() < static_cast<size_t>(length)) {
    throw FbossError(
        "Short read: got ", data.length(), " of ", length, " bytes");
  }
  return data;
}

uint8_t readByte(
    apache::thrift::Client<QsfpService>& qsfpService,
    int32_t transceiverId,
    int page,
    int offset) {
  return readRegisterExact(qsfpService, transceiverId, page, offset, 1)
      .data()[0];
}

std::vector<PageReadConfig> advertisedCmisPages(
    apache::thrift::Client<QsfpService>& qsfpService,
    int32_t transceiverId) {
  CmisPageSupport support;
  support.flatMem =
      readByte(
          qsfpService, transceiverId, kLowerMemory, kCmisMemoryModelOffset) &
      kCmisFlatMemMask;
  if (!support.flatMem) {
    const auto advertising = readRegisterExact(
        qsfpService,
        transceiverId,
        kCmisAdvertisingPage,
        kCmisSupportedPagesOffset,
        kCmisCdbSupportOffset - kCmisSupportedPagesOffset + 1);
    const auto* data = advertising.data();
    support.supportedPages = data[0];
    support.moduleCharacteristics =
        data[kCmisModuleCharacteristicsOffset - kCmisSupportedPagesOffset];
    support.supportedControls =
        data[kCmisSupportedControlsOffset - kCmisSupportedPagesOffset];
    support.cdbSupport =
        data[kCmisCdbSupportOffset - kCmisSupportedPagesOffset];
  }
  if (support.supportedPages & kCmisVdmPagesSupported) {
    support.vdmSupport = readByte(
        qsfpService,
        transceiverId,
        kCmisVdmAdvertisingPage,
        kCmisVdmSupportOffset);
  }
  return CmdShowInterfaceTransceiverEepromDump::getAllCmisPages(support);
}

std::vector<PageReadConfig> advertisedSff8636Pages(
    apache::thrift::Client<QsfpService>& qsfpService,
    int32_t transceiverId) {
  const bool flatMem =
      readByte(qsfpService, transceiverId, kLowerMemory, kSffStatusOffset) &
      kSffFlatMemMask;
  const uint8_t options =
      readByte(qsfpService, transceiverId, 0x00, kSffOptionsOffset);
  return CmdShowInterfaceTransceiverEepromDump::getAllSff8636Pages(
      flatMem, options);
}

bool isCmisModule(uint8_t identifier) {
  return identifier == kIdentifierQsfpDD || identifier == kIdentifierOsfp ||
      identifier == kIdentifierQsfpPlusCmis;
}

std::string identifierToString(uint8_t identifier) {
  switch (identifier) {
    case 0x03:
      return "SFP+";
    case 0x0C:
      return "QSFP";
    case 0x0D:
      return "QSFP+";
    case 0x11:
      return "QSFP28";
    case kIdentifierQsfpDD:
      return "QSFP-DD (CMIS)";
    case kIdentifierOsfp:
      return "OSFP (CMIS)";
    case kIdentifierQsfpPlusCmis:
      return "QSFP+ (CMIS)";
    default:
      return fmt::format("Unknown (0x{:02X})", identifier);
  }
}

} // namespace

std::vector<CmdShowInterfaceTransceiverEepromDump::PageReadConfig>
CmdShowInterfaceTransceiverEepromDump::getCmisPages() {
  return {
      {"Page 0x00 Lower (bytes 0-127) - Module state, faults, temp, voltage, LOS/LOL flags",
       -1,
       0,
       128},
      {"Page 0x00 Upper (bytes 128-255) - Cable identity (vendor, PN, SN, date code)",
       0x00,
       128,
       128},
      {"Page 0x02 (bytes 128-255) - Module-rated thresholds (temp, voltage, bias, power)",
       0x02,
       128,
       128},
      {"Page 0x04 (bytes 128-255) - Per-lane DataPath state machine",
       0x04,
       128,
       128},
      {"Page 0x10 (bytes 128-255) - Per-lane optical power and bias (Tx)",
       0x10,
       128,
       128},
      {"Page 0x11 (bytes 128-255) - Per-lane optical power and bias (Rx)",
       0x11,
       128,
       128},
      {"Page 0x13 (bytes 128-255) - Module-reported BER", 0x13, 128, 128},
      {"Page 0x14 (bytes 128-255) - Module-reported SNR", 0x14, 128, 128},
      {"Page 0x20 (bytes 128-255) - Vendor-specific", 0x20, 128, 128},
      {"Page 0x21 (bytes 128-255) - Vendor-specific", 0x21, 128, 128},
  };
}

std::vector<CmdShowInterfaceTransceiverEepromDump::PageReadConfig>
CmdShowInterfaceTransceiverEepromDump::getSff8636Pages() {
  return {
      {"Page 0x00 Lower (bytes 0-127)", -1, 0, 128},
      {"Page 0x00 Upper (bytes 128-255)", 0x00, 128, 128},
      {"Page 0x03 (bytes 128-255)", 0x03, 128, 128},
  };
}

std::vector<CmdShowInterfaceTransceiverEepromDump::PageReadConfig>
CmdShowInterfaceTransceiverEepromDump::getAllCmisPages(
    const CmisPageSupport& support) {
  std::vector<PageReadConfig> pages = {
      {"Lower Memory (bytes 0-127) - Module state, flags, monitors, controls",
       kLowerMemory,
       0,
       kPageSize},
  };
  for (int page = 0; page <= kLastPage; page++) {
    if (isCmisPageSupported(support, page)) {
      pages.push_back(upperPage(page, kCmisPageDescriptions));
    }
  }
  return pages;
}

std::vector<CmdShowInterfaceTransceiverEepromDump::PageReadConfig>
CmdShowInterfaceTransceiverEepromDump::getAllSff8636Pages(
    bool flatMem,
    uint8_t options) {
  std::vector<PageReadConfig> pages = {
      {"Lower Page (bytes 0-127) - Status, flags, monitors, controls",
       kLowerMemory,
       0,
       kPageSize},
  };
  for (int page = 0; page <= kLastPage; page++) {
    if (isSff8636PageSupported(flatMem, options, page)) {
      pages.push_back(upperPage(page, kSff8636PageDescriptions));
    }
  }
  return pages;
}

std::string CmdShowInterfaceTransceiverEepromDump::formatHexDump(
    const uint8_t* data,
    int offset,
    size_t length) {
  std::string result;
  for (size_t i = 0; i < length; i += 16) {
    result += fmt::format("  0x{:04X}:", offset + i);
    for (size_t j = 0; j < 16 && (i + j) < length; j++) {
      if (j == 8) {
        result += " ";
      }
      result += fmt::format(" {:02X}", data[i + j]);
    }
    result += "\n";
  }
  return result;
}

CmdShowInterfaceTransceiverEepromDump::RetType
CmdShowInterfaceTransceiverEepromDump::queryClient(
    const HostInfo& hostInfo,
    const utils::PortList& queriedIfs,
    const utils::Message& /* eepromArgs */) {
  if (queriedIfs.size() != 1) {
    return "Usage: show interface <port> transceiver eeprom dump [--all]\n";
  }

  const auto& portName = queriedIfs[0];

  // Create thrift clients
  auto agent = utils::createClient<apache::thrift::Client<FbossCtrl>>(hostInfo);
  auto qsfpService =
      utils::createClient<apache::thrift::Client<QsfpService>>(hostInfo);

  // 1. Get all port info to find port ID for the given port name
  std::map<int32_t, PortInfoThrift> portEntries;
  agent->sync_getAllPortInfo(portEntries);

  int32_t portId = -1;
  for (const auto& [id, info] : portEntries) {
    if (*info.name() == portName) {
      portId = id;
      break;
    }
  }
  if (portId < 0) {
    return fmt::format("Error: Port '{}' not found\n", portName);
  }

  // 2. Get port status to find transceiver ID
  std::map<int32_t, PortStatus> portStatusEntries;
  std::vector<int32_t> portIds = {portId};
  agent->sync_getPortStatus(portStatusEntries, portIds);

  auto* statusPtr = folly::get_ptr(portStatusEntries, portId);
  if (!statusPtr || !statusPtr->transceiverIdx().has_value()) {
    return fmt::format("Error: No transceiver found for port '{}'\n", portName);
  }
  int32_t transceiverId = *statusPtr->transceiverIdx()->transceiverId();

  // 3. Read identifier byte (byte 0 of lower page 0) to detect module type
  ReadRequest idReq;
  TransceiverIOParameters idParam;
  idReq.ids() = {transceiverId};
  idParam.offset() = 0;
  idParam.length() = 1;
  idReq.parameter() = idParam;

  std::map<int32_t, ReadResponse> idResp;
  qsfpService->sync_readTransceiverRegister(idResp, idReq);

  auto* idRespPtr = folly::get_ptr(idResp, transceiverId);
  if (!idRespPtr) {
    return fmt::format(
        "Error: Could not read identifier for transceiver {}\n", transceiverId);
  }

  if (idRespPtr->data()->length() < 1) {
    return fmt::format(
        "Error: Empty response reading identifier for transceiver {}\n",
        transceiverId);
  }

  uint8_t identifier = idRespPtr->data()->data()[0];
  bool cmis = isCmisModule(identifier);
  const bool dumpAll =
      CmdLocalOptions::getInstance()->getLocalOption(
          kEepromDumpCommandName, kEepromDumpAllFlag) == "true";

  std::vector<PageReadConfig> pages;
  std::optional<std::string> supportReadError;
  if (!dumpAll) {
    pages = cmis ? getCmisPages() : getSff8636Pages();
  } else {
    try {
      pages = cmis ? advertisedCmisPages(*qsfpService, transceiverId)
                   : advertisedSff8636Pages(*qsfpService, transceiverId);
    } catch (const std::exception& ex) {
      supportReadError = ex.what();
      pages = cmis
          ? getAllCmisPages(kCmisAllPagesSupported)
          : getAllSff8636Pages(/*flatMem=*/false, kSffAllPagesProvided);
    }
  }

  std::string output;
  output += fmt::format("Port: {}\n", portName);
  output += fmt::format("Transceiver ID: {}\n", transceiverId);
  output += fmt::format(
      "Module Type: {} (identifier: 0x{:02X})\n",
      identifierToString(identifier),
      identifier);
  if (supportReadError) {
    output += fmt::format(
        "Could not read which pages the module supports, reading every page: {}\n",
        *supportReadError);
  } else if (dumpAll) {
    output += fmt::format(
        "Skipped pages the module reports as unsupported: {}\n",
        skippedPageRanges(pages));
  }
  output += "\n";

  std::optional<folly::IOBuf> page0;
  for (const auto& page : pages) {
    output += fmt::format("\n--- {} ---\n", page.name);
    try {
      const auto data = readRegister(
          *qsfpService, transceiverId, page.page, page.offset, page.length);
      // CMIS modules map page 00h in place of an unsupported page select
      if (page0 && folly::IOBufEqualTo()(data, *page0)) {
        output += "  Same as page 0x00, module likely does not support it\n";
        continue;
      }
      if (dumpAll && page.page == 0x00) {
        page0 = data.cloneAsValue();
      }
      output += formatHexDump(data.data(), page.offset, data.length());
    } catch (const std::exception& ex) {
      output += fmt::format("  Error: {}\n", ex.what());
    }
  }

  return output;
}

void CmdShowInterfaceTransceiverEepromDump::printOutput(
    const RetType& output,
    std::ostream& out) {
  out << output;
}

// Explicit template instantiation
template void CmdHandler<
    CmdShowInterfaceTransceiverEepromDump,
    CmdShowInterfaceTransceiverEepromDumpTraits>::run();

} // namespace facebook::fboss
