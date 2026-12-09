/*
 *  Copyright (c) 2004-present, Facebook, Inc.
 *  All rights reserved.
 *
 *  This source code is licensed under the BSD-style license found in the
 *  LICENSE file in the root directory of this source tree. An additional grant
 *  of patent rights can be found in the PATENTS file in the same directory.
 *
 */
#include "fboss/agent/packet/tajo/TajoPuntHeader.h"
#include "fboss/agent/packet/SampledPacketDecoder.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <tuple>
#include <vector>

#include <folly/io/Cursor.h>
#include <folly/io/IOBuf.h>
#include <gtest/gtest.h>

namespace facebook::fboss {
namespace {

// Synthetic 40-byte punt prefix in ASIC wire order; no sampled packet follows
// it. Positions below refer to the SDK bitfield buffer after reversing the
// prefix. The packed fields describe an IPv6 sample:
//   bytes  0-7:  future_use = 0
//   bytes  8-11: fwd_qos_tag = 5, qos_group = 18, encap_qos_tag = 0,
//                padding1 = 0, version = 0xB
//   bytes 12-15: receive_time = 0x12345678
//   bytes 16-23: time_stamp = 0x0123456789ABCDEF
//   bytes 24-34: relay_id = 0x1234, padding2 = 0,
//                destination_lp = 0x34567, source_lp = 0x789AB,
//                destination_sp = 0xABCD, source_sp = 0x1234
//   bytes 35-39: lpts_flow_type = 0x5A, code = 0x2A, source = 2,
//                next_header_offset = 18 bytes, tc = 5,
//                fwd_header_type = 6, next_header = 6 (IPv6)
constexpr std::array<uint8_t, 40> kRawPunt{
    0x33, 0x51, 0x22, 0x2A, 0x5A, 0x12, 0x34, 0xAB, 0xCD, 0x78,
    0x9A, 0xB3, 0x45, 0x67, 0x12, 0x34, 0x01, 0x23, 0x45, 0x67,
    0x89, 0xAB, 0xCD, 0xEF, 0x12, 0x34, 0x56, 0x78, 0xB0, 0x00,
    0x09, 0x05, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
};

} // namespace

// Decode a real collector punt prefix and its Ethernet/IPv6/UDP sample,
// retaining only the captured headers. Check its MAC/IP/port fields and
// report the omitted payload as truncated.
TEST(TajoPuntHeaderTest, DecodesCollectorSample) {
  // First 102 bytes of the collector capture, in ASIC wire order:
  //   bytes  0-39: punt source = 9, code = 52, source/destination SP = 36,
  //                next header = Ethernet, next-header offset = 0
  //   bytes 40-53: Ethernet dst = 33:33:00:00:00:01,
  //                src = 42:f4:9f:04:58:5f, EtherType = 0x86DD (IPv6)
  //   bytes 54-93: IPv6 src = fe80::40f4:9fff:fe04:585f, dst = ff02::1,
  //                traffic class = 192, payload length = 64, next header = UDP,
  //                hop limit = 255
  //   bytes 94-101: UDP src/dst port = 6666, length = 64, checksum = 0xF564
  // The declared 56-byte UDP payload is outside this retained prefix.
  const std::vector<uint8_t> captured{
      0x0f, 0x70, 0x09, 0x34, 0x00, 0x00, 0x24, 0x00, 0x24, 0x80, 0x12, 0xc0,
      0x01, 0x2c, 0x04, 0x26, 0x00, 0x1f, 0x94, 0x3f, 0x28, 0x7e, 0x9b, 0x9a,
      0x28, 0x7e, 0x95, 0xf0, 0x10, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
      0x00, 0x00, 0x00, 0x00, 0x33, 0x33, 0x00, 0x00, 0x00, 0x01, 0x42, 0xf4,
      0x9f, 0x04, 0x58, 0x5f, 0x86, 0xdd, 0x6c, 0x00, 0x00, 0x00, 0x00, 0x40,
      0x11, 0xff, 0xfe, 0x80, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x40, 0xf4,
      0x9f, 0xff, 0xfe, 0x04, 0x58, 0x5f, 0xff, 0x02, 0x00, 0x00, 0x00, 0x00,
      0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x1a, 0x0a,
      0x1a, 0x0a, 0x00, 0x40, 0xf5, 0x64};
  const auto& bytes = captured;
  std::array<uint8_t, kTajoNplPuntHeaderBytes> expectedPrefix{};
  std::copy_n(bytes.begin(), expectedPrefix.size(), expectedPrefix.begin());
  auto buffer = folly::IOBuf::wrapBuffer(bytes.data(), bytes.size());
  folly::io::Cursor cursor{buffer.get()};
  const auto punt = parseTajoPuntHeader(cursor);
  ASSERT_TRUE(punt.parsedByWire);
  EXPECT_EQ(punt.rawHeader, expectedPrefix);
  EXPECT_EQ(
      std::make_tuple(
          punt.puntSource,
          punt.code,
          punt.nextHeader,
          punt.nextHeaderOffset,
          punt.sourceSp,
          punt.destinationSp),
      std::make_tuple(9, 52, 1, 0, 36, 36));
  ASSERT_EQ(punt.nextHeaderKind, TajoPuntNextHeaderKind::Ethernet);
  ASSERT_EQ(punt.consumedBytes, kTajoNplPuntHeaderBytes);
  cursor.skip(punt.nextHeaderOffset);
  ASSERT_EQ(cursor.totalLength(), 62);
  const auto packet = decodeSampledPacketPrefix(
      folly::io::Cursor(cursor, 62), SampledPacketStartingLayer::ETHERNET);
  ASSERT_EQ(packet.state, SampledPacketDecodeState::DECODED_HEADERS);
  ASSERT_TRUE(packet.ethernet && packet.ipv6 && packet.udp);
  EXPECT_EQ(
      std::make_tuple(
          packet.ethernet->getDstMac().toString(),
          packet.ethernet->getSrcMac().toString(),
          packet.ethernet->getEtherType()),
      std::make_tuple("33:33:00:00:00:01", "42:f4:9f:04:58:5f", 0x86DD));
  EXPECT_EQ(
      std::make_tuple(
          packet.ipv6->srcAddr.str(),
          packet.ipv6->dstAddr.str(),
          packet.udp->srcPort,
          packet.udp->dstPort),
      std::make_tuple("fe80::40f4:9fff:fe04:585f", "ff02::1", 6666, 6666));
  EXPECT_TRUE(packet.ipPayloadTruncated);
}

TEST(TajoPuntHeaderTest, InnerBytesOnWire) {
  const size_t overhead = kTajoModOuterEthLen + kTajoModOuterIpv6Len +
      kTajoModOuterUdpLen + kTajoNplPuntHeaderBytes;
  // A frame smaller than the fixed outer+punt overhead has no inner sample.
  EXPECT_EQ(tajoModInnerBytesOnWire(overhead - 1, kTajoModOuterEthLen), 0);
  // Otherwise the inner sample is whatever is left after the overhead.
  EXPECT_EQ(tajoModInnerBytesOnWire(overhead + 64, kTajoModOuterEthLen), 64);
}

TEST(TajoPuntHeaderTest, InnerLayoutPredicates) {
  EXPECT_TRUE(tajoPuntInnerHasEthernetHdr(TajoPuntNextHeaderKind::Ethernet));
  EXPECT_FALSE(tajoPuntInnerHasEthernetHdr(TajoPuntNextHeaderKind::Ipv4));

  EXPECT_TRUE(tajoPuntInnerStartsAtL3(TajoPuntNextHeaderKind::Ipv4));
  EXPECT_TRUE(tajoPuntInnerStartsAtL3(TajoPuntNextHeaderKind::Ipv6));
  EXPECT_FALSE(tajoPuntInnerStartsAtL3(TajoPuntNextHeaderKind::Ethernet));
}

// Preserve an opaque punt prefix whose next-header value is unknown.
// Consume only the fixed prefix, retain its raw evidence, and
// leave the reported drop code unset and trailing bytes available.
TEST(TajoPuntHeaderTest, ParseUnknownFallsBackAndAdvancesCursor) {
  constexpr size_t kTrailing = 8;
  auto buf = folly::IOBuf::create(kTajoNplPuntHeaderBytes + kTrailing);
  buf->append(kTajoNplPuntHeaderBytes + kTrailing);
  std::memset(buf->writableData(), 0, buf->length());
  buf->writableData()[12] = 0xA5; // opaque evidence; next-header stays unknown
  std::array<uint8_t, 40> expected{};
  expected[12] = 0xA5;
  folly::io::Cursor cursor{buf.get()};
  const auto parsed = parseTajoPuntHeader(cursor);
  EXPECT_EQ(parsed.consumedBytes, kTajoNplPuntHeaderBytes);
  EXPECT_EQ(parsed.nextHeaderKind, TajoPuntNextHeaderKind::Unknown);
  EXPECT_FALSE(parsed.parsedByWire);
  EXPECT_EQ(parsed.rawHeader, expected);
  EXPECT_FALSE(parsed.reportedCode().has_value());
  EXPECT_EQ(cursor.totalLength(), kTrailing);
}

// Decode a recognized IPv6 punt prefix in ASIC wire order. Check populated
// port/source/code fields and retain the original bytes; a reported code of
// zero is valid rather than absent. Leave bytes after the prefix unconsumed.
TEST(TajoPuntHeaderTest, ParseWellFormedHeaderPopulatesFields) {
  constexpr size_t kTrailing = 4;
  for (const uint8_t code : {uint8_t{0x2A}, uint8_t{0}}) {
    auto wire = kRawPunt;
    wire[3] = code; // reported drop code, including zero
    std::vector<uint8_t> bytes(wire.begin(), wire.end());
    bytes.resize(wire.size() + kTrailing);
    auto buffer = folly::IOBuf::wrapBuffer(bytes.data(), bytes.size());
    folly::io::Cursor cursor{buffer.get()};
    const auto parsed = parseTajoPuntHeader(cursor);
    EXPECT_TRUE(parsed.parsedByWire);
    EXPECT_EQ(parsed.consumedBytes, kTajoNplPuntHeaderBytes);
    EXPECT_EQ(parsed.nextHeaderKind, TajoPuntNextHeaderKind::Ipv6);
    EXPECT_EQ(parsed.sourceSp, 0x1234);
    EXPECT_EQ(parsed.ingressPort, 0x1234); // derived from sourceSp
    EXPECT_EQ(parsed.puntSource, 2);
    EXPECT_EQ(parsed.code, code);
    EXPECT_EQ(parsed.dropReason, code); // dropReason mirrors code
    EXPECT_EQ(parsed.reportedCode(), std::optional<uint8_t>{code});
    EXPECT_EQ(parsed.rawHeader, wire);
    EXPECT_EQ(cursor.totalLength(), kTrailing);
  }
}

// A capture shorter than the fixed punt prefix must return without throwing
// or consuming input.
TEST(TajoPuntHeaderTest, ParseShortBufferDoesNotThrow) {
  constexpr size_t kShort = kTajoNplPuntHeaderBytes - 1;
  auto buf = folly::IOBuf::create(kShort);
  buf->append(kShort);
  std::memset(buf->writableData(), 0, buf->length());
  folly::io::Cursor cursor{buf.get()};
  ParsedTajoPuntHeader parsed;
  EXPECT_NO_THROW({ parsed = parseTajoPuntHeader(cursor); });
  EXPECT_EQ(parsed.consumedBytes, 0);
  EXPECT_FALSE(parsed.parsedByWire);
  EXPECT_FALSE(parsed.reportedCode().has_value());
  EXPECT_EQ(cursor.totalLength(), kShort);
}

} // namespace facebook::fboss
