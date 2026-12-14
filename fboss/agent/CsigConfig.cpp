// Copyright (c) Meta Platforms, Inc. and affiliates.

#include "fboss/agent/CsigConfig.h"

#include <algorithm>
#include <cstdint>
#include <limits>
#include <map>
#include <set>

#include "fboss/agent/FbossError.h"

namespace facebook::fboss {
namespace {

bool isPowerOfTwo(int64_t value) {
  return value > 0 && (value & (value - 1)) == 0;
}

} // namespace

void validateCsigConfig(const cfg::CsigConfig& config) {
  switch (*config.tagAction()) {
    case cfg::CsigTagAction::PASSTHROUGH:
    case cfg::CsigTagAction::STRIP:
    case cfg::CsigTagAction::UPDATE:
      break;
    default:
      throw FbossError("Invalid CSIG tag action");
  }
  std::map<cfg::CsigTagFormat, int32_t> etherTypes;
  std::map<int32_t, cfg::CsigTagFormat> tagFormats;
  std::set<std::pair<cfg::CsigTagFormat, cfg::CsigSignal>> profiles;
  for (const auto& profile : *config.profiles()) {
    const auto& tag = *profile.tag();
    const auto& measurement = *profile.measurement();
    const auto format = *tag.format();
    const auto signal = *measurement.signal();
    if (format != cfg::CsigTagFormat::COMPACT &&
        format != cfg::CsigTagFormat::WIDE) {
      throw FbossError("Invalid CSIG tag format");
    }
    switch (signal) {
      case cfg::CsigSignal::AVAILABLE_BANDWIDTH:
      case cfg::CsigSignal::AVAILABLE_BANDWIDTH_CAPACITY_PERCENTAGE:
      case cfg::CsigSignal::DELAY_NSEC:
      case cfg::CsigSignal::NORMALIZED_QUEUE_DEPTH:
        break;
      default:
        throw FbossError("Invalid CSIG signal");
    }
    const auto etherType = *tag.etherType();
    if (etherType < 0x0600 || etherType > 0xffff) {
      throw FbossError("CSIG EtherType must be 1536-65535, got ", etherType);
    }
    auto [ether, inserted] = etherTypes.emplace(format, etherType);
    if (!inserted && ether->second != etherType) {
      throw FbossError(
          "CSIG profiles for one tag format must share an EtherType");
    }
    auto [tagFormat, newEtherType] = tagFormats.emplace(etherType, format);
    if (!newEtherType && tagFormat->second != format) {
      throw FbossError(
          "COMPACT and WIDE CSIG tags must use different EtherTypes");
    }
    if (!profiles.emplace(format, signal).second) {
      throw FbossError("Duplicate CSIG tag format and signal");
    }
    const bool bandwidth = signal == cfg::CsigSignal::AVAILABLE_BANDWIDTH ||
        signal == cfg::CsigSignal::AVAILABLE_BANDWIDTH_CAPACITY_PERCENTAGE;
    if (auto interval = measurement.bandwidthMeasurement()) {
      if (!bandwidth) {
        throw FbossError(
            "CSIG bandwidth measurement requires a bandwidth signal");
      }
      if (*interval->intervalUsec() <= 0) {
        throw FbossError("CSIG bandwidth interval must be positive");
      }
    }
    const auto& quantization = *measurement.quantization();
    if (format == cfg::CsigTagFormat::COMPACT) {
      if (quantization.getType() != cfg::CsigQuantization::Type::bands) {
        throw FbossError(
            "COMPACT CSIG tags require explicit quantization bands");
      }
      const auto& bands = quantization.bands().value();
      if (bands.empty() || bands.size() > 32) {
        throw FbossError("COMPACT CSIG tags require 1-32 quantization bands");
      }
      std::set<int32_t> ids;
      std::vector<std::pair<int64_t, int64_t>> ranges;
      for (const auto& band : bands) {
        if (*band.id() < 0 || *band.id() > 0xffff ||
            !ids.insert(*band.id()).second) {
          throw FbossError("CSIG band IDs must be unique and in 0-65535");
        }
        const auto min = *band.range()->min();
        const auto max = *band.range()->max();
        if (min < 0 || max < min) {
          throw FbossError(
              "CSIG band ranges must be nonnegative with min <= max");
        }
        ranges.emplace_back(min, max);
      }
      std::sort(ranges.begin(), ranges.end());
      for (size_t i = 1; i < ranges.size(); ++i) {
        if (ranges[i].first <= ranges[i - 1].second) {
          throw FbossError("CSIG quantization bands must not overlap");
        }
      }
    } else {
      if (quantization.getType() != cfg::CsigQuantization::Type::uniform) {
        throw FbossError("WIDE CSIG tags require uniform quantization");
      }
      const auto& uniform = quantization.uniform().value();
      if (*uniform.bandCount() < 1 || *uniform.bandCount() > 1048576) {
        throw FbossError("WIDE CSIG tags require 1-1048576 quantization bands");
      }
      const auto base = *uniform.base();
      const auto step = *uniform.step();
      if ((base != 0 && !isPowerOfTwo(base)) ||
          base > std::numeric_limits<uint32_t>::max()) {
        throw FbossError(
            "CSIG uniform base must be zero or a uint32 power of two");
      }
      if (!isPowerOfTwo(step) || step > std::numeric_limits<uint32_t>::max()) {
        throw FbossError(
            "CSIG uniform step must be a positive uint32 power of two");
      }
    }
  }
}

} // namespace facebook::fboss
