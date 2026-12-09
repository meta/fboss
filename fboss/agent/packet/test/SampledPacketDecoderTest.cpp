/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the BSD-style license found in the
 * LICENSE file in the root directory of this source tree.
 */
#include "fboss/agent/packet/SampledPacketDecoder.h"

#include <folly/io/IOBuf.h>
#include <gtest/gtest.h>
#include <array>
#include <tuple>
#include <vector>

namespace facebook::fboss {
namespace {
using Bytes = std::vector<uint8_t>;
using Layer = SampledPacketStartingLayer;
using State = SampledPacketDecodeState;
using folly::io::Cursor;

// Synthetic 42-byte Ethernet/IPv4/UDP packet with no UDP payload:
//   Ethernet [0..13]: 06:07:08:09:0a:0b -> 00:01:02:03:04:05,
//                    EtherType=0x0800 (IPv4).
//   IPv4 [14..33]: 192.0.2.1 -> 198.51.100.2, TTL=64, protocol=UDP,
//                  total length=28, ID=0x1234, DF set, no options.
//   UDP [34..41]: port 1234 -> 4321, length=8.
//   IPv4 and UDP checksums are zero; checksum validation is not exercised.
Bytes ipv4Udp() {
  return {0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0a,
          0x0b, 0x08, 0x00, 0x45, 0x00, 0x00, 0x1c, 0x12, 0x34, 0x40, 0x00,
          0x40, 0x11, 0x00, 0x00, 0xc0, 0x00, 0x02, 0x01, 0xc6, 0x33, 0x64,
          0x02, 0x04, 0xd2, 0x10, 0xe1, 0x00, 0x08, 0x00, 0x00};
}

// Synthetic 60-byte IPv6/TCP packet without Ethernet framing or TCP payload:
//   IPv6 [0..39]: ::1 -> 2001:db8::2, hop limit=64, next header=TCP,
//                 payload length=20, traffic class=0xab, flow label=0xfffff.
//   TCP [40..59]: port 1234 -> 443, SYN+ACK, header length=20, no options,
//                sequence=0x01020304, acknowledgment=0xaabbccdd,
//                window=0x1234, urgent pointer=0.
//   TCP checksum is zero; checksum validation is not exercised.
Bytes ipv6Tcp() {
  return {0x6a, 0xbf, 0xff, 0xff, 0x00, 0x14, 0x06, 0x40, 0x00, 0x00,
          0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
          0x00, 0x00, 0x00, 0x01, 0x20, 0x01, 0x0d, 0xb8, 0x00, 0x00,
          0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x02,
          0x04, 0xd2, 0x01, 0xbb, 0x01, 0x02, 0x03, 0x04, 0xaa, 0xbb,
          0xcc, 0xdd, 0x50, 0x12, 0x12, 0x34, 0x00, 0x00, 0x00, 0x00};
}

// Insert an eight-byte extension before the TCP fixture, updating IPv6 payload
// length and next-header type. Its encoded contents can model invalid lengths.
Bytes ipv6Extension(std::array<uint8_t, 8> extension, uint8_t next = 0) {
  auto bytes = ipv6Tcp();
  bytes[5] = 28;
  bytes[6] = next;
  bytes.insert(bytes.begin() + 40, extension.begin(), extension.end());
  return bytes;
}

DecodedSampledPacket decode(const Bytes& bytes, Layer layer = Layer::ETHERNET) {
  const auto buf = folly::IOBuf::wrapBuffer(bytes.data(), bytes.size());
  return decodeSampledPacketPrefix(Cursor(buf.get()), layer);
}

// Decode an Ethernet/IPv4/UDP sample and check its MAC, IP and
// port fields. Decode the same bytes starting at IPv4 to verify that samples
// without Ethernet framing still expose the transport fields.
TEST(SampledPacketDecoderTest, ExtractsIpv4UdpFields) {
  const auto bytes = ipv4Udp();
  const auto result = decode(bytes);
  ASSERT_EQ(result.state, State::DECODED_HEADERS);
  ASSERT_TRUE(result.ethernet && result.ipv4 && result.udp);
  EXPECT_EQ(
      std::make_tuple(
          result.ipv4->srcAddr.str(),
          result.ipv4->dstAddr.str(),
          result.udp->srcPort,
          result.udp->dstPort),
      std::make_tuple("192.0.2.1", "198.51.100.2", 1234, 4321));
  EXPECT_EQ(
      result.ethernet->getDstMac(), folly::MacAddress("00:01:02:03:04:05"));
  const auto l3 = decode(Bytes(bytes.begin() + 14, bytes.end()), Layer::IPV4);
  ASSERT_TRUE(l3.ipv4 && l3.udp);
  EXPECT_EQ(l3.udp->dstPort, 4321);
  EXPECT_FALSE(l3.ethernet);
}

// Wrap the IPv6/TCP fixture in Ethernet framing and check that decoding
// preserves the IPv6 addresses and TCP ports from the sampled packet.
TEST(SampledPacketDecoderTest, ExtractsIpv6TcpFields) {
  auto frame = ipv4Udp();
  frame.resize(14);
  frame[12] = 0x86;
  frame[13] = 0xdd;
  const auto tcp = ipv6Tcp();
  frame.insert(frame.end(), tcp.begin(), tcp.end());
  const auto result = decode(frame);
  ASSERT_EQ(result.state, State::DECODED_HEADERS);
  ASSERT_TRUE(result.ipv6 && result.tcp);
  EXPECT_EQ(
      std::make_tuple(
          result.ipv6->srcAddr.str(),
          result.ipv6->dstAddr.str(),
          result.tcp->srcPort,
          result.tcp->dstPort),
      std::make_tuple("::1", "2001:db8::2", 1234, 443));
}

// Decode IPv4/UDP with option bytes and IPv6/TCP with a hop-by-hop extension.
// Check transport offsets and preserve IPv4 options when copying the header.
TEST(SampledPacketDecoderTest, PreservesOptionsAndLocatesTransportHeaders) {
  auto bytes = ipv4Udp();
  bytes[14] = 0x46;
  bytes[17] = 32;
  bytes.insert(bytes.begin() + 34, {1, 1, 0, 0});
  const auto packet = decode(bytes);
  ASSERT_EQ(packet.state, State::DECODED_HEADERS);
  ASSERT_TRUE(packet.ipv4 && packet.udp);
  const IPv4Hdr copied(*packet.ipv4);
  IPv4Hdr assigned;
  assigned = *packet.ipv4;
  const Bytes options{1, 1, 0, 0};
  EXPECT_EQ(Bytes(copied.optionBuf, copied.optionBuf + 4), options);
  EXPECT_EQ(Bytes(assigned.optionBuf, assigned.optionBuf + 4), options);
  EXPECT_EQ(packet.udp->dstPort, 4321);
  EXPECT_EQ(packet.transportHeaderOffset, 38);
  const auto extended =
      decode(ipv6Extension({6, 0, 0, 0, 0, 0, 0, 0}), Layer::IPV6);
  ASSERT_EQ(extended.state, State::DECODED_HEADERS);
  ASSERT_TRUE(extended.tcp);
  EXPECT_EQ(extended.tcp->dstPort, 443);
  EXPECT_EQ(extended.transportHeaderOffset, 48);
}

// Vary capture boundaries and declared IP lengths to distinguish missing
// captured bytes (TRUNCATED) from invalid declarations (MALFORMED). Retain
// decoded IP fields on failure and accept complete headers with missing
// payload.
TEST(SampledPacketDecoderTest, RetainsFieldsFromIncompleteCaptures) {
  auto bytes = ipv4Udp();
  const auto partial = decode(Bytes(bytes.begin(), bytes.end() - 1));
  EXPECT_EQ(partial.state, State::TRUNCATED);
  EXPECT_TRUE(partial.ipv4);
  EXPECT_FALSE(partial.udp);
  // Only four declared IPv4 payload bytes cannot contain an eight-byte UDP
  // header.
  bytes[17] = 24;
  EXPECT_EQ(decode(bytes).state, State::MALFORMED);
  // Complete headers remain usable when the declared UDP payload was not
  // captured.
  bytes[17] = 36;
  bytes[39] = 16;
  const auto payload = decode(bytes);
  EXPECT_EQ(payload.state, State::DECODED_HEADERS);
  EXPECT_EQ(payload.ipPayloadTruncated, true);
  // Capture only four bytes of the eight-byte hop-by-hop extension.
  const auto extension = ipv6Extension({6, 0, 0, 0, 0, 0, 0, 0});
  const auto v6 =
      decode(Bytes(extension.begin(), extension.begin() + 44), Layer::IPV6);
  EXPECT_EQ(v6.state, State::TRUNCATED);
  ASSERT_TRUE(v6.ipv6);
  EXPECT_EQ(v6.ipv6->payloadLength, 28);
  EXPECT_EQ(v6.ipv6->nextHeader, 0);
  EXPECT_EQ(v6.ipv6->srcAddr.str(), "::1");
  EXPECT_EQ(v6.ipv6->dstAddr.str(), "2001:db8::2");
  EXPECT_FALSE(v6.tcp);

  // The captured extension declares 24 bytes, but IPv6 declares only 20.
  auto malformed = ipv6Extension({6, 2, 0, 0, 0, 0, 0, 0});
  malformed[5] = 20;
  const auto invalid = decode(malformed, Layer::IPV6);
  EXPECT_EQ(invalid.state, State::MALFORMED);
  ASSERT_TRUE(invalid.ipv6);
  EXPECT_EQ(invalid.ipv6->srcAddr.str(), "::1");
  EXPECT_EQ(invalid.ipv6->dstAddr.str(), "2001:db8::2");
  EXPECT_FALSE(invalid.tcp || invalid.udp);
}

// Check IPv4 headers split across fragments and IPv6 first/non-first fragments.
// Decode UDP only when an IPv6 first fragment contains the full header;
// report non-first fragments as UNSUPPORTED. Distinguish a first fragment's
// invalid declared header length from missing captured header bytes.
TEST(SampledPacketDecoderTest, DoesNotTreatFragmentPayloadAsTransportHeaders) {
  auto ipv4 = ipv4Udp();
  ipv4[23] = 6;
  for (const auto& [flags, expected] : std::array<std::pair<uint8_t, State>, 2>{
           {{0x20, State::TRUNCATED}, {0, State::MALFORMED}}}) {
    ipv4[20] = flags;
    const auto result = decode(ipv4);
    EXPECT_EQ(result.state, expected);
    EXPECT_FALSE(result.tcp || result.udp);
  }
  auto bytes = ipv6Extension({17, 0, 0, 0, 0x12, 0x34, 0x56, 0x78}, 44);
  bytes[5] = 16;
  bytes.resize(48);
  const auto udp = ipv4Udp();
  bytes.insert(bytes.end(), udp.begin() + 34, udp.end());
  bytes[53] = 16;
  for (const auto& [flags, expected] : std::array<std::pair<uint8_t, State>, 2>{
           {{8, State::UNSUPPORTED}, {1, State::DECODED_HEADERS}}}) {
    SCOPED_TRACE(flags);
    bytes[43] = flags;
    const auto result = decode(bytes, Layer::IPV6);
    EXPECT_EQ(result.state, expected);
    EXPECT_EQ(result.udp.has_value(), flags == 1);
  }
  bytes[43] = 1;
  for (const auto& [declared, expected] :
       std::array<std::pair<uint8_t, State>, 2>{
           {{12, State::MALFORMED}, {16, State::TRUNCATED}}}) {
    SCOPED_TRACE(declared);
    bytes[5] = declared;
    const auto result =
        decode(Bytes(bytes.begin(), bytes.begin() + 52), Layer::IPV6);
    EXPECT_EQ(result.state, expected);
    EXPECT_FALSE(result.udp);
  }
}
} // namespace
} // namespace facebook::fboss
