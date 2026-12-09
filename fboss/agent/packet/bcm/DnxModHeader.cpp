// Copyright (c) Meta Platforms, Inc. and affiliates.
// All rights reserved.
//
// This source code is licensed under the BSD-style license found in the
// LICENSE file in the root directory of this source tree. An additional grant
// of patent rights can be found in the PATENTS file in the same directory.
//

#include "fboss/agent/packet/bcm/DnxModHeader.h"

#include "fboss/agent/packet/HdrParseError.h"

namespace facebook::fboss {

namespace {
constexpr uint16_t kTrapDspaTag{0x0010};
constexpr uint16_t kSystemPortDspaTag{0x000C};
} // namespace

// Recognize the trap-tagged DSPA encoding without mapping it to a drop reason.
bool DnxModHeader::isTrap() const {
  return (dspa >> 16) == kTrapDspaTag;
}

// Return the raw trap ID, including zero, or nullopt for a non-trap DSPA.
std::optional<uint16_t> DnxModHeader::trapId() const {
  if (!isTrap()) {
    return std::nullopt;
  }
  return static_cast<uint16_t>(dspa & 0xFFFF);
}

// Return the destination system port only when DSPA carries the port tag.
std::optional<uint16_t> DnxModHeader::destinationSystemPortId() const {
  if ((dspa >> 16) != kSystemPortDspaTag) {
    return std::nullopt;
  }
  return static_cast<uint16_t>(dspa & 0xFFFF);
}

// Decode one fixed DNX v0 prefix, preserving its original wire bytes.
// Stop at the following payload; a short or unsupported prefix throws
// HdrParseError without advancing the caller cursor.
DnxModHeader DnxModHeader::deserialize(folly::io::Cursor& cursor) {
  if (!cursor.canAdvance(kSize)) {
    throw HdrParseError("Truncated DNX MOD header: need 32 bytes");
  }

  folly::io::Cursor next{cursor};
  DnxModHeader header;
  header.version = next.read<uint8_t>() >> 4;
  if (header.version != kVersion) {
    throw HdrParseError("Unsupported DNX MOD version");
  }
  next.skip(2);
  header.eventId = next.read<uint8_t>();
  header.sequenceNumber = next.readBE<uint32_t>();
  header.timestamp = next.readBE<uint64_t>();
  header.sspa = next.readBE<uint32_t>();
  header.dspa = next.readBE<uint32_t>();
  next.skip(8);

  folly::io::Cursor wire{cursor};
  wire.pull(header.rawHeader.data(), header.rawHeader.size());
  cursor = next;
  return header;
}

} // namespace facebook::fboss
