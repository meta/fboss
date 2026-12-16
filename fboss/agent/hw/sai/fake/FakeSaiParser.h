// Copyright (c) Meta Platforms, Inc. and affiliates.
//
// This source code is licensed under the BSD-style license found in the
// LICENSE file in the root directory of this source tree.
#pragma once

#include <folly/IPAddress.h>
#include <folly/MacAddress.h>
#include <folly/io/IOBuf.h>

#include <cstdint>
#include <optional>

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
inline constexpr uint16_t kEtherTypeMpls = 0x8847;

inline constexpr size_t kMplsLabelLen = 4;
inline constexpr uint8_t kMaxMplsDepth = 64;

inline constexpr size_t kIPv4MinHeaderLen = 20;
inline constexpr size_t kIPv4TtlOffset = 8;
inline constexpr size_t kIPv4ChecksumOffset = 10;
inline constexpr size_t kIPv6HeaderLen = 40;
inline constexpr size_t kIPv6HopLimitOffset = 7;
inline constexpr size_t kIPv6PayloadLenOffset = 4;
inline constexpr size_t kIPv6NextHeaderOffset = 6;
inline constexpr size_t kIPv6SrcOffset = 8;
inline constexpr size_t kIPv6DstOffset = 24;
inline constexpr size_t kSrhFixedLen = 8;
inline constexpr size_t kSrhSegmentsLeftOffset = 3;
inline constexpr uint8_t kRoutingTypeSrh = 4;

inline constexpr uint8_t kIpProtoTcp = 6;
inline constexpr uint8_t kIpProtoUdp = 17;
inline constexpr uint8_t kIpProtoIcmp = 1;
inline constexpr uint8_t kIpProtoIcmpV6 = 58;
inline constexpr uint8_t kIpProtoRouting = 43;

// Accessors on a raw IPv4 or IPv6 header; tos is DSCP << 2 | ECN.
inline uint8_t readTos(const uint8_t* ip, bool v4) {
  return v4 ? ip[1] : static_cast<uint8_t>((ip[0] << 4) | (ip[1] >> 4));
}

inline void writeTos(uint8_t* ip, bool v4, uint8_t tos) {
  if (v4) {
    ip[1] = tos;
  } else {
    ip[0] = (ip[0] & 0xF0) | (tos >> 4);
    ip[1] = (ip[1] & 0x0F) | static_cast<uint8_t>(tos << 4);
  }
}

inline void writeTtl(uint8_t* ip, bool v4, uint8_t ttl) {
  ip[v4 ? kIPv4TtlOffset : kIPv6HopLimitOffset] = ttl;
}

inline constexpr uint8_t kEcnNotEct = 0;
inline constexpr uint8_t kEcnEct1 = 1;
inline constexpr uint8_t kEcnEct0 = 2;
inline constexpr uint8_t kEcnCe = 3;

// RFC 6040 section 4.2 tunnel egress ECN; nullopt means drop.
inline std::optional<uint8_t> decapEcn(uint8_t outer, uint8_t inner) {
  if (outer == kEcnCe) {
    if (inner == kEcnNotEct) {
      return std::nullopt;
    }
    return kEcnCe;
  }
  if (outer == kEcnEct1 && inner == kEcnEct0) {
    return kEcnEct1;
  }
  return inner;
}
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
  uint8_t ecn{0};
  bool isFragment{false};
  bool isFirstFragment{true};
  uint16_t l4SrcPort{0};
  uint16_t l4DstPort{0};
  uint8_t tcpFlags{0};
  uint8_t icmpType{0};
  uint8_t icmpCode{0};

  // MPLS: l3Offset is the top label. When the payload under the stack is IP,
  // its fields fill srcIP..icmpCode while isIPv4/isIPv6 stay false.
  bool isMpls{false};
  uint32_t mplsLabel{0};
  uint8_t mplsExp{0};
  uint8_t mplsTtl{0};
  uint8_t mplsDepth{0}; // labels up to and including bottom of stack
  uint8_t mplsInnerIpVersion{0}; // 4, 6, or 0 for a non-IP payload

  // Segment Routing Header (routing type 4) directly after the IPv6 header.
  // ipProto stays kIpProtoRouting; l4Offset points past the SRH.
  bool hasSrh{false};
  uint8_t srhNextHeader{0};
  uint8_t srhSegmentsLeft{0};
  uint8_t srhLastEntry{0};
  size_t srhOffset{0};
  size_t srhLen{0};

  size_t l3Offset{0};
  size_t l4Offset{0};
  size_t pktLen{0};
  bool valid{false};

  size_t l3Len() const {
    return pktLen - l3Offset;
  }
  size_t mplsPayloadOffset() const {
    return l3Offset + fake_pkt::kMplsLabelLen * mplsDepth;
  }
  // Protocol of the header at l4Offset
  uint8_t payloadProto() const {
    return hasSrh ? srhNextHeader : ipProto;
  }
};

PacketMetadata parsePacket(const folly::IOBuf& pkt);

// SRH Segment List[index]; index must be <= meta.srhLastEntry.
folly::IPAddressV6
srhSegment(const folly::IOBuf& pkt, const PacketMetadata& meta, uint8_t index);

// Recomputes the IPv4 header checksum at ipOffset in place.
void recalcIPv4Checksum(folly::IOBuf& buf, size_t ipOffset);

} // namespace facebook::fboss
