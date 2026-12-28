// (c) Meta Platforms, Inc. and affiliates. Confidential and proprietary.

#pragma once

#include "fboss/cli/fboss2/CmdHandler.h"
#include "fboss/cli/fboss2/commands/show/interface/transceiver/eeprom/CmdShowInterfaceTransceiverEeprom.h"
#include "fboss/cli/fboss2/utils/CmdUtils.h"

#include <cstdint>
#include <stdexcept>
#include <string>
#include <vector>

namespace facebook::fboss {

inline const std::string kEepromDumpAllFlag = "--all";
inline const std::string kEepromDumpCommandName =
    "show_interface_transceiver_eeprom_dump";

struct CmdShowInterfaceTransceiverEepromDumpTraits : public ReadCommandTraits,
                                                     public CliDocsExempt {
  using Tags = CliTags<CliTag::Phy>;
  using ParentCmd = CmdShowInterfaceTransceiverEeprom;
  static constexpr utils::ObjectArgTypeId ObjectArgTypeId =
      utils::ObjectArgTypeId::OBJECT_ARG_TYPE_ID_NONE;
  using ObjectArgType = std::monostate;
  using RetType = std::string;
  std::vector<utils::LocalOption> LocalOptions = {
      {kEepromDumpAllFlag,
       "Dump every page from 0x00 to 0xFF except those the module reports "
       "as unsupported, instead of the default diagnostic set. Reads bank 0 "
       "only.",
       std::nullopt,
       /*isFlag=*/true},
  };
};

class CmdShowInterfaceTransceiverEepromDump
    : public CmdHandler<
          CmdShowInterfaceTransceiverEepromDump,
          CmdShowInterfaceTransceiverEepromDumpTraits> {
 public:
  using ObjectArgType =
      CmdShowInterfaceTransceiverEepromDumpTraits::ObjectArgType;
  using RetType = CmdShowInterfaceTransceiverEepromDumpTraits::RetType;

  void validateArgs(
      const utils::PortList& queriedIfs,
      const utils::Message& /* eepromArgs */) const {
    if (queriedIfs.size() != 1) {
      throw std::invalid_argument(
          "Usage: show interface <port> transceiver eeprom dump [--all]");
    }
  }

  RetType queryClient(
      const HostInfo& hostInfo,
      const utils::PortList& queriedIfs,
      const utils::Message& eepromArgs);

  void printOutput(const RetType& output, std::ostream& out = std::cout);

  struct PageReadConfig {
    std::string name;
    int page; // -1 means don't set page
    int offset;
    int length;
  };

  struct CmisPageSupport {
    bool flatMem{false};
    uint8_t supportedPages{0}; // 01h:142
    uint8_t moduleCharacteristics{0}; // 01h:145
    uint8_t supportedControls{0}; // 01h:155
    uint8_t cdbSupport{0}; // 01h:163
    uint8_t vdmSupport{0}; // 2Fh:128
  };

  static std::vector<PageReadConfig> getAllCmisPages(
      const CmisPageSupport& support);
  static std::vector<PageReadConfig> getAllSff8636Pages(
      bool flatMem,
      uint8_t options);

 private:
  static std::vector<PageReadConfig> getCmisPages();
  static std::vector<PageReadConfig> getSff8636Pages();
  static std::string
  formatHexDump(const uint8_t* data, int offset, size_t length);
};

} // namespace facebook::fboss
