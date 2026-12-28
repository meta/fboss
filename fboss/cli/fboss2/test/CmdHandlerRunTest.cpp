// Copyright (c) Meta Platforms, Inc. and affiliates.
// All rights reserved.
//
// This source code is licensed under the BSD-style license found in the
// LICENSE file in the root directory of this source tree. An additional grant
// of patent rights can be found in the PATENTS file in the same directory.

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <folly/json/dynamic.h>
#include <folly/json/json.h>
#include <thrift/lib/cpp2/protocol/Serializer.h>
#include <sstream>
#include <string>

#include "fboss/agent/if/gen-cpp2/ctrl_types.h"
#include "fboss/agent/if/gen-cpp2/fboss_types.h"
#include "fboss/cli/fboss2/commands/show/agent/CmdShowAgentSsl.h"
#include "fboss/cli/fboss2/commands/show/agent/gen-cpp2/model_types.h"
#include "fboss/cli/fboss2/test/CliTestDriver.h"
#include "fboss/cli/fboss2/test/CmdHandlerTestBase.h"

using namespace ::testing;

namespace facebook::fboss {

namespace {

cli::ShowAgentSslModel requiredSslModel() {
  cli::ShowAgentSslModel model;
  model.AgentSslStatus() = "REQUIRED (allow encrypted clients only)";
  return model;
}

std::string printed(const cli::ShowAgentSslModel& model) {
  std::stringstream out;
  CmdShowAgentSsl().printOutput(model, out);
  return out.str();
}

} // namespace

class CmdHandlerRunTest : public CmdHandlerTestBase {
 public:
  void SetUp() override {
    CmdHandlerTestBase::SetUp();
    setupMockedAgentServer();
  }
};

TEST_F(CmdHandlerRunTest, tabularPrintsTheCommandOutput) {
  EXPECT_CALL(getMockAgent(), getSSLPolicy())
      .WillOnce(Return(SSLType::REQUIRED));

  const auto result = runCli({"show", "agent", "ssl"});

  EXPECT_EQ(result.exitCode, 0) << result.stderr;
  EXPECT_EQ(result.stdout, printed(requiredSslModel()));
  EXPECT_EQ(result.stderr, "");
}

TEST_F(CmdHandlerRunTest, jsonKeysTheModelByHost) {
  EXPECT_CALL(getMockAgent(), getSSLPolicy())
      .WillOnce(Return(SSLType::REQUIRED));

  const auto result = runCli({"show", "agent", "ssl"}, CliOutputFormat::kJson);

  ASSERT_EQ(result.exitCode, 0) << result.stderr;
  const folly::dynamic expected = folly::dynamic::object(
      "::1",
      folly::parseJson(
          apache::thrift::SimpleJSONSerializer::serialize<std::string>(
              requiredSslModel())));
  EXPECT_EQ(folly::parseJson(result.stdout), expected);
}

TEST_F(CmdHandlerRunTest, unknownFilterKeyFailsBeforeAnyQuery) {
  EXPECT_CALL(getMockAgent(), getAllPortInfo(_)).Times(0);

  const auto result = runCli({"--filter", "noSuchField == 1", "show", "port"});

  EXPECT_EQ(result.exitCode, 1);
  EXPECT_THAT(result.stderr, HasSubstr("Invalid filter key passsed"));
  EXPECT_THAT(result.stderr, HasSubstr("Error in filter parsing: KEY_ERROR"));
  EXPECT_EQ(result.stdout, "");
}

TEST_F(CmdHandlerRunTest, thriftErrorExitsOneWithTheError) {
  EXPECT_CALL(getMockAgent(), getSSLPolicy())
      .WillOnce(Throw(thrift::FbossBaseError("ssl policy unavailable")));

  const auto result = runCli({"show", "agent", "ssl"});

  EXPECT_EQ(result.exitCode, 1);
  EXPECT_THAT(result.stderr, HasSubstr("Thrift call failed"));
  EXPECT_THAT(result.stderr, HasSubstr("ssl policy unavailable"));
  EXPECT_EQ(result.stdout, "");
}

} // namespace facebook::fboss
