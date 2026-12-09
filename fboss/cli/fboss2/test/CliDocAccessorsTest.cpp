// Copyright (c) Meta Platforms, Inc. and affiliates.

#include <gtest/gtest.h>

#include <sstream>
#include <vector>

#include "fboss/cli/fboss2/CliTags.h"
#include "fboss/cli/fboss2/CmdHandler.h"
#include "fboss/cli/fboss2/commands/clear/CmdClearArp.h"
#include "fboss/cli/fboss2/commands/show/arp/CmdShowArp.h"

namespace facebook::fboss {

namespace {

struct FakeTaggedTraits : public ReadCommandTraits {
  using Tags = CliTags<CliTag::Phy, CliTag::System>;
};

struct FakeTaggedCmd {
  using Traits = FakeTaggedTraits;
};

struct FakeUntaggedCmd {
  using Traits = ReadCommandTraits;
};

struct FakeExemptTraits : public ReadCommandTraits, public CliTagsExempt {};
struct FakeExemptCmd {
  using Traits = FakeExemptTraits;
};

struct FakeWriteCmd {
  using Traits = WriteCommandTraits;
};

static_assert(cliTagName(CliTag::Forwarding) == "forwarding");
static_assert(cliTagName(CliTag::Phy) == "phy");
static_assert(cliTagName(CliTag::Bgp) == "bgp");
static_assert(cliTagName(CliTag::Platform) == "platform");
static_assert(cliTagName(CliTag::System) == "system");
static_assert(cliTagName(CliTag::Openr) == "openr");

} // namespace

TEST(CliDocAccessorsTest, documentedCommandExposesDocs) {
  const CommandRunner& runner = commandHandler<CmdShowArp>;
  ASSERT_NE(runner.docs.description, nullptr);
  EXPECT_EQ(runner.docs.description(), CmdShowArpTraits::description());

  ASSERT_NE(runner.docs.renderSample, nullptr);
  std::stringstream rendered;
  runner.docs.renderSample(rendered);
  std::stringstream expected;
  CmdShowArp().printOutput(CmdShowArp::sampleModel(), expected);
  EXPECT_EQ(rendered.str(), expected.str());
}

TEST(CliDocAccessorsTest, writeCommandHasNoDocs) {
  const CommandRunner& runner = commandHandler<CmdClearArp>;
  EXPECT_EQ(runner.docs.description, nullptr);
  EXPECT_EQ(runner.docs.renderSample, nullptr);
}

TEST(CliDocAccessorsTest, tagsDetected) {
  static_assert(kHasCliTags<FakeTaggedCmd>);
  static_assert(!kHasCliTags<FakeUntaggedCmd>);
  const std::vector<CliTag> expected = {CliTag::Phy, CliTag::System};
  EXPECT_EQ(
      std::vector<CliTag>(
          FakeTaggedTraits::Tags::values.begin(),
          FakeTaggedTraits::Tags::values.end()),
      expected);
}

TEST(CliDocAccessorsTest, exemptAndWriteCommandsNeedNoTags) {
  static_assert(kSatisfiesCliTagRule<FakeTaggedCmd>);
  static_assert(kSatisfiesCliTagRule<FakeExemptCmd>);
  static_assert(kSatisfiesCliTagRule<FakeWriteCmd>);
  static_assert(!kSatisfiesCliTagRule<FakeUntaggedCmd>);
}

} // namespace facebook::fboss
