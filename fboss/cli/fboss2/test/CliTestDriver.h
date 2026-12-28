// Copyright (c) Meta Platforms, Inc. and affiliates.
// All rights reserved.
//
// This source code is licensed under the BSD-style license found in the
// LICENSE file in the root directory of this source tree. An additional grant
// of patent rights can be found in the PATENTS file in the same directory.

#pragma once

#include <string>
#include <vector>

namespace facebook::fboss {

struct CliResult {
  int exitCode{0};
  std::string stdout;
  std::string stderr;
};

/**
 * Run one fboss2 command line in this process, the way the fboss2 binary
 * does: a fresh CLI::App built by utils::initApp() parses `args` (without the
 * program name) and runs the selected command.
 *
 * Usage logging is off (--log-usage none) unless `args` sets --log-usage.
 *
 * std::cout and std::cerr are captured for the duration, so calls must not
 * overlap. Global options other than --filter and --aggregate keep the value
 * a previous call parsed into them; pass every one the command depends on.
 */
CliResult runCliInProcess(const std::vector<std::string>& args);

enum class CliOutputFormat { kTabular, kJson };

/**
 * runCliInProcess() against the servers CmdHandlerTestBase starts: one --host
 * per entry of `hosts` over plaintext Thrift, at the ports the fixture set on
 * CmdGlobalOptions. Hosts must be IP literals, so nothing is resolved through
 * DNS.
 */
CliResult runCli(
    const std::vector<std::string>& args,
    CliOutputFormat fmt = CliOutputFormat::kTabular,
    const std::vector<std::string>& hosts = {"::1"});

} // namespace facebook::fboss
