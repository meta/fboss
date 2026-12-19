// Copyright (c) Meta Platforms, Inc. and affiliates.

#pragma once

#include <map>
#include <string>
#include <vector>

#include <folly/Benchmark.h>
#include <folly/json/dynamic.h>

namespace facebook::fboss::fsdb::test {

// Registers the counter keys that benchmark `benchName` must export. Safe to
// call during static initialization. A repeated call replaces the keys.
void registerInternalBenchMetrics(
    const std::string& benchName,
    std::vector<std::string> gatedKeys);

// Snapshot of the registered benchmarks and their gated keys.
std::map<std::string, std::vector<std::string>>
registeredInternalBenchMetrics();

struct InternalBenchMetrics {
  // Flat object mapping counter key to int64 or finite double.
  folly::dynamic metrics = folly::dynamic::object;
  std::vector<std::string> errors;
};

// Collects the gated counters of registered benchmarks selected by
// `bmRegex` (std::regex_search on the name; empty selects all; a leading
// `(?i)` selects case-insensitively, as in folly). Reports an error for a
// selected benchmark without a result, a selected benchmark with more than one
// result, a missing key, a non-finite value, a key listed twice, or an invalid
// regex. When more than one selected benchmark has a result, their counters
// are checked but not exported, and a note goes to stderr. A non-empty
// `bmFileRegex` filters by file inside folly, so a benchmark without a result
// is then not an error; it is reported as a warning on stderr. Results of
// unregistered benchmarks are ignored.
InternalBenchMetrics collectInternalBenchMetrics(
    const std::vector<folly::detail::BenchmarkResult>& results,
    const std::string& bmRegex,
    const std::string& bmFileRegex);

struct ParsedBenchResults {
  std::vector<folly::detail::BenchmarkResult> results;
  std::vector<std::string> errors;
};

// Parses the JSON that folly writes for `--bm_json_verbose`: an array of
// `[file, name, timeInNs]` or `[file, name, timeInNs, {counter: {value,
// type}}]`. Keeps int64 and double counter values apart. Malformed input is
// reported in `errors`, never thrown.
ParsedBenchResults parseBenchResultsVerboseJson(const std::string& json);

void clearInternalBenchMetricsForTest();

} // namespace facebook::fboss::fsdb::test
