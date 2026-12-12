/*
 *  Copyright (c) Meta Platforms, Inc. and affiliates.
 *  All rights reserved.
 *
 *  This source code is licensed under the BSD-style license found in the
 *  LICENSE file in the root directory of this source tree. An additional grant
 *  of patent rights can be found in the PATENTS file in the same directory.
 */
#pragma once

#include <exception>
#include <filesystem>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>

#include <thrift/lib/cpp2/protocol/Serializer.h>

#include "fboss/agent/FbossError.h"
#include "fboss/lib/config_loader/if/gen-cpp2/config_control_types.h"

namespace facebook::fboss::config {

class ConfigFileReadError : public std::system_error {
 public:
  using std::system_error::system_error;
};

class ConfigLoader {
 public:
  template <typename T>
  struct Candidate {
    T config;
    LoadedConfigFile file;
    std::string contents;
  };

  template <typename T>
  static Candidate<T> load(const std::filesystem::path& path) {
    return load<T>(path, [](std::string_view contents) {
      return apache::thrift::SimpleJSONSerializer::deserialize<T>(contents);
    });
  }

  // The caller's parser validates its selected format using the original bytes.
  template <typename T, typename Parser>
  static Candidate<T> load(const std::filesystem::path& path, Parser&& parser) {
    // Pin the publication for both the config and provenance reads.
    const auto resolved = resolveConfig(path);
    auto contents = readConfig(resolved);
    return {
        parse(resolved, contents, std::forward<Parser>(parser)),
        describeFile(resolved, contents),
        std::move(contents)};
  }

  // Describe bytes already read by a native loader from the resolved path.
  // Unreadable or malformed provenance is logged and omitted.
  static LoadedConfigFile describeFile(
      const std::filesystem::path& path,
      std::string_view contents);

 private:
  template <typename Parser>
  static auto parse(
      const std::filesystem::path& path,
      std::string_view contents,
      Parser&& parser) {
    try {
      return std::forward<Parser>(parser)(contents);
    } catch (const std::exception& error) {
      throw FbossError("Invalid config ", path.string(), ": ", error.what());
    }
  }

  static std::filesystem::path resolveConfig(const std::filesystem::path& path);
  static std::string readConfig(const std::filesystem::path& path);
};

} // namespace facebook::fboss::config
