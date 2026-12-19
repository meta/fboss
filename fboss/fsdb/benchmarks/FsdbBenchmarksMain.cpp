// (c) Meta Platforms, Inc. and affiliates. Confidential and proprietary.

#include <folly/Benchmark.h>
#include <folly/FileUtil.h>
#include <folly/ScopeGuard.h>
#include <folly/init/Init.h>
#include <folly/json/dynamic.h>
#include <folly/json/json.h>
#include <folly/logging/Init.h>
#include <folly/portability/GFlags.h>
#include <gflags/gflags.h>
#include <gtest/gtest.h>

#include <sys/resource.h>
#include <unistd.h>

#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <filesystem>
#include <iostream>
#include <string>
#include <system_error>

#include "fboss/fsdb/benchmarks/FsdbInternalBenchMetrics.h"

FOLLY_GFLAGS_DECLARE_bool(bm_list);
FOLLY_GFLAGS_DECLARE_string(bm_regex);
FOLLY_GFLAGS_DECLARE_string(bm_file_regex);
FOLLY_GFLAGS_DECLARE_string(bm_json_verbose);

FOLLY_INIT_LOGGING_CONFIG("fboss=DBG3; default:async=true");

inline bool listBenchmarks(int* argc, char** argv) {
  for (int i = 0; i < *argc; i++) {
    if (strcmp(argv[i], "--bm_list") == 0) {
      return true;
    }
  }
  return false;
}

inline int64_t timevalToUsec(const timeval& tv) {
  const int64_t kUsecPerSecond = 1000000;

  return (int64_t(tv.tv_sec) * kUsecPerSecond) + tv.tv_usec;
}

namespace {

// Creates an empty file for folly's --bm_json_verbose output. Returns an empty
// path on failure.
std::string makeTempResultsPath() {
  std::error_code ec;
  auto dir = std::filesystem::temp_directory_path(ec);
  if (ec) {
    return "";
  }
  auto path = (dir / "fsdb_bench_results_XXXXXX").string();
  int fd = mkstemp(path.data());
  if (fd < 0) {
    return "";
  }
  close(fd);
  return path;
}

} // namespace

int main(int argc, char* argv[]) {
  struct rusage startUsage, endUsage;

  getrusage(RUSAGE_SELF, &startUsage);

  if (gflags::SetCommandLineOptionWithMode(
          "bm_mode", "best-of", gflags::SET_FLAG_IF_DEFAULT)
          .empty()) {
    std::cerr << "cannot set --bm_mode to best-of" << std::endl;
    return 1;
  }
  FLAGS_bm_max_iters = 2;

  if (!listBenchmarks(&argc, argv)) {
    testing::InitGoogleTest(&argc, argv);
  }

  folly::Init init(&argc, &argv, false);

  // folly::runBenchmarks() writes the results, counters included, to the
  // --bm_json_verbose file. Point it at a fresh temporary file so only this
  // run's results are read back; a user-requested path gets a copy.
  const bool listOnly = FLAGS_bm_list;
  const std::string userResultsPath = FLAGS_bm_json_verbose;
  std::string resultsPath;
  if (!listOnly) {
    resultsPath = makeTempResultsPath();
    if (resultsPath.empty()) {
      std::cerr << "cannot create a temporary benchmark results file"
                << std::endl;
      return 1;
    }
    gflags::SetCommandLineOption("bm_json_verbose", resultsPath.c_str());
  }
  SCOPE_EXIT {
    if (!resultsPath.empty()) {
      std::error_code ec;
      std::filesystem::remove(resultsPath, ec);
    }
  };

  try {
    folly::runBenchmarks();
  } catch (const std::exception& ex) {
    std::cerr << "benchmark run failed: " << ex.what() << std::endl;
    return 1;
  }

  getrusage(RUSAGE_SELF, &endUsage);
  auto cpuTime =
      (timevalToUsec(endUsage.ru_stime) - timevalToUsec(startUsage.ru_stime)) +
      (timevalToUsec(endUsage.ru_utime) - timevalToUsec(startUsage.ru_utime));

  folly::dynamic rusageJson = folly::dynamic::object;
  rusageJson["cpu_time_usec"] = cpuTime;
  rusageJson["max_rss"] = endUsage.ru_maxrss;
  std::cout << toPrettyJson(rusageJson) << std::endl;

  if (listOnly) {
    return 0;
  }
  std::string content;
  if (!folly::readFile(resultsPath.c_str(), content)) {
    std::cerr << "cannot read benchmark results file " << resultsPath
              << std::endl;
    return 1;
  }
  auto parsed =
      facebook::fboss::fsdb::test::parseBenchResultsVerboseJson(content);
  if (!parsed.errors.empty()) {
    for (const auto& error : parsed.errors) {
      std::cerr << error << std::endl;
    }
    return 1;
  }
  if (!userResultsPath.empty() &&
      !folly::writeFile(content, userResultsPath.c_str())) {
    std::cerr << "warning: cannot write benchmark results to "
              << userResultsPath << std::endl;
  }
  auto internal = facebook::fboss::fsdb::test::collectInternalBenchMetrics(
      parsed.results, FLAGS_bm_regex, FLAGS_bm_file_regex);
  if (!internal.metrics.empty()) {
    std::cout << toPrettyJson(internal.metrics) << std::endl;
  }
  for (const auto& error : internal.errors) {
    std::cerr << error << std::endl;
  }
  return internal.errors.empty() ? 0 : 1;
}
