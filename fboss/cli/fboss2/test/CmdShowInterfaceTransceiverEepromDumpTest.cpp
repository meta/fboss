// Copyright (c) Meta Platforms, Inc. and affiliates.

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include "fboss/cli/fboss2/CmdLocalOptions.h"
#include "fboss/cli/fboss2/commands/show/interface/transceiver/eeprom/CmdShowInterfaceTransceiverEepromDump.h"
#include "fboss/cli/fboss2/test/CmdHandlerTestBase.h"

#include <folly/io/IOBuf.h>

#include <set>
#include <string_view>

using namespace ::testing;

namespace facebook::fboss {

namespace {

using Dump = CmdShowInterfaceTransceiverEepromDump;

constexpr int kLowerMemory = -1;
constexpr int32_t kPortId = 1;
constexpr int32_t kTransceiverId = 0;
constexpr uint8_t kIdentifierQsfpDD = 0x18;
const std::string kPortName = "eth1/1/1";

size_t countOf(std::string_view text, std::string_view needle) {
  size_t count = 0;
  for (auto pos = text.find(needle); pos != std::string_view::npos;
       pos = text.find(needle, pos + needle.size())) {
    count++;
  }
  return count;
}

std::vector<int> pageNumbers(const std::vector<Dump::PageReadConfig>& pages) {
  std::vector<int> result;
  result.reserve(pages.size());
  for (const auto& page : pages) {
    result.push_back(page.page);
  }
  return result;
}

// Lower memory followed by every upper page 0x00-0xFF not in `skipped`
std::vector<int> allPagesExcept(const std::set<int>& skipped) {
  std::vector<int> result = {kLowerMemory};
  for (int page = 0x00; page <= 0xFF; page++) {
    if (!skipped.contains(page)) {
      result.push_back(page);
    }
  }
  return result;
}

} // namespace

TEST(CmdShowInterfaceTransceiverEepromDumpTest, allFlagIsRegistered) {
  const auto options =
      CmdShowInterfaceTransceiverEepromDumpTraits().LocalOptions;

  ASSERT_EQ(options.size(), 1);
  EXPECT_EQ(options[0].name, "--all");
  EXPECT_TRUE(options[0].isFlag);
}

TEST(CmdShowInterfaceTransceiverEepromDumpTest, cmisFlatMemDumpsLowerAndPage0) {
  const Dump::CmisPageSupport support{
      .flatMem = true,
      .supportedPages = 0xFF,
      .moduleCharacteristics = 0xFF,
      .supportedControls = 0xFF,
      .cdbSupport = 0xFF,
      .vdmSupport = 0xFF,
  };

  const auto pages = Dump::getAllCmisPages(support);

  ASSERT_EQ(pageNumbers(pages), (std::vector<int>{kLowerMemory, 0x00}));
  EXPECT_EQ(pages[0].offset, 0);
  EXPECT_EQ(pages[0].length, 128);
  EXPECT_EQ(pages[1].offset, 128);
  EXPECT_EQ(pages[1].length, 128);
}

TEST(CmdShowInterfaceTransceiverEepromDumpTest, cmisSkipsUnadvertisedPages) {
  const Dump::CmisPageSupport support{};

  std::set<int> skipped = {0x03, 0x04, 0x05, 0x12, 0x13, 0x14, 0x15, 0x16};
  for (int page = 0x20; page <= 0x2F; page++) {
    skipped.insert(page);
  }
  for (int page = 0x9F; page <= 0xAF; page++) {
    skipped.insert(page);
  }
  EXPECT_EQ(
      pageNumbers(Dump::getAllCmisPages(support)), allPagesExcept(skipped));
}

TEST(
    CmdShowInterfaceTransceiverEepromDumpTest,
    cmisDumpsEveryPageIfAdvertised) {
  const Dump::CmisPageSupport support{
      // Network path, VDM, diagnostics, page 05h and page 03h
      .supportedPages = 0b1110'1100,
      // Timing page 15h
      .moduleCharacteristics = 0b0000'1000,
      // Tunable transmitter (pages 04h and 12h)
      .supportedControls = 0b0100'0000,
      // One CDB instance with EPL pages A0h-AFh
      .cdbSupport = 0b0100'0111,
      // VDM groups 1-4
      .vdmSupport = 0x03,
  };

  EXPECT_EQ(pageNumbers(Dump::getAllCmisPages(support)), allPagesExcept({}));
}

TEST(CmdShowInterfaceTransceiverEepromDumpTest, cmisSkipsUnadvertisedGroups) {
  const Dump::CmisPageSupport support{
      .supportedPages = 0b0110'0100,
      // One CDB instance with EPL pages A0h-A1h
      .cdbSupport = 0b0100'0010,
      // VDM group 1 only
      .vdmSupport = 0x00,
  };

  std::set<int> skipped = {0x04, 0x05, 0x12, 0x15, 0x16};
  skipped.insert({0x21, 0x22, 0x23, 0x25, 0x26, 0x27, 0x29, 0x2A, 0x2B});
  for (int page = 0xA2; page <= 0xAF; page++) {
    skipped.insert(page);
  }
  EXPECT_EQ(
      pageNumbers(Dump::getAllCmisPages(support)), allPagesExcept(skipped));
}

TEST(CmdShowInterfaceTransceiverEepromDumpTest, sff8636FlatMemDumpsPage0) {
  EXPECT_EQ(
      pageNumbers(Dump::getAllSff8636Pages(/*flatMem=*/true, 0b1100'0000)),
      (std::vector<int>{kLowerMemory, 0x00}));
}

TEST(CmdShowInterfaceTransceiverEepromDumpTest, sff8636SkipsUnprovidedPages) {
  // Page 02h and page 01h provided
  EXPECT_EQ(
      pageNumbers(Dump::getAllSff8636Pages(/*flatMem=*/false, 0b1100'0000)),
      allPagesExcept({}));
  EXPECT_EQ(
      pageNumbers(Dump::getAllSff8636Pages(/*flatMem=*/false, 0x00)),
      allPagesExcept({0x01, 0x02}));
}

// Module that fails every read after the identifier, e.g. flaky I2C
class CmdShowInterfaceTransceiverEepromDumpFailedReadTest
    : public CmdHandlerTestBase {
 public:
  void SetUp() override {
    CmdHandlerTestBase::SetUp();
    setupMockedAgentServer();

    PortInfoThrift portInfo;
    portInfo.portId() = kPortId;
    portInfo.name() = kPortName;
    EXPECT_CALL(getMockAgent(), getAllPortInfo(_))
        .WillRepeatedly(
            Invoke([portInfo](auto& entries) { entries[kPortId] = portInfo; }));

    TransceiverIdxThrift transceiverIdx;
    transceiverIdx.transceiverId() = kTransceiverId;
    PortStatus status;
    status.transceiverIdx() = transceiverIdx;
    EXPECT_CALL(getMockAgent(), getPortStatus(_, _))
        .WillRepeatedly(Invoke([status](auto& entries, auto /* ports */) {
          entries[kPortId] = status;
        }));

    EXPECT_CALL(getQsfpService(), readTransceiverRegister(_, _))
        .WillRepeatedly(Invoke([](auto& responses, auto request) {
          const auto& param = *request->parameter();
          const bool identifierRead = !param.page().has_value() &&
              *param.offset() == 0 && param.length().value_or(0) == 1;
          auto& response = responses[kTransceiverId];
          response.valid() = identifierRead;
          if (identifierRead) {
            response.data() =
                folly::IOBuf(folly::IOBuf::COPY_BUFFER, &kIdentifierQsfpDD, 1);
          }
        }));
  }

  void TearDown() override {
    CmdLocalOptions::getInstance()->setLocalOption(
        kEepromDumpCommandName, kEepromDumpAllFlag, "false");
    CmdHandlerTestBase::TearDown();
  }

  std::string dump() {
    return Dump().queryClient(
        localhost(), utils::PortList({kPortName}), utils::Message({}));
  }
};

TEST_F(CmdShowInterfaceTransceiverEepromDumpFailedReadTest, defaultPagesError) {
  const auto output = dump();

  const auto sections = countOf(output, "\n--- ");
  EXPECT_GT(sections, 0);
  EXPECT_EQ(countOf(output, "Error: Read failed"), sections);
}

TEST_F(
    CmdShowInterfaceTransceiverEepromDumpFailedReadTest,
    allPagesErrorInsteadOfMatchingPage0) {
  CmdLocalOptions::getInstance()->setLocalOption(
      kEepromDumpCommandName, kEepromDumpAllFlag, "true");

  const auto output = dump();

  // Lower memory plus upper pages 0x00-0xFF
  EXPECT_EQ(countOf(output, "Error: Read failed"), size_t{1 + 256});
  EXPECT_THAT(output, Not(HasSubstr("Same as page 0x00")));
}

} // namespace facebook::fboss
