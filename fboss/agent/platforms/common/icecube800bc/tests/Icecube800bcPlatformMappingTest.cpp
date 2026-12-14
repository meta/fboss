/*
 *  Copyright (c) Meta Platforms, Inc. and affiliates.
 *  All rights reserved.
 *
 *  This source code is licensed under the BSD-style license found in the
 *  LICENSE file in the root directory of this source tree. An additional grant
 *  of patent rights can be found in the PATENTS file in the same directory.
 *
 */

#include "fboss/agent/platforms/common/icecube800bc/Icecube800bcPlatformMapping.h"

#include <set>

#include <folly/String.h>
#include <gtest/gtest.h>

namespace facebook::fboss {
namespace {

// The QSFP28 management port (eth1/65/1) is not precoded.
constexpr int kManagementTransceiver = 65;

std::set<int> osfpTransceivers() {
  std::set<int> tcvrs;
  for (int tcvr = 1; tcvr < kManagementTransceiver; ++tcvr) {
    tcvrs.insert(tcvr);
  }
  return tcvrs;
}

int transceiverOf(const std::string& portName) {
  // Port names look like "eth1/<tcvr>/<subport>"; the transceiver is the
  // second '/'-separated field.
  std::vector<std::string_view> parts;
  folly::split('/', portName, parts);
  return folly::to<int>(parts.at(1));
}

struct PinSettings {
  std::set<int> txPrecoded;
  std::set<int> rxPrecoded;
  std::set<int> extendedReach;
  // Transceivers with at least one pin missing TX/RX precoding or RX reach.
  std::set<int> incomplete;
};

PinSettings pinSettings(const PlatformMapping& mapping) {
  PinSettings settings;
  for (const auto& [portId, portEntry] : mapping.getPlatformPorts()) {
    auto tcvr = transceiverOf(*portEntry.mapping()->name());
    for (const auto& [profile, portConfig] : *portEntry.supportedProfiles()) {
      for (const auto& pin : *portConfig.pins()->iphy()) {
        bool txPrecoded =
            pin.tx().has_value() && pin.tx()->precoding().has_value();
        bool rxPrecoded =
            pin.rx().has_value() && pin.rx()->precoding().has_value();
        bool extendedReach = pin.rx().has_value() &&
            pin.rx()->rxReach() == phy::RxReach::RX_EXTENDED_REACH;
        if (txPrecoded) {
          settings.txPrecoded.insert(tcvr);
        }
        if (rxPrecoded) {
          settings.rxPrecoded.insert(tcvr);
        }
        if (extendedReach) {
          settings.extendedReach.insert(tcvr);
        }
        if (!txPrecoded || !rxPrecoded || !extendedReach) {
          settings.incomplete.insert(tcvr);
        }
      }
    }
  }
  return settings;
}

} // namespace

TEST(Icecube800bcPlatformMappingTest, precodesAllPortsExceptManagementPort) {
  Icecube800bcPlatformMapping mapping;
  EXPECT_FALSE(mapping.getPlatformPorts().empty());
  auto settings = pinSettings(mapping);
  EXPECT_EQ(settings.txPrecoded, osfpTransceivers());
  EXPECT_EQ(settings.rxPrecoded, osfpTransceivers());
  EXPECT_EQ(settings.extendedReach, osfpTransceivers());
  EXPECT_EQ(settings.incomplete, std::set<int>{kManagementTransceiver});
}

} // namespace facebook::fboss
