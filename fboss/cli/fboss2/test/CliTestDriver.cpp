// Copyright (c) Meta Platforms, Inc. and affiliates.
// All rights reserved.
//
// This source code is licensed under the BSD-style license found in the
// LICENSE file in the root directory of this source tree. An additional grant
// of patent rights can be found in the PATENTS file in the same directory.

#include "fboss/cli/fboss2/test/CliTestDriver.h"

#include <CLI/App.hpp>
#include <CLI/CLI.hpp>
#include <CLI/Error.hpp>
#include <folly/ScopeGuard.h>
#include <algorithm>
#include <exception>
#include <iostream>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "fboss/cli/fboss2/CmdArgsLists.h"
#include "fboss/cli/fboss2/CmdGlobalOptions.h"
#include "fboss/cli/fboss2/CmdLocalOptions.h"
#include "fboss/cli/fboss2/utils/CmdInitUtils.h"
#include "fboss/cli/fboss2/utils/CommandExit.h"

namespace facebook::fboss {

namespace {

void resetParsedOptions() {
  // CLI11 add_option() appends to the vector it's bound to rather than
  // replacing it. CmdArgsLists is a process-wide singleton, so without this
  // reset args from a previous call would bleed into the current parse and
  // typically cause nonsensical positional arg values.
  CmdArgsLists::getInstance()->clear();

  // CmdGlobalOptions and CmdLocalOptions are also process-wide singletons
  // and CLI11 leaves bound variables untouched when the option isn't passed,
  // so a --filter / --aggregate or a per-command option (e.g. show route
  // --clientID) from a previous call would apply to every later command.
  std::string emptyOption;
  CmdGlobalOptions::getInstance()->setFilterInput(emptyOption);
  CmdGlobalOptions::getInstance()->setAggregateInput(emptyOption);
  CmdLocalOptions::getInstance()->clear();
}

int parseAndRun(CLI::App& app, std::vector<std::string> argv) {
  std::vector<char*> argvPtrs;
  argvPtrs.reserve(argv.size());
  for (auto& arg : argv) {
    argvPtrs.push_back(arg.data());
  }
  try {
    app.parse(static_cast<int>(argvPtrs.size()), argvPtrs.data());
  } catch (const CLI::ParseError& e) {
    return app.exit(e);
  } catch (const std::exception& e) {
    // CmdHandler::run() leaves printing to the caller once
    // setCommandExitThrows() is on; print what the binary would have.
    std::cerr << e.what() << std::endl;
    return 1;
  }
  return 0;
}

} // namespace

CliResult runCliInProcess(const std::vector<std::string>& args) {
  resetParsedOptions();

  CLI::App app{"FBOSS CLI"};
  utils::initApp(app);

  std::vector<std::string> argv{"fboss2"};
  // A test's commands must not add rows to the production usage table.
  const bool setsLogUsage = std::ranges::any_of(
      args, [](const auto& arg) { return arg.starts_with("--log-usage"); });
  if (!setsLogUsage) {
    argv.insert(argv.end(), {"--log-usage", "none"});
  }
  argv.insert(argv.end(), args.begin(), args.end());

  // Turns a legacy utils::commandExit() into an exception instead of ending
  // the test process.
  const bool exitThrew = utils::setCommandExitThrows(true);
  std::stringstream capturedStdout;
  std::stringstream capturedStderr;
  std::streambuf* oldStdout = std::cout.rdbuf(capturedStdout.rdbuf());
  std::streambuf* oldStderr = std::cerr.rdbuf(capturedStderr.rdbuf());
  SCOPE_EXIT {
    std::cout.rdbuf(oldStdout);
    std::cerr.rdbuf(oldStderr);
    utils::setCommandExitThrows(exitThrew);
  };

  const int exitCode = parseAndRun(app, std::move(argv));
  return CliResult{exitCode, capturedStdout.str(), capturedStderr.str()};
}

CliResult runCli(
    const std::vector<std::string>& args,
    CliOutputFormat fmt,
    const std::vector<std::string>& hosts) {
  std::vector<std::string> fullArgs;
  for (const auto& host : hosts) {
    fullArgs.insert(fullArgs.end(), {"--host", host});
  }
  fullArgs.insert(
      fullArgs.end(),
      {
          "--fmt",
          fmt == CliOutputFormat::kJson ? "json" : "tabular",
#ifndef IS_OSS
          "--ssl-policy",
          "plaintext",
#endif
      });
  fullArgs.insert(fullArgs.end(), args.begin(), args.end());
  return runCliInProcess(fullArgs);
}

} // namespace facebook::fboss
