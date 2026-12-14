/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the BSD-style license found in the
 * LICENSE file in the root directory of this source tree.
 */
#include "fboss/agent/packet/SampledPacketDecoder.h"

#include <algorithm>
#include <stdexcept>
#include <string_view>
#include <utility>

#include <folly/logging/xlog.h>

#include "fboss/agent/FbossError.h"
#include "fboss/agent/packet/Ethertype.h"
#include "fboss/agent/packet/HdrParseError.h"

namespace facebook::fboss {
namespace {

using folly::io::Cursor;
using State = SampledPacketDecodeState;
using Layer = SampledPacketStartingLayer;

// Record the decode failure while retaining headers already decoded.
// Malformed declarations are logged at a limited rate.
void setFailure(
    DecodedSampledPacket& result,
    State state,
    std::string message) {
  if (state == State::MALFORMED) {
    XLOG_EVERY_MS(ERR, 1000) << "Sampled packet decode error: " << message;
  }
  result.state = state;
  result.message = std::move(message);
}

// Determine whether the sample contains IPv4 or IPv6, decoding Ethernet
// framing when present. Return nullopt and mark the sample UNSUPPORTED
// when its network protocol cannot be decoded.
std::optional<Layer> networkLayer(
    DecodedSampledPacket& result,
    Cursor& cursor,
    Layer startingLayer) {
  if (startingLayer == Layer::IPV4 || startingLayer == Layer::IPV6) {
    return startingLayer;
  }
  if (startingLayer == Layer::ETHERNET) {
    const auto before = cursor.totalLength();
    result.ethernet.emplace(cursor);
    result.consumedHeaderBytes = before - cursor.totalLength();
    const auto etherType =
        static_cast<ETHERTYPE>(result.ethernet->getEtherType());
    if (etherType == ETHERTYPE::ETHERTYPE_IPV4) {
      return Layer::IPV4;
    }
    if (etherType == ETHERTYPE::ETHERTYPE_IPV6) {
      return Layer::IPV6;
    }
    setFailure(result, State::UNSUPPORTED, "Unsupported Ethernet payload");
    return std::nullopt;
  }
  setFailure(
      result, State::UNSUPPORTED, "Unknown sampled packet starting layer");
  return std::nullopt;
}

// Decode the complete IPv4 header, including options, and retain its fields.
// Return the declared payload size for transport decoding, or nullopt for
// incomplete or invalid headers and non-first fragments.
std::optional<size_t> decodeIpv4(DecodedSampledPacket& result, Cursor& cursor) {
  const auto available = cursor.totalLength();
  if (available < IPv4Hdr::minSize()) {
    setFailure(result, State::TRUNCATED, "Captured IPv4 header is incomplete");
    return std::nullopt;
  }
  try {
    // Construct the complete IPv4 header in the result, including options,
    // so its fields remain available if transport decoding later fails.
    result.ipv4.emplace(cursor);
  } catch (const HdrParseError& error) {
    const auto state = std::string_view(error.what()).find("too small") !=
            std::string_view::npos
        ? State::TRUNCATED
        : State::MALFORMED;
    setFailure(result, state, error.what());
    return std::nullopt;
  }
  const auto& header = *result.ipv4;
  result.consumedHeaderBytes += available - cursor.totalLength();
  result.reportedIpPacketLength = header.length;
  result.ipPayloadTruncated = available < header.length;
  result.protocol = static_cast<IP_PROTO>(header.protocol);
  if (header.fragmentOffset != 0) {
    setFailure(result, State::UNSUPPORTED, "Non-first IPv4 fragment");
    return std::nullopt;
  }
  return header.payloadSize();
}

// Preserve the fixed IPv6 fields before attempting extension decoding,
// leaving the caller cursor unchanged. Return false for incomplete or invalid
// headers and unsupported jumbo payloads.
bool decodeFixedIpv6(DecodedSampledPacket& result, Cursor cursor) {
  const auto available = cursor.totalLength();
  if (available < IPv6Hdr::size()) {
    setFailure(result, State::TRUNCATED, "Captured IPv6 header is incomplete");
    return false;
  }
  try {
    // Decode only fixed-header fields so they survive extension
    // failures; decodeIpv6 validates extensions against capture and payload
    // bounds.
    result.ipv6 = IPv6Hdr::fromFixedHeader(cursor);
  } catch (const HdrParseError& error) {
    setFailure(result, State::MALFORMED, error.what());
    return false;
  }
  result.consumedHeaderBytes += IPv6Hdr::size();
  const auto reported = IPv6Hdr::size() + result.ipv6->payloadLength;
  result.reportedIpPacketLength = reported;
  result.ipPayloadTruncated = available < reported;
  if (result.ipv6->payloadLength == 0 &&
      result.ipv6->nextHeader ==
          static_cast<uint8_t>(IP_PROTO::IP_PROTO_IPV6_HOPOPT)) {
    result.reportedIpPacketLength.reset();
    result.ipPayloadTruncated.reset();
    setFailure(result, State::UNSUPPORTED, "IPv6 jumbo payload is unsupported");
    return false;
  }
  return true;
}

// Decode IPv6 and its extension headers, distinguishing missing captured
// bytes from invalid declared lengths. Return the remaining declared payload
// size for transport decoding, or nullopt when decoding cannot continue.
std::optional<size_t> decodeIpv6(DecodedSampledPacket& result, Cursor& cursor) {
  if (!decodeFixedIpv6(result, cursor)) {
    return std::nullopt;
  }
  auto& header = *result.ipv6;
  cursor.skip(IPv6Hdr::size());
  size_t remaining = header.payloadLength;
  cursor = Cursor(cursor, std::min(cursor.totalLength(), remaining));
  auto next = header.nextHeader;
  auto length = IPv6Hdr::getExtensionHeaderLength(next, 0);
  if (length) {
    header.nextHeaderChain.push_back(next);
  }
  while (length) {
    if (remaining < *length) {
      setFailure(
          result,
          State::MALFORMED,
          "IPv6 payload is shorter than the extension header minimum");
      return std::nullopt;
    }
    const auto captured = cursor.totalLength();
    if (captured < 2) {
      setFailure(
          result, State::TRUNCATED, "Captured IPv6 extension is incomplete");
      return std::nullopt;
    }
    const auto following = cursor.read<uint8_t>();
    length = IPv6Hdr::getExtensionHeaderLength(next, cursor.read<uint8_t>());
    if (*length > remaining) {
      setFailure(
          result,
          State::MALFORMED,
          "IPv6 extension header length exceeds the declared payload");
      return std::nullopt;
    }
    if (captured < *length) {
      setFailure(
          result, State::TRUNCATED, "Captured IPv6 extension is incomplete");
      return std::nullopt;
    }
    bool nonFirstFragment = false;
    if (next == static_cast<uint8_t>(IP_PROTO::IP_PROTO_IPV6_FRAG)) {
      const auto flags = cursor.readBE<uint16_t>();
      nonFirstFragment = (flags & 0xfff8) != 0;
      result.ipv6MoreFragments = (flags & 1) != 0;
      cursor.skip(*length - 4);
    } else {
      cursor.skip(*length - 2);
    }
    remaining -= *length;
    header.extensionHeadersLength += *length;
    result.consumedHeaderBytes += *length;
    if (nonFirstFragment) {
      result.protocol = IP_PROTO::IP_PROTO_IPV6_FRAG;
      setFailure(result, State::UNSUPPORTED, "Non-first IPv6 fragment");
      return std::nullopt;
    }
    next = following;
    header.nextHeaderChain.push_back(next);
    length = IPv6Hdr::getExtensionHeaderLength(next, 0);
  }
  result.protocol = static_cast<IP_PROTO>(next);
  return remaining;
}

// Determine whether the full transport header can be decoded.
// Return false and record the failure when the header exceeds the capture
// or declared payload, accounting for headers split across IPv4 fragments.
bool transportFits(
    DecodedSampledPacket& result,
    size_t declared,
    size_t captured,
    size_t required) {
  if (declared < required) {
    // IPv4 transport headers may span fragments. IPv6 first fragments must
    // contain the complete header chain (RFC 8200, section 4.5).
    const bool ipv4MoreFragments = result.ipv4 && result.ipv4->moreFragments;
    setFailure(
        result,
        ipv4MoreFragments ? State::TRUNCATED : State::MALFORMED,
        ipv4MoreFragments ? "Transport header spans IPv4 fragments"
                          : "IP payload is shorter than its header");
    return false;
  }
  if (captured < required) {
    setFailure(
        result, State::TRUNCATED, "Captured transport header is incomplete");
    return false;
  }
  return true;
}

// Store UDP fields only after validating the fixed header and UDP length.
// A fragmented datagram may declare a length beyond this fragment.
void decodeUdp(DecodedSampledPacket& result, Cursor& cursor, size_t declared) {
  if (!transportFits(
          result, declared, cursor.totalLength(), UDPHeader::size())) {
    return;
  }
  UDPHeader header;
  header.parse(&cursor);
  const bool fragmented =
      (result.ipv4 && result.ipv4->moreFragments) || result.ipv6MoreFragments;
  if (header.length < UDPHeader::size() ||
      (!fragmented && header.length > declared)) {
    setFailure(
        result, State::MALFORMED, "UDP length is outside the IP payload");
    return;
  }
  result.udp = header;
  result.consumedHeaderBytes += UDPHeader::size();
  result.state = State::DECODED_HEADERS;
}

// Store TCP fields only after validating the complete header, including its
// option bytes. Advance past options without requiring a full TCP payload.
void decodeTcp(DecodedSampledPacket& result, Cursor& cursor, size_t declared) {
  const auto captured = cursor.totalLength();
  if (!transportFits(result, declared, captured, TCPHeader::size())) {
    return;
  }
  TCPHeader header;
  header.parse(&cursor);
  const size_t length = (header.dataOffsetAndReserved >> 4) * 4;
  if (length < TCPHeader::size()) {
    setFailure(
        result, State::MALFORMED, "TCP data offset is shorter than its header");
    return;
  }
  if (!transportFits(result, declared, captured, length)) {
    return;
  }
  cursor.skip(length - TCPHeader::size());
  result.tcp = header;
  result.consumedHeaderBytes += length;
  result.state = State::DECODED_HEADERS;
}

// Decode supported transport headers inside the declared IP payload and
// record their offset. IPv6 no-next-header succeeds without transport fields;
// other unsupported protocols preserve IP fields and report UNSUPPORTED.
void decodeTransport(
    DecodedSampledPacket& result,
    Cursor& cursor,
    size_t declared) {
  result.transportHeaderOffset = result.consumedHeaderBytes;
  cursor = Cursor(cursor, std::min(cursor.totalLength(), declared));
  if (*result.protocol == IP_PROTO::IP_PROTO_UDP) {
    decodeUdp(result, cursor, declared);
  } else if (*result.protocol == IP_PROTO::IP_PROTO_TCP) {
    decodeTcp(result, cursor, declared);
  } else if (result.ipv6 && *result.protocol == IP_PROTO::IP_PROTO_IPV6_NONXT) {
    result.transportHeaderOffset.reset();
    result.state = State::DECODED_HEADERS;
  } else {
    result.transportHeaderOffset.reset();
    setFailure(result, State::UNSUPPORTED, "Unsupported IP payload protocol");
  }
  if (result.state == State::DECODED_HEADERS) {
    result.message = "Decoded sampled packet headers";
  }
}

} // namespace

// Decode the headers available in a captured packet prefix, preserving
// successfully decoded fields when later headers cannot be decoded.
// The result distinguishes incomplete headers from truncated packet payload.
DecodedSampledPacket decodeSampledPacketPrefix(
    Cursor cursor,
    SampledPacketStartingLayer startingLayer) {
  DecodedSampledPacket result;
  result.startingLayer = startingLayer;
  result.capturedByteCount = cursor.totalLength();
  try {
    const auto layer = networkLayer(result, cursor, startingLayer);
    if (!layer) {
      return result;
    }
    result.networkHeaderOffset = result.consumedHeaderBytes;
    const auto payload = *layer == Layer::IPV4 ? decodeIpv4(result, cursor)
                                               : decodeIpv6(result, cursor);
    if (payload) {
      decodeTransport(result, cursor, *payload);
    }
  } catch (const HdrParseError& error) {
    setFailure(result, State::TRUNCATED, error.what());
  } catch (const FbossError& error) {
    setFailure(result, State::TRUNCATED, error.what());
    XLOG_EVERY_MS(ERR, 1000)
        << "Sampled packet decode error: " << result.message;
  } catch (const std::out_of_range&) {
    setFailure(
        result, State::TRUNCATED, "Captured prefix ends inside a header");
  }
  return result;
}

} // namespace facebook::fboss
