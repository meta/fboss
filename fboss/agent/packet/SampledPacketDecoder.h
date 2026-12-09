/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the BSD-style license found in the
 * LICENSE file in the root directory of this source tree.
 */
#pragma once

#include <cstddef>
#include <optional>
#include <string>

#include <folly/io/Cursor.h>

#include "fboss/agent/packet/EthHdr.h"
#include "fboss/agent/packet/IPProto.h"
#include "fboss/agent/packet/IPv4Hdr.h"
#include "fboss/agent/packet/IPv6Hdr.h"
#include "fboss/agent/packet/TCPHeader.h"
#include "fboss/agent/packet/UDPHeader.h"

namespace facebook::fboss {

enum class SampledPacketStartingLayer { ETHERNET, IPV4, IPV6, UNKNOWN };

enum class SampledPacketDecodeState {
  TRUNCATED,
  MALFORMED,
  UNSUPPORTED,
  DECODED_HEADERS,
};

struct DecodedSampledPacket {
  SampledPacketStartingLayer startingLayer{SampledPacketStartingLayer::UNKNOWN};
  SampledPacketDecodeState state{SampledPacketDecodeState::UNSUPPORTED};
  std::string message;
  size_t capturedByteCount{0};
  // Offsets are relative to the supplied cursor, not to an outer MOD report.
  size_t consumedHeaderBytes{0};
  std::optional<size_t> networkHeaderOffset;
  std::optional<size_t> transportHeaderOffset;
  std::optional<IP_PROTO> protocol;
  // The IP header's reported length is not the original Ethernet frame length.
  std::optional<size_t> reportedIpPacketLength;
  std::optional<bool> ipPayloadTruncated;
  // The more-fragments bit from a captured IPv6 Fragment header.
  bool ipv6MoreFragments{false};
  std::optional<EthHdr> ethernet;
  std::optional<IPv4Hdr> ipv4;
  std::optional<IPv6Hdr> ipv6;
  std::optional<UDPHeader> udp;
  std::optional<TCPHeader> tcp;
};

// Decode the captured header prefix while retaining successfully decoded
// fields. DECODED_HEADERS indicates complete headers even when the payload is
// truncated.
DecodedSampledPacket decodeSampledPacketPrefix(
    folly::io::Cursor cursor,
    SampledPacketStartingLayer startingLayer);

} // namespace facebook::fboss
