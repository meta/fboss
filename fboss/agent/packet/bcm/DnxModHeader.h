// Copyright (c) Meta Platforms, Inc. and affiliates.
// All rights reserved.
//
// This source code is licensed under the BSD-style license found in the
// LICENSE file in the root directory of this source tree. An additional grant
// of patent rights can be found in the PATENTS file in the same directory.
//
#pragma once

#include <array>
#include <cstdint>
#include <optional>

#include <folly/io/Cursor.h>

namespace facebook::fboss {

// DNX MOD_OVER_UDP v0 fixed 32-byte prefix. Outer/eventor and post-prefix CPU
// skips remain caller-owned; the trailing eight bytes are preserved opaquely.
struct DnxModHeader {
  static constexpr uint32_t kSize{32};
  static constexpr uint8_t kVersion{0};

  uint8_t version{};
  uint8_t eventId{};
  uint32_t sequenceNumber{};
  uint64_t timestamp{};
  uint32_t sspa{};
  uint32_t dspa{};
  std::array<uint8_t, kSize> rawHeader{};

  constexpr uint32_t size() const {
    return kSize;
  }

  // A trap tag identifies the DSPA representation, not an event/reason mapping.
  bool isTrap() const;
  // A non-trap DSPA has no trap ID; a trap ID of zero remains present.
  std::optional<uint16_t> trapId() const;
  // A DSPA without the system-port tag has no destination system port ID.
  std::optional<uint16_t> destinationSystemPortId() const;

  // Decode the fixed report prefix and leave the cursor at its payload.
  // Parse failures leave the cursor unchanged.
  static DnxModHeader deserialize(folly::io::Cursor& cursor);
};

} // namespace facebook::fboss
