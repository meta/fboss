/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the BSD-style license found in the
 * LICENSE file in the root directory of this source tree.
 */
#include "fboss/agent/packet/bcm/DnxModHeader.h"
#include "fboss/agent/packet/HdrParseError.h"

#include <folly/io/IOBuf.h>
#include <gtest/gtest.h>
#include <array>
#include <optional>
#include <tuple>

namespace facebook::fboss {
namespace {
// Jericho3 SDK 14.2 eventor report's fixed DNX v0 prefix: event ID=1,
// sequence=0, timestamp=0x0000000a2bf41bec, SSPA=18, DSPA=trap ID 27.
// The following sampled Ethernet frame is outside this 32-byte prefix.
constexpr std::array<uint8_t, 32> kHeader{
    0x04, 0x08, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x0A, 0x2B, 0xF4, 0x1B, 0xEC, 0x00, 0x00, 0x00, 0x12, 0x00, 0x10,
    0x00, 0x1B, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
};

DnxModHeader decode(const std::array<uint8_t, 32>& bytes) {
  const auto buf = folly::IOBuf::wrapBuffer(bytes.data(), bytes.size());
  folly::io::Cursor cursor(buf.get());
  return DnxModHeader::deserialize(cursor);
}
} // namespace

// Decode the DNX v0 fixed prefix and preserve its report fields and raw bytes.
TEST(DnxModHeaderTest, ExtractsFields) {
  const auto header = decode(kHeader);
  EXPECT_EQ(
      std::make_tuple(
          header.version, header.eventId, header.sequenceNumber, header.sspa),
      std::make_tuple(0, 1, uint32_t{0}, uint32_t{18}));
  EXPECT_EQ(header.timestamp, uint64_t{0x0000000A2BF41BEC});
  EXPECT_EQ(header.trapId(), std::optional<uint16_t>{27});
  EXPECT_EQ(header.rawHeader, kHeader);
}

// Interpret the shared DNX field according to its selector: trap ID,
// destination system port, or neither for an unknown selector. A trap ID of
// zero must remain present rather than being treated as missing.
TEST(DnxModHeaderTest, DistinguishesTrapAndDestinationPort) {
  for (const auto& [tag, trap, port] : std::array<
           std::
               tuple<uint8_t, std::optional<uint16_t>, std::optional<uint16_t>>,
           3>{
           {{0x10, 0xAB, std::nullopt},
            {0x0C, std::nullopt, 0xAB},
            {0x11, std::nullopt, std::nullopt}}}) {
    auto bytes = kHeader;
    bytes[21] = tag;
    bytes[23] = 0xAB;
    const auto header = decode(bytes);
    EXPECT_EQ(
        std::make_tuple(header.trapId(), header.destinationSystemPortId()),
        std::make_tuple(trap, port));
  }
  auto bytes = kHeader;
  bytes[22] = bytes[23] = 0;
  EXPECT_EQ(decode(bytes).trapId(), std::optional<uint16_t>{0});
}

// Reject a 31-byte capture of the 32-byte DNX header and an unsupported
// header version. Neither failure may advance the supplied cursor.
TEST(DnxModHeaderTest, ShortOrUnsupportedHeaderDoesNotConsumeInput) {
  auto bytes = kHeader;
  const auto shortBuffer = folly::IOBuf::wrapBuffer(bytes.data(), 31);
  folly::io::Cursor shortHeader(shortBuffer.get());
  EXPECT_THROW(DnxModHeader::deserialize(shortHeader), HdrParseError);
  EXPECT_EQ(shortHeader.totalLength(), 31);
  bytes[0] = 0x1A;
  const auto buf = folly::IOBuf::wrapBuffer(bytes.data(), bytes.size());
  folly::io::Cursor outer(buf.get());
  EXPECT_THROW(DnxModHeader::deserialize(outer), HdrParseError);
  EXPECT_EQ(outer.totalLength(), bytes.size());
}
} // namespace facebook::fboss
