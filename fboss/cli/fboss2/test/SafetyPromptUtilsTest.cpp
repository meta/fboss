// Copyright (c) Meta Platforms, Inc. and affiliates.
// All rights reserved.
//
// This source code is licensed under the BSD-style license found in the
// LICENSE file in the root directory of this source tree. An additional grant
// of patent rights can be found in the PATENTS file in the same directory.

#include <gtest/gtest.h>

#include <CLI/App.hpp>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>

#include "fboss/cli/fboss2/CmdLocalOptions.h"
#include "fboss/cli/fboss2/utils/SafetyPromptUtils.h"

namespace facebook::fboss::utils {
namespace {

const std::string kCommandName = "set_test_state";
const std::string kYesFlag = "-y,--yes";
const std::string kWarning = "WARNING: test warning\n";
const std::string kTarget = "DISABLE port(s) [eth1/1/1] on test.host";

class SafetyPromptTest : public ::testing::Test {
 protected:
  void SetUp() override {
    previousOptions_ = CmdLocalOptions::exchangeInvocationOverride(options_);
  }

  void TearDown() override {
    CmdLocalOptions::exchangeInvocationOverride(previousOptions_);
  }

  void confirm(const std::string& input, bool isInteractive = true) {
    std::istringstream in(input);
    requireConfirmation(
        kCommandName, kYesFlag, kWarning, kTarget, in, out_, isInteractive);
  }

  std::shared_ptr<CmdLocalOptions> options_ =
      std::make_shared<CmdLocalOptions>();
  std::shared_ptr<CmdLocalOptions> previousOptions_;
  std::ostringstream out_;
};

TEST_F(SafetyPromptTest, yesProceeds) {
  EXPECT_NO_THROW(confirm("yes\n"));
}

TEST_F(SafetyPromptTest, upperCaseYesProceeds) {
  EXPECT_NO_THROW(confirm("YES\n"));
}

TEST_F(SafetyPromptTest, mixedCaseYesProceeds) {
  EXPECT_NO_THROW(confirm("Yes\n"));
  EXPECT_NO_THROW(confirm("yEs\n"));
}

TEST_F(SafetyPromptTest, whitespaceAroundYesIsIgnored) {
  EXPECT_NO_THROW(confirm("  yes \t\n"));
}

TEST_F(SafetyPromptTest, emptyLineAborts) {
  EXPECT_THROW(confirm("\n"), std::invalid_argument);
}

TEST_F(SafetyPromptTest, eofAborts) {
  EXPECT_THROW(confirm(""), std::invalid_argument);
}

TEST_F(SafetyPromptTest, otherTextAborts) {
  for (const auto& input :
       {"y\n", "no\n", "yess\n", "yes please\n", "y es\n"}) {
    SCOPED_TRACE(input);
    EXPECT_THROW(confirm(input), std::invalid_argument);
  }
}

TEST_F(SafetyPromptTest, onlyFirstLineCounts) {
  EXPECT_THROW(confirm("no\nyes\n"), std::invalid_argument);
}

TEST_F(SafetyPromptTest, promptShowsWarningAndTarget) {
  confirm("yes\n");
  EXPECT_EQ(
      out_.str(),
      kWarning + "\nProceed for: " + kTarget +
          "\nType 'yes' to continue, anything else aborts: ");
}

TEST_F(SafetyPromptTest, notTtyRefusesWithoutPrompting) {
  EXPECT_THROW(
      confirm("yes\n", /*isInteractive=*/false), std::invalid_argument);
  EXPECT_EQ(out_.str(), "");
}

TEST_F(SafetyPromptTest, yesFlagSkipsPrompt) {
  // Registered the way CmdSubcommands registers a LocalOption flag.
  CLI::App app;
  app.add_flag(kYesFlag, options_->getLocalOptionMap(kCommandName)[kYesFlag]);
  app.parse("-y", false);

  EXPECT_NO_THROW(confirm("", /*isInteractive=*/false));
  EXPECT_EQ(out_.str(), "");
}

} // namespace
} // namespace facebook::fboss::utils
