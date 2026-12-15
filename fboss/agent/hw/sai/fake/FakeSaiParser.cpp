// Copyright (c) Meta Platforms, Inc. and affiliates.
//
// This source code is licensed under the BSD-style license found in the
// LICENSE file in the root directory of this source tree.
#include "fboss/agent/hw/sai/fake/FakeSaiParser.h"

#include <folly/io/Cursor.h>

#include <array>

namespace facebook::fboss {

using namespace fake_pkt;

namespace {

template <size_t N>
folly::ByteRange pullBytes(
    folly::io::Cursor& cursor,
    std::array<uint8_t, N>& buf) {
  cursor.pull(buf.data(), N);
  return folly::ByteRange(buf.data(), N);
}

void parseL4(const folly::IOBuf& pkt, PacketMetadata& meta) {
  if (!meta.isFirstFragment) {
    return;
  }
  folly::io::Cursor cursor(&pkt);
  cursor.skip(meta.l4Offset);
  auto avail = meta.pktLen - meta.l4Offset;
  if (meta.ipProto == kIpProtoTcp || meta.ipProto == kIpProtoUdp) {
    if (avail < 4) {
      return;
    }
    meta.l4SrcPort = cursor.readBE<uint16_t>();
    meta.l4DstPort = cursor.readBE<uint16_t>();
    constexpr size_t kTcpFlagsOffset = 13;
    if (meta.ipProto == kIpProtoTcp && avail > kTcpFlagsOffset) {
      cursor.skip(kTcpFlagsOffset - 4);
      meta.tcpFlags = cursor.read<uint8_t>();
    }
  } else if (meta.ipProto == kIpProtoIcmp || meta.ipProto == kIpProtoIcmpV6) {
    if (avail < 2) {
      return;
    }
    meta.icmpType = cursor.read<uint8_t>();
    meta.icmpCode = cursor.read<uint8_t>();
  }
}

void parseIPv4(const folly::IOBuf& pkt, PacketMetadata& meta) {
  if (meta.l3Len() < kIPv4MinHeaderLen) {
    return;
  }
  folly::io::Cursor cursor(&pkt);
  cursor.skip(meta.l3Offset);
  auto versionIhl = cursor.read<uint8_t>();
  size_t ihl = (versionIhl & 0x0F) * 4;
  if (ihl < kIPv4MinHeaderLen || meta.l3Len() < ihl) {
    return;
  }
  meta.isIPv4 = true;
  auto tos = cursor.read<uint8_t>();
  meta.dscp = tos >> 2;
  meta.ecn = tos & 0x03;
  cursor.skip(4); // total length, identification
  auto flagsFrag = cursor.readBE<uint16_t>();
  auto fragOffset = flagsFrag & 0x1FFF;
  bool moreFragments = flagsFrag & 0x2000;
  meta.isFragment = moreFragments || fragOffset != 0;
  meta.isFirstFragment = fragOffset == 0;
  meta.ttl = cursor.read<uint8_t>();
  meta.ipProto = cursor.read<uint8_t>();
  cursor.skip(2); // checksum
  std::array<uint8_t, 4> addr{};
  meta.srcIP = folly::IPAddress::fromBinary(pullBytes(cursor, addr));
  meta.dstIP = folly::IPAddress::fromBinary(pullBytes(cursor, addr));
  meta.l4Offset = meta.l3Offset + ihl;
  parseL4(pkt, meta);
}

void parseSrh(const folly::IOBuf& pkt, PacketMetadata& meta) {
  if (meta.pktLen < meta.l4Offset + kSrhFixedLen) {
    return;
  }
  folly::io::Cursor cursor(&pkt);
  cursor.skip(meta.l4Offset);
  auto nextHeader = cursor.read<uint8_t>();
  size_t len = kSrhFixedLen + cursor.read<uint8_t>() * 8;
  auto routingType = cursor.read<uint8_t>();
  auto segmentsLeft = cursor.read<uint8_t>();
  auto lastEntry = cursor.read<uint8_t>();
  if (routingType != kRoutingTypeSrh || meta.pktLen < meta.l4Offset + len ||
      kSrhFixedLen + 16 * (size_t(lastEntry) + 1) > len) {
    return;
  }
  meta.hasSrh = true;
  meta.srhNextHeader = nextHeader;
  meta.srhSegmentsLeft = segmentsLeft;
  meta.srhLastEntry = lastEntry;
  meta.srhOffset = meta.l4Offset;
  meta.srhLen = len;
  meta.l4Offset += len;
}

void parseIPv6(const folly::IOBuf& pkt, PacketMetadata& meta) {
  if (meta.l3Len() < kIPv6HeaderLen) {
    return;
  }
  folly::io::Cursor cursor(&pkt);
  cursor.skip(meta.l3Offset);
  meta.isIPv6 = true;
  auto versionTcFlow = cursor.readBE<uint32_t>();
  meta.dscp = (versionTcFlow >> 22) & 0x3F;
  meta.ecn = (versionTcFlow >> 20) & 0x03;
  cursor.skip(2); // payload length
  meta.ipProto = cursor.read<uint8_t>();
  meta.ttl = cursor.read<uint8_t>();
  std::array<uint8_t, 16> addr{};
  meta.srcIP = folly::IPAddress::fromBinary(pullBytes(cursor, addr));
  meta.dstIP = folly::IPAddress::fromBinary(pullBytes(cursor, addr));
  meta.l4Offset = meta.l3Offset + kIPv6HeaderLen;
  if (meta.ipProto == kIpProtoRouting) {
    parseSrh(pkt, meta);
  }
  parseL4(pkt, meta);
}

void parseMpls(const folly::IOBuf& pkt, PacketMetadata& meta) {
  folly::io::Cursor cursor(&pkt);
  cursor.skip(meta.l3Offset);
  size_t avail = meta.l3Len();
  uint8_t depth = 0;
  bool bottomOfStack = false;
  while (!bottomOfStack && depth < kMaxMplsDepth && avail >= kMplsLabelLen) {
    auto entry = cursor.readBE<uint32_t>();
    avail -= kMplsLabelLen;
    if (depth == 0) {
      meta.mplsLabel = entry >> 12;
      meta.mplsExp = (entry >> 9) & 0x07;
      meta.mplsTtl = entry & 0xFF;
    }
    bottomOfStack = entry & 0x100;
    ++depth;
  }
  if (!bottomOfStack) {
    return;
  }
  meta.isMpls = true;
  meta.mplsDepth = depth;
  if (avail == 0) {
    return;
  }
  auto version = cursor.read<uint8_t>() >> 4;
  auto stackOffset = meta.l3Offset;
  meta.l3Offset = meta.mplsPayloadOffset();
  if (version == 4) {
    parseIPv4(pkt, meta);
  } else if (version == 6) {
    parseIPv6(pkt, meta);
  }
  meta.mplsInnerIpVersion = meta.isIPv4 ? 4 : (meta.isIPv6 ? 6 : 0);
  meta.isIPv4 = false;
  meta.isIPv6 = false;
  meta.l3Offset = stackOffset;
}

} // namespace

PacketMetadata parsePacket(const folly::IOBuf& pkt) {
  PacketMetadata meta;
  meta.pktLen = pkt.computeChainDataLength();
  if (meta.pktLen < kEthHeaderLen) {
    return meta;
  }
  folly::io::Cursor cursor(&pkt);
  std::array<uint8_t, 6> mac{};
  meta.dstMac = folly::MacAddress::fromBinary(pullBytes(cursor, mac));
  meta.srcMac = folly::MacAddress::fromBinary(pullBytes(cursor, mac));
  auto etherType = cursor.readBE<uint16_t>();
  meta.l3Offset = kEthHeaderLen;
  if (etherType == kEtherTypeVlan) {
    if (meta.pktLen < kEthHeaderLen + kVlanTagLen) {
      return meta;
    }
    meta.vlanTagged = true;
    auto tci = cursor.readBE<uint16_t>();
    meta.pcp = tci >> 13;
    meta.vlanId = tci & 0x0FFF;
    etherType = cursor.readBE<uint16_t>();
    meta.l3Offset += kVlanTagLen;
  }
  meta.etherType = etherType;
  meta.valid = true;

  if (etherType == kEtherTypeIPv4) {
    parseIPv4(pkt, meta);
  } else if (etherType == kEtherTypeIPv6) {
    parseIPv6(pkt, meta);
  } else if (etherType == kEtherTypeMpls) {
    parseMpls(pkt, meta);
  } else if (etherType == kEtherTypeArp && meta.l3Len() >= 8) {
    cursor.skip(6); // htype, ptype, hlen, plen
    meta.arpOp = cursor.readBE<uint16_t>();
  }
  return meta;
}

folly::IPAddressV6
srhSegment(const folly::IOBuf& pkt, const PacketMetadata& meta, uint8_t index) {
  folly::io::Cursor cursor(&pkt);
  cursor.skip(meta.srhOffset + kSrhFixedLen + 16 * size_t(index));
  std::array<uint8_t, 16> addr{};
  return folly::IPAddressV6::fromBinary(pullBytes(cursor, addr));
}

void recalcIPv4Checksum(folly::IOBuf& buf, size_t ipOffset) {
  folly::io::RWPrivateCursor cursor(&buf);
  cursor.skip(ipOffset);
  size_t headerLen = (cursor.read<uint8_t>() & 0x0F) * 4;

  cursor.reset(&buf);
  cursor.skip(ipOffset + kIPv4ChecksumOffset);
  cursor.writeBE<uint16_t>(0);

  folly::io::Cursor reader(&buf);
  reader.skip(ipOffset);
  uint32_t sum = 0;
  for (size_t i = 0; i < headerLen / 2; ++i) {
    sum += reader.readBE<uint16_t>();
  }
  while (sum >> 16) {
    sum = (sum & 0xFFFF) + (sum >> 16);
  }
  cursor.reset(&buf);
  cursor.skip(ipOffset + kIPv4ChecksumOffset);
  cursor.writeBE<uint16_t>(static_cast<uint16_t>(~sum));
}

} // namespace facebook::fboss
