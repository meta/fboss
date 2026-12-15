// Copyright (c) Meta Platforms, Inc. and affiliates.
//
// This source code is licensed under the BSD-style license found in the
// LICENSE file in the root directory of this source tree.
#pragma once

#include <folly/IPAddress.h>
#include <folly/MacAddress.h>
#include <folly/io/IOBuf.h>

#include <cstdint>

namespace facebook::fboss {

namespace fake_pkt {
inline constexpr size_t kEthHeaderLen = 14;
inline constexpr size_t kVlanTagLen = 4;
inline constexpr uint16_t kEtherTypeVlan = 0x8100;
inline constexpr uint16_t kEtherTypeIPv4 = 0x0800;
inline constexpr uint16_t kEtherTypeIPv6 = 0x86DD;
inline constexpr uint16_t kEtherTypeArp = 0x0806;
inline constexpr uint16_t kEtherTypeLacp = 0x8809;
inline constexpr uint16_t kEtherTypeLldp = 0x88CC;
inline constexpr uint16_t kEtherTypeEapol = 0x888E;

inline constexpr size_t kIPv4MinHeaderLen = 20;
inline constexpr size_t kIPv4TtlOffset = 8;
inline constexpr size_t kIPv4ChecksumOffset = 10;
inline constexpr size_t kIPv6HeaderLen = 40;
inline constexpr size_t kIPv6HopLimitOffset = 7;

inline constexpr uint8_t kIpProtoTcp = 6;
inline constexpr uint8_t kIpProtoUdp = 17;
inline constexpr uint8_t kIpProtoIcmp = 1;
inline constexpr uint8_t kIpProtoIcmpV6 = 58;
} // namespace fake_pkt

// Header fields extracted once at pipeline entry; later stages never re-parse.
struct PacketMetadata {
  folly::MacAddress dstMac;
  folly::MacAddress srcMac;
  uint16_t etherType{0}; // inner ethertype when VLAN tagged
  bool vlanTagged{false};
  uint16_t vlanId{0}; // from the tag; 0 when untagged or priority tagged
  uint8_t pcp{0};
  uint16_t arpOp{0};

  bool isIPv4{false};
  bool isIPv6{false};
  folly::IPAddress srcIP;
  folly::IPAddress dstIP;
  uint8_t ipProto{0};
  uint8_t ttl{0};
  uint8_t dscp{0};
  bool isFragment{false};
  bool isFirstFragment{true};
  uint16_t l4SrcPort{0};
  uint16_t l4DstPort{0};
  uint8_t tcpFlags{0};
  uint8_t icmpType{0};
  uint8_t icmpCode{0};

  size_t l3Offset{0};
  size_t l4Offset{0};
  size_t pktLen{0};
  bool valid{false};

  size_t l3Len() const {
    return pktLen - l3Offset;
  }
};

PacketMetadata parsePacket(const folly::IOBuf& pkt);

// Recomputes the IPv4 header checksum at ipOffset in place.
void recalcIPv4Checksum(folly::IOBuf& buf, size_t ipOffset);

} // namespace facebook::fboss
