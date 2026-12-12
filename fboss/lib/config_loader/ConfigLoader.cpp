/*
 *  Copyright (c) Meta Platforms, Inc. and affiliates.
 *  All rights reserved.
 *
 *  This source code is licensed under the BSD-style license found in the
 *  LICENSE file in the root directory of this source tree. An additional grant
 *  of patent rights can be found in the PATENTS file in the same directory.
 */

#include "fboss/lib/config_loader/ConfigLoader.h"
#include "fboss/configs/platforms/generic/forwarding_stack/utils/ThriftConfigUtils.h"

#include <array>
#include <cerrno>
#include <cstdint>
#include <iostream>
#include <system_error>

#include <folly/FileUtil.h>
#include <folly/String.h>
#include <folly/ssl/OpenSSLHash.h>

namespace facebook::fboss::config {

std::filesystem::path ConfigLoader::resolveConfig(
    const std::filesystem::path& path) {
  std::error_code error;
  auto resolved = std::filesystem::canonical(path, error);
  if (error) {
    throw ConfigFileReadError(error, "Resolving " + path.string());
  }
  return resolved;
}

std::string ConfigLoader::readConfig(const std::filesystem::path& path) {
  std::string contents;
  if (!folly::readFile(path, contents)) {
    throw ConfigFileReadError(
        errno, std::generic_category(), "Reading " + path.string());
  }
  return contents;
}

LoadedConfigFile ConfigLoader::describeFile(
    const std::filesystem::path& path,
    std::string_view contents) {
  std::array<uint8_t, 32> digest{};
  folly::ssl::OpenSSLHash::sha256(
      folly::MutableByteRange(digest.data(), digest.size()),
      folly::ByteRange(folly::StringPiece(contents)));
  LoadedConfigFile file;
  file.path() = path.string();
  file.fingerprint() =
      folly::hexlify(folly::ByteRange(digest.data(), digest.size()));

  auto sidecar = path;
  sidecar += ".provenance";
  try {
    file.provenance() =
        configgen::parseStrictSimpleJson<ConfigProvenance>(readConfig(sidecar));
  } catch (const ConfigFileReadError& error) {
    if (error.code() != std::errc::no_such_file_or_directory) {
      std::cerr << "Ignoring unreadable config provenance sidecar: "
                << error.what() << '\n';
    }
  } catch (const std::exception&) {
    // A parse error can contain sidecar contents. Log only the path.
    std::cerr << "Ignoring malformed config provenance sidecar "
              << sidecar.string() << '\n';
  }
  return file;
}

} // namespace facebook::fboss::config
