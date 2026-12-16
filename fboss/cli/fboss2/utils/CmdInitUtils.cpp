// (c) Meta Platforms, Inc. and affiliates. Confidential and proprietary.

#include "fboss/cli/fboss2/utils/CmdInitUtils.h"

#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

#include "fboss/cli/fboss2/CmdCompletion.h"
#include "fboss/cli/fboss2/CmdGlobalOptions.h"
#include "fboss/cli/fboss2/CmdList.h"
#include "fboss/cli/fboss2/CmdSubcommands.h"

namespace facebook::fboss::utils {

RegisteredCommands registeredCommands(bool readOnly) {
  if (readOnly) {
    return {
        filterReadCommands(kCommandTree()),
        filterReadCommands(kAdditionalCommandTree()),
        filterReadCommands(kSpecialCommands())};
  }
  return {kCommandTree(), kAdditionalCommandTree(), kSpecialCommands()};
}

void initApp(CLI::App& app, bool readOnly) {
  app.require_subcommand();

  /*
   * initialize available global options for CLI
   */
  CmdGlobalOptions::getInstance()->init(app);

  /*
   * initialize/build CLI command token trees
   *
   * NOTE: kCommandTree/kAdditionalCommandTree/kSpecialCommands will be linked
   * from elsewhere to make `CmdSubcommands` an independent lib.
   */
  if (readOnly) {
    const auto cmds = registeredCommands(readOnly);
    CmdSubcommands::getInstance()->init(
        app,
        cmds.cmdTree,
        cmds.additionalCmdTree,
        cmds.specialCmds,
        VerbRegistration::kOnlyUsed);
    return;
  }
  CmdSubcommands::getInstance()->init(
      app, kCommandTree(), kAdditionalCommandTree(), kSpecialCommands());
}

// Hidden `fboss2 __completion <word>...` entry point used by the shell
// completion scripts (fboss/oss/scripts/fboss2_completion.bash and
// facebook/fboss2_tab_complete.sh): the words are the command line typed so
// far, the last one being the word under the cursor. Prints the candidate
// completions one per line and exits. The shell asks the binary itself, so
// completion never goes stale as commands are added.
void postAppInit(int argc, char* argv[], CLI::App& app) {
  if (argc >= 2 && std::string(argv[1]) == "__completion") {
    std::vector<std::string> words;
    for (int i = 2; i < argc; ++i) {
      words.emplace_back(argv[i]);
    }
    if (words.empty()) {
      words.emplace_back();
    }
    for (const auto& candidate :
         completeCommandLine(app, *CmdSubcommands::getInstance(), words)) {
      std::cout << candidate << "\n";
    }
    // Single-threaded here: nothing has been parsed yet and no client or
    // thread has been started, so exiting is safe.
    std::exit(0); // NOLINT(concurrency-mt-unsafe)
  }
}

} // namespace facebook::fboss::utils
