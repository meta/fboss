// Copyright (c) Meta Platforms, Inc. and affiliates.

#include "fboss/cli/fboss2/commands/show/interface/transceiver/TransceiverLimits.h"

#include <folly/CppAttributes.h>
#include <string>

namespace facebook::fboss {

namespace {

constexpr int kPluggable = 1;

const folly::dynamic* FOLLY_NULLABLE
findKey(const folly::dynamic& map, int key) {
  return map.isObject() ? map.get_ptr(std::to_string(key)) : nullptr;
}

// folly::dynamic objects are unordered, so the lowest connection gives a
// deterministic choice.
const folly::dynamic* FOLLY_NULLABLE
lowestConnection(const folly::dynamic& byConnection) {
  if (!byConnection.isObject()) {
    return nullptr;
  }
  const folly::dynamic* lowest = nullptr;
  int64_t lowestKey = 0;
  for (const auto& [key, thresholds] : byConnection.items()) {
    if (!lowest || key.asInt() < lowestKey) {
      lowest = &thresholds;
      lowestKey = key.asInt();
    }
  }
  return lowest;
}

const folly::dynamic* FOLLY_NULLABLE selectByConnection(
    const folly::dynamic& linkParametersMap,
    const folly::dynamic& byConnection,
    const TcvrState& tcvrState) {
  int connection = kPluggable;
  if (auto identifier = tcvrState.identifier()) {
    if (const auto* connections =
            linkParametersMap.get_ptr("module_connections")) {
      if (const auto* configured =
              findKey(*connections, static_cast<int>(*identifier))) {
        connection = static_cast<int>(configured->asInt());
      }
    }
  }
  if (const auto* thresholds = findKey(byConnection, connection)) {
    return thresholds;
  }
  return lowestConnection(byConnection);
}

std::optional<double> number(
    const folly::dynamic& thresholds,
    const char* key) {
  const auto* value = thresholds.get_ptr(key);
  if (!value || !value->isNumber()) {
    return std::nullopt;
  }
  return value->asDouble();
}

cli::TransceiverLimits toLimits(const folly::dynamic& thresholds) {
  cli::TransceiverLimits limits;
  limits.txPowerMinDbm().from_optional(number(thresholds, "tx_power_min_dbm"));
  limits.txPowerMaxDbm().from_optional(number(thresholds, "tx_power_max_dbm"));
  limits.rxPowerMinDbm().from_optional(number(thresholds, "rx_power_min_dbm"));
  limits.rxPowerMaxDbm().from_optional(number(thresholds, "rx_power_max_dbm"));
  limits.txBiasMinMa().from_optional(number(thresholds, "tx_bias_min_ma"));
  limits.mediaSnrMinDb().from_optional(number(thresholds, "media_snr_min_db"));
  limits.temperatureMinC().from_optional(
      number(thresholds, "temperature_min_celsius"));
  limits.temperatureMaxC().from_optional(
      number(thresholds, "temperature_max_celsius"));
  limits.vccMinV().from_optional(number(thresholds, "vcc_min_v"));
  limits.vccMaxV().from_optional(number(thresholds, "vcc_max_v"));
  return limits;
}

} // namespace

std::optional<cli::TransceiverLimits> selectTransceiverLimits(
    const folly::dynamic& linkParametersMap,
    const TcvrState& tcvrState) {
  auto media = tcvrState.moduleMediaInterface();
  const auto* byMedia = linkParametersMap.isObject()
      ? linkParametersMap.get_ptr("thresholds")
      : nullptr;
  if (!media || !byMedia) {
    return std::nullopt;
  }
  const auto* byConnection = findKey(*byMedia, static_cast<int>(*media));
  if (!byConnection) {
    return std::nullopt;
  }
  const auto* thresholds =
      selectByConnection(linkParametersMap, *byConnection, tcvrState);
  if (!thresholds || !thresholds->isObject()) {
    return std::nullopt;
  }
  return toLimits(*thresholds);
}

} // namespace facebook::fboss
