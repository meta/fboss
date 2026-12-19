// Copyright (c) Meta Platforms, Inc. and affiliates.

#include "fboss/fsdb/benchmarks/FsdbInternalBenchMetrics.h"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <iostream>
#include <map>
// std::regex keeps --bm_regex selection identical to folly::runBenchmarks.
#include <regex> // NOLINT(facebook-hte-BadInclude-regex)
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <variant>

#include <folly/json/dynamic.h>
#include <folly/json/json.h>

#include <fmt/format.h>

namespace facebook::fboss::fsdb::test {

namespace {

std::map<std::string, std::vector<std::string>>& manifest() {
  static std::map<std::string, std::vector<std::string>> registry;
  return registry;
}

// Mirrors folly's makeSelectionRegex: a leading (?i) means icase.
std::regex makeSelectionRegex(std::string_view pattern) {
  auto flags = std::regex::ECMAScript;
  if (pattern.starts_with("(?i)")) {
    pattern.remove_prefix(4);
    flags |= std::regex::icase;
  }
  return std::regex(pattern.begin(), pattern.end(), flags);
}

} // namespace

void registerInternalBenchMetrics(
    const std::string& benchName,
    std::vector<std::string> gatedKeys) {
  manifest()[benchName] = std::move(gatedKeys);
}

std::map<std::string, std::vector<std::string>>
registeredInternalBenchMetrics() {
  return manifest();
}

void clearInternalBenchMetricsForTest() {
  manifest().clear();
}

InternalBenchMetrics collectInternalBenchMetrics(
    const std::vector<folly::detail::BenchmarkResult>& results,
    const std::string& bmRegex,
    const std::string& bmFileRegex) {
  InternalBenchMetrics out;

  // @lint-ignore CLANGTIDY facebook-hte-StdRegexIsAwful
  std::regex selector;
  try {
    // @lint-ignore CLANGTIDY facebook-hte-StdRegexIsAwful
    selector = makeSelectionRegex(bmRegex);
  } catch (const std::regex_error& ex) {
    out.errors.push_back(
        fmt::format("invalid bm_regex '{}': {}", bmRegex, ex.what()));
    return out;
  }

  std::unordered_map<std::string, const folly::detail::BenchmarkResult*> byName;
  std::unordered_map<std::string, size_t> resultCount;
  for (const auto& result : results) {
    byName.emplace(result.name, &result);
    ++resultCount[result.name];
  }

  // The flat object holds one benchmark's counters; when several selected
  // benchmarks ran, their counters are only validated.
  size_t ranCount = 0;
  for (const auto& [benchName, keys] : manifest()) {
    // @lint-ignore CLANGTIDY facebook-hte-StdRegexIsAwful
    if (byName.contains(benchName) && std::regex_search(benchName, selector)) {
      ++ranCount;
    }
  }
  const bool exportMetrics = ranCount <= 1;

  for (const auto& [benchName, keys] : manifest()) {
    // @lint-ignore CLANGTIDY facebook-hte-StdRegexIsAwful
    if (!std::regex_search(benchName, selector)) {
      continue;
    }
    std::unordered_set<std::string_view> seenKeys;
    for (const auto& key : keys) {
      if (!seenKeys.insert(key).second) {
        out.errors.push_back(
            fmt::format("benchmark {} lists counter {} twice", benchName, key));
      }
    }
    if (auto countIt = resultCount.find(benchName);
        countIt != resultCount.end() && countIt->second > 1) {
      out.errors.push_back(
          fmt::format(
              "benchmark {} produced {} results", benchName, countIt->second));
      continue;
    }
    auto resultIt = byName.find(benchName);
    if (resultIt == byName.end()) {
      if (!bmFileRegex.empty()) {
        std::cerr << fmt::format(
            "warning: benchmark {} produced no result; not required because "
            "bm_file_regex is set\n",
            benchName);
        continue;
      }
      out.errors.push_back(
          fmt::format(
              "benchmark {} was selected but produced no result", benchName));
      continue;
    }
    const auto& counters = resultIt->second->counters;
    for (const auto& key : keys) {
      auto counterIt = counters.find(key);
      if (counterIt == counters.end()) {
        out.errors.push_back(
            fmt::format("benchmark {} is missing counter {}", benchName, key));
        continue;
      }
      const auto& value = counterIt->second.value;
      if (const auto* d = std::get_if<double>(&value);
          d != nullptr && !std::isfinite(*d)) {
        out.errors.push_back(
            fmt::format(
                "benchmark {} counter {} is not finite: {}",
                benchName,
                key,
                *d));
        continue;
      }
      if (!exportMetrics) {
        continue;
      }
      if (const auto* i = std::get_if<int64_t>(&value)) {
        out.metrics[key] = *i;
      } else {
        out.metrics[key] = std::get<double>(value);
      }
    }
  }
  if (!exportMetrics) {
    std::cerr << fmt::format(
        "note: {} internal benchmarks ran; their gated counters are checked "
        "but exported only when one runs\n",
        ranCount);
  }
  return out;
}

ParsedBenchResults parseBenchResultsVerboseJson(const std::string& json) {
  ParsedBenchResults out;
  try {
    auto root = folly::parseJson(json);
    if (!root.isArray()) {
      out.errors.emplace_back("benchmark results JSON is not an array");
      return out;
    }
    for (const auto& row : root) {
      if (!row.isArray() || (row.size() != 3 && row.size() != 4)) {
        out.errors.emplace_back(
            "benchmark results row is not [file, name, ns]");
        continue;
      }
      folly::detail::BenchmarkResult result{
          row[0].asString(), row[1].asString(), row[2].asDouble(), {}};
      if (row.size() == 4) {
        for (const auto& [key, info] : row[3].items()) {
          const auto& value = info["value"];
          auto type =
              static_cast<folly::UserMetric::Type>(info["type"].asInt());
          if (value.isInt()) {
            result.counters[key.asString()] =
                folly::UserMetric(value.asInt(), type);
          } else {
            result.counters[key.asString()] =
                folly::UserMetric(value.asDouble(), type);
          }
        }
      }
      out.results.push_back(std::move(result));
    }
  } catch (const std::exception& ex) {
    out.errors.push_back(
        fmt::format("cannot parse benchmark results JSON: {}", ex.what()));
  }
  return out;
}

} // namespace facebook::fboss::fsdb::test
