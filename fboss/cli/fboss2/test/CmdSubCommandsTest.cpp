// Copyright (c) Meta Platforms, Inc. and affiliates.

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <CLI/CLI.hpp>
#include <folly/ScopeGuard.h>
#include <algorithm>

#include "fboss/cli/fboss2/CmdArgsLists.h"
#include "fboss/cli/fboss2/CmdHandler.h"
#include "fboss/cli/fboss2/CmdList.h"
#include "fboss/cli/fboss2/CmdLocalOptions.h"
#include "fboss/cli/fboss2/CmdSubcommands.h"
#include "fboss/cli/fboss2/utils/CLIParserUtils.h"

namespace facebook::fboss {
namespace {

struct FakeReadCmdTraits : public ReadCommandTraits,
                           public CliDocsExempt,
                           public CliTagsExempt {};
struct FakeReadCmd {
  using Traits = FakeReadCmdTraits;
  void run() {}
};

struct FakeWriteCmd {
  using Traits = WriteCommandTraits;
  void run() {}
};

utils::ObjectArgTypeId noArgType() {
  return utils::ObjectArgTypeId::OBJECT_ARG_TYPE_ID_NONE;
}

class CmdSubCommandsTest : public ::testing::Test {
 protected:
  void SetUp() override {
    CmdArgsLists::getInstance()->clear();
    app_ = std::make_unique<CLI::App>("Test CLI");
  }

  void TearDown() override {
    CmdArgsLists::getInstance()->clear();
  }

