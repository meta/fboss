// Copyright (c) Meta Platforms, Inc. and affiliates.
// All rights reserved.
//
// This source code is licensed under the BSD-style license found in the
// LICENSE file in the root directory of this source tree. An additional grant
// of patent rights can be found in the PATENTS file in the same directory.

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <fmt/format.h>
#include <folly/SocketAddress.h>
#include <folly/json/dynamic.h>
#include <folly/json/json.h>
#include <thrift/lib/cpp2/protocol/Serializer.h>
#include <cstdlib>
#include <memory>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#include "fboss/agent/if/gen-cpp2/ctrl_types.h"
#include "fboss/agent/if/gen-cpp2/fboss_types.h"
#include "fboss/cli/fboss2/CmdGlobalOptions.h"
#include "fboss/cli/fboss2/commands/show/agent/CmdShowAgentSsl.h"
#include "fboss/cli/fboss2/commands/show/agent/gen-cpp2/model_types.h"
#include "fboss/cli/fboss2/test/CliTestDriver.h"
#include "fboss/cli/fboss2/test/CmdHandlerTestBase.h"
#include "fboss/cli/fboss2/test/RefusingPort.h"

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

folly::dynamic toJson(const cli::ShowAgentSslModel& model) {
  return folly::parseJson(
      apache::thrift::SimpleJSONSerializer::serialize<std::string>(model));
}

std::string hostBanner(const std::string& host) {
  return host + "::\n" + std::string(80, '=') + "\n";
}

// The mock agent listens on ::1 only, so 127.0.0.1 is a second host with no
// agent behind it.
constexpr auto kHealthyHost = "::1";
constexpr auto kDownHost = "127.0.0.1";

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
  const folly::dynamic expected =
      folly::dynamic::object("::1", toJson(requiredSslModel()));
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

class CmdHandlerMultiHostRunTest : public CmdHandlerRunTest {
 public:
  void SetUp() override {
    CmdHandlerRunTest::SetUp();
    // The CLI uses one agent port for every host, so the down host needs the
    // mock agent's port. The kernel picked that port as free on ::1 only, and
    // an IPv4 socket elsewhere on the machine can hold it on 127.0.0.1: move
    // the mock agent to a new port until both are free.
    constexpr int kMaxAttempts = 20;
    for (int attempt = 1; !downAgent_; ++attempt) {
      try {
        downAgent_ = std::make_unique<RefusingPort>(folly::SocketAddress(
            kDownHost, mockedAgentServer_->getAddress().getPort()));
      } catch (const std::runtime_error&) {
        if (attempt == kMaxAttempts) {
          throw;
        }
        setupMockedAgentServer();
      }
    }
  }

 private:
  std::unique_ptr<RefusingPort> downAgent_;
};

TEST_F(CmdHandlerMultiHostRunTest, tabularPrintsABannerPerHostAndFails) {
  EXPECT_CALL(getMockAgent(), getSSLPolicy())
      .WillOnce(Return(SSLType::REQUIRED));

  const auto result = runCli(
      {"show", "agent", "ssl"},
      CliOutputFormat::kTabular,
      {kHealthyHost, kDownHost});

  EXPECT_EQ(result.exitCode, 1);
  EXPECT_EQ(
      result.stdout,
      hostBanner(kHealthyHost) + printed(requiredSslModel()) +
          hostBanner(kDownHost));
  EXPECT_THAT(
      result.stderr,
      HasSubstr(fmt::format("{}: Thrift call failed", kDownHost)));
  EXPECT_THAT(result.stderr, HasSubstr("Connection refused"));
}

TEST_F(CmdHandlerMultiHostRunTest, jsonKeepsOnlyTheHealthyHost) {
  EXPECT_CALL(getMockAgent(), getSSLPolicy())
      .WillOnce(Return(SSLType::REQUIRED));

  const auto result = runCli(
      {"show", "agent", "ssl"},
      CliOutputFormat::kJson,
      {kHealthyHost, kDownHost});

  EXPECT_EQ(result.exitCode, 1);
  const folly::dynamic expected =
      folly::dynamic::object(kHealthyHost, toJson(requiredSslModel()));
  EXPECT_EQ(folly::parseJson(result.stdout), expected);
  EXPECT_THAT(result.stderr, HasSubstr(hostBanner(kDownHost)));
}

TEST_F(CmdHandlerRunTest, multiHostErrorsAreCombinedInHostOrder) {
  EXPECT_CALL(getMockAgent(), getSSLPolicy())
      .WillRepeatedly(Throw(thrift::FbossBaseError("ssl policy unavailable")));
  // A second spelling of ::1 reaches the same mock agent under another name.
  const std::vector<std::string> hosts{"::1", "0:0:0:0:0:0:0:1"};

  const auto result =
      runCli({"show", "agent", "ssl"}, CliOutputFormat::kTabular, hosts);

  EXPECT_EQ(result.exitCode, 1);
  EXPECT_THAT(
      result.stderr,
      HasSubstr(
          "::1: Thrift call failed: 'ssl policy unavailable'; "
          "0:0:0:0:0:0:0:1: Thrift call failed: 'ssl policy unavailable'"));
  EXPECT_EQ(result.stdout, hostBanner(hosts[0]) + hostBanner(hosts[1]));
}

namespace {

// Installs a CmdGlobalOptions built the way a process outside tpx builds it, so
// its --log-usage default is the production one.
class ProductionDefaultOptions {
 public:
  ProductionDefaultOptions() {
    constexpr auto kTpx = "TPX_IS_TEST_EXECUTION";
    std::optional<std::string> tpx;
    if (const char* value = std::getenv(kTpx)) {
      tpx = value;
    }
    unsetenv(kTpx);
    options_ = std::make_shared<CmdGlobalOptions>();
    if (tpx) {
      setenv(kTpx, tpx->c_str(), 1);
    }
    previous_ = CmdGlobalOptions::exchangeInvocationOverride(options_);
  }
  ~ProductionDefaultOptions() {
    CmdGlobalOptions::exchangeInvocationOverride(previous_);
  }
  ProductionDefaultOptions(const ProductionDefaultOptions&) = delete;
  ProductionDefaultOptions& operator=(const ProductionDefaultOptions&) = delete;

  const CmdGlobalOptions& options() const {
    return *options_;
  }

 private:
  std::shared_ptr<CmdGlobalOptions> options_;
  std::shared_ptr<CmdGlobalOptions> previous_;
};

} // namespace

TEST(CliTestDriverTest, turnsUsageLoggingOff) {
  ProductionDefaultOptions defaults;

  EXPECT_EQ(runCliInProcess({"help", "interface"}).exitCode, 0);

  EXPECT_EQ(defaults.options().getLogUsage(), "none");
}

TEST(CliTestDriverTest, keepsLogUsageTheCallerPasses) {
  ProductionDefaultOptions defaults;

  EXPECT_EQ(
      runCliInProcess({"--log-usage", "syslog", "help", "interface"}).exitCode,
      0);

  EXPECT_EQ(defaults.options().getLogUsage(), "syslog");
}

} // namespace facebook::fboss