  std::unique_ptr<CLI::App> app_;
};

TEST_F(CmdSubCommandsTest, InitWithEmptyCommandTrees) {
  CommandTree emptyTree;
  std::vector<Command> emptySpecialCmds;

  // Should not throw when initialized with empty trees
  EXPECT_NO_THROW(
      CmdSubcommands::getInstance()->init(
          *app_, emptyTree, emptyTree, emptySpecialCmds));

  // Verify that supported verbs are registered
  EXPECT_NE(utils::getSubcommandIf(*app_, "show"), nullptr);
  EXPECT_NE(utils::getSubcommandIf(*app_, "clear"), nullptr);
  EXPECT_NE(utils::getSubcommandIf(*app_, "create"), nullptr);
  EXPECT_NE(utils::getSubcommandIf(*app_, "delete"), nullptr);
  EXPECT_NE(utils::getSubcommandIf(*app_, "set"), nullptr);
}

TEST_F(CmdSubCommandsTest, InitWithValidCommandTree) {
  CommandTree cmdTree = {
      RootCommand(
          "show",
          "testObject",
          "Test object help",
          []() {},
          []() { return utils::ObjectArgTypeId::OBJECT_ARG_TYPE_ID_NONE; }),
  };
  CommandTree emptyTree;
  std::vector<Command> emptySpecialCmds;

  EXPECT_NO_THROW(
      CmdSubcommands::getInstance()->init(
          *app_, cmdTree, emptyTree, emptySpecialCmds));

  // Verify that the command was added under the verb
  auto* showCmd = utils::getSubcommandIf(*app_, "show");
  ASSERT_NE(showCmd, nullptr);
  EXPECT_NE(utils::getSubcommandIf(*showCmd, "testObject"), nullptr);
}

TEST_F(CmdSubCommandsTest, InitWithNestedCommands) {
  CommandTree cmdTree = {
      RootCommand(
          "show",
          "parent",
          "Parent command help",
          {Command(
              "child",
              "Child command help",
              []() {},
              []() {
                return utils::ObjectArgTypeId::OBJECT_ARG_TYPE_ID_NONE;
              })}),
  };
  CommandTree emptyTree;
  std::vector<Command> emptySpecialCmds;

  EXPECT_NO_THROW(
      CmdSubcommands::getInstance()->init(
          *app_, cmdTree, emptyTree, emptySpecialCmds));

  // Verify nested command structure
  auto* showCmd = utils::getSubcommandIf(*app_, "show");
  ASSERT_NE(showCmd, nullptr);
  auto* parentCmd = utils::getSubcommandIf(*showCmd, "parent");
  ASSERT_NE(parentCmd, nullptr);
  EXPECT_NE(utils::getSubcommandIf(*parentCmd, "child"), nullptr);
}

TEST_F(CmdSubCommandsTest, ThrowsOnUnsupportedVerb) {
  CommandTree cmdTree = {
      RootCommand(
          "unsupported_verb",
          "testObject",
          "Test object help",
          []() {},
          []() { return utils::ObjectArgTypeId::OBJECT_ARG_TYPE_ID_NONE; }),
  };
  CommandTree emptyTree;
  std::vector<Command> emptySpecialCmds;

  EXPECT_THROW(
      CmdSubcommands::getInstance()->init(
          *app_, cmdTree, emptyTree, emptySpecialCmds),
      std::runtime_error);
}

TEST_F(CmdSubCommandsTest, MergesSubcommandsFromDuplicateCommand) {
  // When the same object name appears in both trees, subcommands from the
  // second tree are merged into the existing command branch. This allows
  // different trees to contribute leaf commands under the same parent
  // (e.g., "delete config" can have OSS and facebook-only subcommands).
  CommandTree cmdTree = {
      RootCommand(
          "delete",
          "config",
          "Delete config objects",
          []() {},
          []() { return utils::ObjectArgTypeId::OBJECT_ARG_TYPE_ID_NONE; },
          {Command(
              "child2",
              "Second child help",
              []() {},
              []() {
                return utils::ObjectArgTypeId::OBJECT_ARG_TYPE_ID_NONE;
              })}),
  };

  CommandTree additionalTree = {
      RootCommand(
          "delete",
          "config",
          "Delete config objects",
          []() {},
          []() { return utils::ObjectArgTypeId::OBJECT_ARG_TYPE_ID_NONE; },
          {Command(
              "child1",
              "First child help",
              []() {},
              []() {
                return utils::ObjectArgTypeId::OBJECT_ARG_TYPE_ID_NONE;
              })}),
  };

  std::vector<Command> emptySpecialCmds;

  EXPECT_NO_THROW(
      CmdSubcommands::getInstance()->init(
          *app_, cmdTree, additionalTree, emptySpecialCmds));

  // Verify both children exist under the merged "config" command
  auto* deleteCmd = utils::getSubcommandIf(*app_, "delete");
  ASSERT_NE(deleteCmd, nullptr);
  auto* configCmd = utils::getSubcommandIf(*deleteCmd, "config");
  ASSERT_NE(configCmd, nullptr);
  EXPECT_NE(utils::getSubcommandIf(*configCmd, "child1"), nullptr);
  EXPECT_NE(utils::getSubcommandIf(*configCmd, "child2"), nullptr);

  const auto help = configCmd->help();
  ASSERT_NE(help.find("child1"), std::string::npos);
  ASSERT_NE(help.find("child2"), std::string::npos);
  EXPECT_LT(help.find("child1"), help.find("child2"));
}

TEST_F(CmdSubCommandsTest, MergeThrowsOnDuplicateLeafCommand) {
  // When two trees contribute the same leaf command (no children) under a
  // merged parent, it means the exact same path exists in both trees.
  // This is a conflict and must be rejected.
  CommandTree cmdTree = {
      RootCommand(
          "delete",
          "config",
          "Delete config objects",
          []() {},
          []() { return utils::ObjectArgTypeId::OBJECT_ARG_TYPE_ID_NONE; },
          {Command(
              "samechild",
              "First help",
              []() {},
              []() {
                return utils::ObjectArgTypeId::OBJECT_ARG_TYPE_ID_NONE;
              })}),
  };

  CommandTree additionalTree = {
      RootCommand(
          "delete",
          "config",
          "Delete config objects",
          []() {},
          []() { return utils::ObjectArgTypeId::OBJECT_ARG_TYPE_ID_NONE; },
          {Command(
              "samechild",
              "Duplicate help",
              []() {},
              []() {
                return utils::ObjectArgTypeId::OBJECT_ARG_TYPE_ID_NONE;
              })}),
  };

  std::vector<Command> emptySpecialCmds;

  for (bool duplicateRoot : {false, true}) {
    SCOPED_TRACE(duplicateRoot);
    CLI::App app("Test CLI");
    auto baseTree = cmdTree;
    auto extraTree = additionalTree;
    if (duplicateRoot) {
      baseTree.front().subcommands.clear();
      extraTree.front().subcommands.clear();
    }
    const std::string commandName = duplicateRoot ? "config" : "samechild";
    try {
      CmdSubcommands::getInstance()->init(
          app, baseTree, extraTree, emptySpecialCmds);
      FAIL() << "Expected std::runtime_error to be thrown";
    } catch (const std::runtime_error& e) {
      EXPECT_THAT(
          std::string(e.what()),
          ::testing::HasSubstr("Command `" + commandName + "` already exists"));
    }
  }
}

TEST_F(CmdSubCommandsTest, MergesNestedSubcommands) {
  // Verify merging works at deeper nesting levels — two trees contribute
  // different grandchildren under the same parent>child path.
  CommandTree cmdTree = {
      RootCommand(
          "show",
          "parent",
          "Parent help",
          {Command(
              "child",
              "Child help",
              {Command(
                  "grandchild2",
                  "Grandchild2 help",
                  []() {},
                  []() {
                    return utils::ObjectArgTypeId::OBJECT_ARG_TYPE_ID_NONE;
                  })})}),
  };

  CommandTree additionalTree = {
      RootCommand(
          "show",
          "parent",
          "Parent help",
          {Command(
              "child",
              "Child help",
              {Command(
                  "grandchild1",
                  "Grandchild1 help",
                  []() {},
                  []() {
                    return utils::ObjectArgTypeId::OBJECT_ARG_TYPE_ID_NONE;
                  })})}),
  };

  std::vector<Command> emptySpecialCmds;

  EXPECT_NO_THROW(
      CmdSubcommands::getInstance()->init(
          *app_, cmdTree, additionalTree, emptySpecialCmds));

  auto* showCmd = utils::getSubcommandIf(*app_, "show");
  ASSERT_NE(showCmd, nullptr);
  auto* parentCmd = utils::getSubcommandIf(*showCmd, "parent");
  ASSERT_NE(parentCmd, nullptr);
  auto* childCmd = utils::getSubcommandIf(*parentCmd, "child");
  ASSERT_NE(childCmd, nullptr);
  EXPECT_NE(utils::getSubcommandIf(*childCmd, "grandchild1"), nullptr);
  EXPECT_NE(utils::getSubcommandIf(*childCmd, "grandchild2"), nullptr);

  const auto help = childCmd->help();
  ASSERT_NE(help.find("grandchild1"), std::string::npos);
  ASSERT_NE(help.find("grandchild2"), std::string::npos);
  EXPECT_LT(help.find("grandchild1"), help.find("grandchild2"));
}

TEST_F(CmdSubCommandsTest, MergesSubcommandsIntoExecutableParent) {
  auto args = CmdArgsLists::getInstance();
  auto options = CmdLocalOptions::getInstance();
  args->clear();
  options->clear();
  SCOPE_EXIT {
    args->clear();
    options->clear();
  };
  bool parentCalled = false;
  bool childCalled = false;
  const auto ipArgs = [] {
    return utils::ObjectArgTypeId::OBJECT_ARG_TYPE_ID_IP_LIST;
  };
  const CommandTree base = {
      {"show",
       "object",
       "Show object",
       {{"parent",
         "Parent help",
         [&] { parentCalled = true; },
         ipArgs,
         [] { return std::vector<utils::LocalOption>{{"--mode", "Mode"}}; },
         {{"zulu", "Zulu help", [] {}, noArgType}}}}}};
  const CommandTree additional = {
      {"show",
       "object",
       "Show object",
       {{"parent",
         "Parent help",
         {{"alpha", "Alpha help", [&] { childCalled = true; }, ipArgs}}}}}};

  CmdSubcommands::getInstance()->init(*app_, base, additional, {});
  ASSERT_NO_THROW(
      app_->parse("show object parent 192.0.2.1 --mode value alpha 192.0.2.2"));

  EXPECT_FALSE(parentCalled);
  EXPECT_TRUE(childCalled);
  EXPECT_EQ(args->at(0), (std::vector<std::string>{"192.0.2.1"}));
  EXPECT_EQ(args->at(1), (std::vector<std::string>{"192.0.2.2"}));
  EXPECT_EQ(options->getLocalOption("show_object_parent", "--mode"), "value");
}

TEST_F(CmdSubCommandsTest, HandlerlessDuplicateRootChildrenStartAtDepthZero) {
  // Mirrors "config vlan" in CmdListConfig.cpp: an executable root with its
  // own positional arg, plus a handler-less duplicate root whose child reads
  // its arg from data_[0] (ParentCmd = void).
  auto args = CmdArgsLists::getInstance();
  args->clear();
  SCOPE_EXIT {
    args->clear();
  };
  bool rootCalled = false;
  bool defaultCalled = false;
  const ArgRegistrarFn vlanArgs{
      [](CLI::App& cmd, std::vector<std::string>& args) {
        cmd.add_option("vlan_id", args, "VLAN ID");
      }};
  const CommandTree cmdTree = {
      {"config",
       "vlan",
       "Configure VLAN settings",
       [&] { rootCalled = true; },
       vlanArgs},
      {"config",
       "vlan",
       "Configure VLAN settings",
       {{"default",
         "Default VLAN help",
         [&] { defaultCalled = true; },
         vlanArgs}}},
  };

  CmdSubcommands::getInstance()->init(*app_, cmdTree, {}, {});
  ASSERT_NO_THROW(app_->parse("config vlan default 2001"));

  EXPECT_FALSE(rootCalled);
  EXPECT_TRUE(defaultCalled);
  EXPECT_EQ(args->at(0), (std::vector<std::string>{"2001"}));
}

TEST_F(CmdSubCommandsTest, ThrowsOnDuplicateNestedCommand) {
  // Duplicate leaf commands within the same tree are rejected — the exact
  // same path from root to leaf exists twice, which is a conflict.
  CommandTree cmdTree = {
      RootCommand(
          "show",
          "parent",
          "Parent command help",
          {Command(
               "child",
               "First child help",
               []() {},
               []() {
                 return utils::ObjectArgTypeId::OBJECT_ARG_TYPE_ID_NONE;
               }),
           Command(
               "child",
               "Duplicate child help",
               []() {},
               []() {
                 return utils::ObjectArgTypeId::OBJECT_ARG_TYPE_ID_NONE;
               })}),
  };
  CommandTree emptyTree;
  std::vector<Command> emptySpecialCmds;

  try {
    CmdSubcommands::getInstance()->init(
        *app_, cmdTree, emptyTree, emptySpecialCmds);
    FAIL() << "Expected std::runtime_error to be thrown";
  } catch (const std::runtime_error& e) {
    EXPECT_THAT(
        std::string(e.what()),
        ::testing::HasSubstr("Command `child` already exists"));
  }
}

TEST_F(CmdSubCommandsTest, InitWithSpecialCommands) {
  // This test covers lines 285-288 in CmdSubcommands.cpp:init()
  // Special commands are added directly to the root CLI app, bypassing the
  // verb structure (e.g., "show", "clear"). This allows commands like "help"
  // that don't follow the typical "<verb> <object>" pattern.
  //
  // Regular commands: app -> verb -> object (e.g., "fboss2 show port")
  // Special commands: app -> command directly (e.g., "fboss2 help")
  //
  // See kSpecialCommands() in CmdList.cpp for actual special commands.
  CommandTree emptyTree;
  std::vector<Command> specialCmds = {
      Command(
          "special",
          "Special command help",
          []() {},
          []() { return utils::ObjectArgTypeId::OBJECT_ARG_TYPE_ID_NONE; }),
  };

  EXPECT_NO_THROW(
      CmdSubcommands::getInstance()->init(
          *app_, emptyTree, emptyTree, specialCmds));

  // Verify that special command was added directly to app (not under a verb)
  EXPECT_NE(utils::getSubcommandIf(*app_, "special"), nullptr);
}

TEST_F(CmdSubCommandsTest, InitWithMultipleVerbs) {
  CommandTree cmdTree = {
      RootCommand(
          "show",
          "object1",
          "Show object1 help",
          []() {},
          []() { return utils::ObjectArgTypeId::OBJECT_ARG_TYPE_ID_NONE; }),
      RootCommand(
          "clear",
          "object2",
          "Clear object2 help",
          []() {},
          []() { return utils::ObjectArgTypeId::OBJECT_ARG_TYPE_ID_NONE; }),
  };
  CommandTree emptyTree;
  std::vector<Command> emptySpecialCmds;

  EXPECT_NO_THROW(
      CmdSubcommands::getInstance()->init(
          *app_, cmdTree, emptyTree, emptySpecialCmds));

  // Verify commands under different verbs
  auto* showCmd = utils::getSubcommandIf(*app_, "show");
  ASSERT_NE(showCmd, nullptr);
  EXPECT_NE(utils::getSubcommandIf(*showCmd, "object1"), nullptr);

  auto* clearCmd = utils::getSubcommandIf(*app_, "clear");
  ASSERT_NE(clearCmd, nullptr);
  EXPECT_NE(utils::getSubcommandIf(*clearCmd, "object2"), nullptr);
}

TEST_F(CmdSubCommandsTest, RegistersRunningConfigFromSharedCommandTree) {
  CmdSubcommands::getInstance()->init(*app_, kCommandTree(), {}, {});

  auto* showCmd = utils::getSubcommandIf(*app_, "show");
  ASSERT_NE(showCmd, nullptr);
  auto* configCmd = utils::getSubcommandIf(*showCmd, "config");
  ASSERT_NE(configCmd, nullptr);
  auto* runningCmd = utils::getSubcommandIf(*configCmd, "running");
  ASSERT_NE(runningCmd, nullptr);

  for (const auto* daemon : {"agent", "bgp"}) {
    SCOPED_TRACE(daemon);
    EXPECT_NE(utils::getSubcommandIf(*runningCmd, daemon), nullptr);
  }
}

TEST_F(CmdSubCommandsTest, RegistersBgpConfigFromRealCommandTree) {
  auto tree = mergeCommandTrees({kCommandTree(), kAdditionalCommandTree()});
  auto bgp = std::find_if(tree.begin(), tree.end(), [](const auto& cmd) {
    return cmd.verb == "show" && cmd.name == "bgp";
  });
  ASSERT_NE(bgp, tree.end());
  auto config = std::find_if(
      bgp->subcommands.begin(), bgp->subcommands.end(), [](const auto& cmd) {
        return cmd.name == "config";
      });
  ASSERT_NE(config, bgp->subcommands.end());
  ASSERT_TRUE(config->commandHandler.has_value());
  bool called = false;
  config->commandHandler = [&called]() { called = true; };

  CmdSubcommands::getInstance()->init(*app_, tree, {}, {});

  auto* showCmd = utils::getSubcommandIf(*app_, "show");
  ASSERT_NE(showCmd, nullptr);
  auto* bgpCmd = utils::getSubcommandIf(*showCmd, "bgp");
  ASSERT_NE(bgpCmd, nullptr);
  auto* configCmd = utils::getSubcommandIf(*bgpCmd, "config");
  ASSERT_NE(configCmd, nullptr);
  EXPECT_EQ(utils::getSubcommandIf(*configCmd, "running"), nullptr);

  auto* rawCmd = utils::getSubcommandIf(*configCmd, "raw");
#ifdef IS_OSS
  EXPECT_EQ(rawCmd, nullptr);
#else
  ASSERT_NE(rawCmd, nullptr);
#endif

  EXPECT_NO_THROW(app_->parse("show bgp config"));
  EXPECT_TRUE(called);
  EXPECT_THROW(app_->parse("show bgp config running"), CLI::ExtrasError);
}

TEST_F(CmdSubCommandsTest, ParsesShowInterfaceIpv6Ndp) {
  auto tree = kCommandTree();
  auto findChild = [](std::vector<Command>& cmds, const std::string& name) {
    auto it = std::find_if(cmds.begin(), cmds.end(), [&](const auto& cmd) {
      return cmd.name == name;
    });
    return it == cmds.end() ? nullptr : &*it;
  };
  auto intf = std::find_if(tree.begin(), tree.end(), [](const auto& cmd) {
    return cmd.verb == "show" && cmd.name == "interface";
  });
  ASSERT_NE(intf, tree.end());
  auto* ipv6 = findChild(intf->subcommands, "ipv6");
  ASSERT_NE(ipv6, nullptr);
  auto* ndp = findChild(ipv6->subcommands, "ndp");
  ASSERT_NE(ndp, nullptr);
  bool called = false;
  ndp->commandHandler = [&called]() { called = true; };

  CmdSubcommands::getInstance()->init(*app_, tree, {}, {});

  EXPECT_NO_THROW(app_->parse("show interface eth1/1/1 eth1/2/1 ipv6 ndp"));
  EXPECT_TRUE(called);
  EXPECT_EQ(CmdArgsLists::getInstance()->getArgStr(), "eth1/1/1,eth1/2/1");
}

TEST_F(CmdSubCommandsTest, ValidatesFsdbPathDuringParsing) {
  CommandTree cmdTree = {RootCommand(
      "show",
      "fsdb",
      "Show FSDB information",
      {Command(
          "state",
          "Show FSDB operational state",
          []() {},
          []() {
            return utils::ObjectArgTypeId::OBJECT_ARG_TYPE_FSDB_PATH;
          })})};
  CommandTree emptyTree;
  std::vector<Command> emptySpecialCmds;

  auto parse = [&](std::vector<std::string> args) {
    CmdArgsLists::getInstance()->clear();
    app_ = std::make_unique<CLI::App>("Test CLI");
    CmdSubcommands::getInstance()->init(
        *app_, cmdTree, emptyTree, emptySpecialCmds);

    std::vector<char*> argv;
    argv.reserve(args.size());
    for (auto& arg : args) {
      argv.push_back(arg.data());
    }
    app_->parse(static_cast<int>(argv.size()), argv.data());
  };

  EXPECT_THROW(parse({"fboss2", "show", "fsdb", "state"}), CLI::RequiredError);
  EXPECT_THROW(
      parse({"fboss2", "show", "fsdb", "state", "/"}), CLI::ValidationError);
  EXPECT_THROW(
      parse({"fboss2", "show", "fsdb", "state", "///"}), CLI::ValidationError);
  EXPECT_THROW(
      parse({"fboss2", "show", "fsdb", "state", "agent"}),
      CLI::ValidationError);
  EXPECT_NO_THROW(parse({"fboss2", "show", "fsdb", "state", "/agent"}));
}

TEST_F(CmdSubCommandsTest, RegistersLocalOptionsFromRealCommandTree) {
  /*
   * Local options only reach CLI11 if their command-tree entry supplies a
   * localOptionsHandler callback. Declaring them in the traits struct alone
   * leaves the flag unparseable at the CLI, which per-command tests don't catch
   * because those set the value directly on CmdLocalOptions. Guard shared and
   * build-specific local options.
   */
  std::vector<Command> emptySpecialCmds;

  CmdSubcommands::getInstance()->init(
      *app_, kCommandTree(), kAdditionalCommandTree(), emptySpecialCmds);

  auto* showCmd = utils::getSubcommandIf(*app_, "show");
  ASSERT_NE(showCmd, nullptr);
  auto* bgpCmd = utils::getSubcommandIf(*showCmd, "bgp");
  ASSERT_NE(bgpCmd, nullptr);
  auto* summaryCmd = utils::getSubcommandIf(*bgpCmd, "summary");
  ASSERT_NE(summaryCmd, nullptr);
  EXPECT_NE(summaryCmd->get_option_no_throw("--sort-by"), nullptr);

  for (const auto* name : {"neighbors", "table"}) {
    SCOPED_TRACE(name);
    auto* cmd = utils::getSubcommandIf(*bgpCmd, name);
    ASSERT_NE(cmd, nullptr);
    auto* garOption = cmd->get_option_no_throw("--decode-gar-lbw-ext-comm");
#ifdef IS_OSS
    EXPECT_EQ(garOption, nullptr);
#else
    EXPECT_NE(garOption, nullptr);
#endif
  }
}

TEST_F(CmdSubCommandsTest, CommandRecordsReadWriteMode) {
  Command readCmd("r", "read", commandHandler<FakeReadCmd>, noArgType);
  Command writeCmd("w", "write", commandHandler<FakeWriteCmd>, noArgType);
  Command lambdaCmd("l", "lambda", []() {}, noArgType);

  EXPECT_EQ(readCmd.commandHandler->mode(), CliReadWriteMode::CLI_MODE_READ);
  EXPECT_EQ(writeCmd.commandHandler->mode(), CliReadWriteMode::CLI_MODE_WRITE);
  EXPECT_EQ(lambdaCmd.commandHandler->mode(), CliReadWriteMode::CLI_MODE_WRITE);
}

TEST_F(CmdSubCommandsTest, ReadWriteModeSurvivesSort) {
  Command parent(
      "p",
      "parent",
      {Command("b", "read", commandHandler<FakeReadCmd>, noArgType),
       Command("a", "write", commandHandler<FakeWriteCmd>, noArgType)});

  ASSERT_EQ(parent.subcommands.size(), 2);
  EXPECT_EQ(parent.subcommands[0].name, "a");
  EXPECT_EQ(
      parent.subcommands[0].commandHandler->mode(),
      CliReadWriteMode::CLI_MODE_WRITE);
  EXPECT_EQ(parent.subcommands[1].name, "b");
  EXPECT_EQ(
      parent.subcommands[1].commandHandler->mode(),
      CliReadWriteMode::CLI_MODE_READ);
}

TEST_F(CmdSubCommandsTest, FilterReadCommandsDropsWriteCommands) {
  CommandTree cmdTree = {
      RootCommand(
          "show",
          "readParent",
          "help",
          commandHandler<FakeReadCmd>,
          noArgType,
          {Command(
               "writeChild", "help", commandHandler<FakeWriteCmd>, noArgType),
           Command(
               "readChild", "help", commandHandler<FakeReadCmd>, noArgType)}),
      // A write command's subtree goes with it, even its read children.
      RootCommand(
          "set",
          "writeParent",
          "help",
          commandHandler<FakeWriteCmd>,
          noArgType,
          {Command(
              "readChild", "help", commandHandler<FakeReadCmd>, noArgType)}),
      // A group left with no children is dropped.
      RootCommand(
          "clear",
          "group",
          "help",
          {Command(
              "writeChild", "help", commandHandler<FakeWriteCmd>, noArgType)}),
  };

  const auto filtered = filterReadCommands(cmdTree);

  ASSERT_EQ(filtered.size(), 1);
  EXPECT_EQ(filtered[0].name, "readParent");
  ASSERT_EQ(filtered[0].subcommands.size(), 1);
  EXPECT_EQ(filtered[0].subcommands[0].name, "readChild");
}

TEST_F(CmdSubCommandsTest, RegistersOnlyUsedVerbs) {
  CommandTree cmdTree = {
      RootCommand(
          "show", "testObject", "help", []() {}, noArgType),
  };
  CommandTree emptyTree;
  std::vector<Command> emptySpecialCmds;

  CmdSubcommands::getInstance()->init(
      *app_, cmdTree, emptyTree, emptySpecialCmds, VerbRegistration::kOnlyUsed);

  EXPECT_NE(utils::getSubcommandIf(*app_, "show"), nullptr);
  EXPECT_EQ(utils::getSubcommandIf(*app_, "set"), nullptr);
}

TEST_F(CmdSubCommandsTest, RegistersReadOnlyRealCommandTrees) {
  std::vector<Command> emptySpecialCmds;

  CmdSubcommands::getInstance()->init(
      *app_,
      filterReadCommands(kCommandTree()),
      filterReadCommands(kAdditionalCommandTree()),
      emptySpecialCmds,
      VerbRegistration::kOnlyUsed);

  std::vector<std::string> verbs;
  for (const auto* verb : app_->get_subcommands(nullptr)) {
    verbs.push_back(verb->get_name());
  }
  EXPECT_EQ(verbs, std::vector<std::string>{"show"});
}

} // namespace
} // namespace facebook::fboss
