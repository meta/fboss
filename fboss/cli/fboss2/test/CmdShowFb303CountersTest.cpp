// Copyright (c) Meta Platforms, Inc. and affiliates.
// All rights reserved.
//
// This source code is licensed under the BSD-style license found in the
// LICENSE file in the root directory of this source tree. An additional grant
// of patent rights can be found in the PATENTS file in the same directory.

#include <folly/ExceptionWrapper.h>
#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <re2/re2.h>
#include <thrift/lib/cpp2/async/processor/HandlerCallback.h>
#include <thrift/lib/cpp2/reflection/testing.h>
#include <thrift/lib/cpp2/util/ScopedServerInterfaceThread.h>

#include <cstdint>
#include <iterator>
#include <map>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "fboss/agent/if/gen-cpp2/common_types.h"
#include "fboss/agent/if/gen-cpp2/ctrl_types.h"
#include "fboss/cli/fboss2/CmdGlobalOptions.h"
#include "fboss/cli/fboss2/CmdLocalOptions.h"
#include "fboss/cli/fboss2/commands/show/fb303counters/CmdShowFb303Counters.h"
#include "fboss/cli/fboss2/commands/show/fb303counters/gen-cpp2/model_types.h"
#include "fboss/cli/fboss2/test/CmdHandlerTestBase.h"
#include "fboss/cli/fboss2/test/MockClients.h"

using namespace ::testing;

namespace facebook::fboss {

namespace {

using CounterMap = std::map<std::string, int64_t>;
using CounterCallback =
    apache::thrift::HandlerCallbackPtr<std::unique_ptr<CounterMap>>;

class MockCounterAgent : public MockFbossCtrlAgent {
 public:
  MOCK_METHOD1(async_eb_getCounters, void(CounterCallback));
};

struct ExpectedRow {
  std::string source;
  std::string name;
  int64_t value;
};

cli::ShowFb303CountersModel makeModel(const std::vector<ExpectedRow>& rows) {
  cli::ShowFb303CountersModel model;
  for (const auto& row : rows) {
    cli::Fb303CounterEntry entry;
    entry.source() = row.source;
    entry.name() = row.name;
    entry.value() = row.value;
    model.counters()->push_back(std::move(entry));
  }
  return model;
}

void serveCounters(MockCounterAgent& agent, const CounterMap& counters) {
  EXPECT_CALL(agent, async_eb_getCounters(_))
      .WillOnce([counters](const CounterCallback& callback) {
        callback->result(counters);
      });
}

void failCounters(MockCounterAgent& agent) {
  EXPECT_CALL(agent, async_eb_getCounters(_))
      .WillOnce([](const CounterCallback& callback) {
        callback->exception(
            folly::make_exception_wrapper<std::runtime_error>("agent down"));
      });
}

// fb303 getRegexCounters returns only the counters whose whole name matches.
void serveRegexCounters(MockCounterAgent& agent, const CounterMap& counters) {
  EXPECT_CALL(agent, async_eb_getRegexCounters(_, _))
      .WillOnce([counters](
                    const CounterCallback& callback,
                    const std::unique_ptr<std::string>& re) {
        const re2::RE2 pattern(*re);
        CounterMap matched;
        for (const auto& [name, value] : counters) {
          if (re2::RE2::FullMatch(name, pattern)) {
            matched.emplace(name, value);
          }
        }
        callback->result(std::move(matched));
      });
}

} // namespace

class CmdShowFb303CountersTestFixture : public CmdHandlerTestBase {
 public:
  void SetUp() override {
    CmdHandlerTestBase::SetUp();
    swAgentServer_ = startServer(swAgent_);
    CmdGlobalOptions::getInstance()->setAgentThriftPort(
        swAgentServer_->getAddress().getPort());
    setOptions("agent", "");
  }

  void TearDown() override {
    hwAgentServers_.clear();
    swAgentServer_.reset();
    CmdHandlerTestBase::TearDown();
  }

 protected:
  static void setOptions(const std::string& service, const std::string& regex) {
    auto localOptions = CmdLocalOptions::getInstance();
    localOptions->setLocalOption(
        "show_fb303-counters", kFb303CountersServiceOpt, service);
    localOptions->setLocalOption(
        "show_fb303-counters", kFb303CountersRegexOpt, regex);
  }

  void serveRunState(bool multiSwitchEnabled, int numHwSwitches) {
    std::map<int32_t, SwitchRunState> hwRunStates;
    for (int i = 0; i < numHwSwitches; ++i) {
      hwRunStates[i] = SwitchRunState::CONFIGURED;
    }
    EXPECT_CALL(*swAgent_, getMultiSwitchRunState(_))
        .WillRepeatedly(
            [multiSwitchEnabled, hwRunStates](MultiSwitchRunState& runState) {
              runState.multiSwitchEnabled() = multiSwitchEnabled;
              runState.hwIndexToRunState() = hwRunStates;
            });
  }

  MockCounterAgent& addHwAgent(int switchIndex) {
    auto hwAgent = std::make_shared<StrictMock<MockCounterAgent>>();
    hwAgentServers_.push_back(startServer(hwAgent));
    CmdGlobalOptions::getInstance()->setHwAgentThriftPort(
        switchIndex, hwAgentServers_.back()->getAddress().getPort());
    return *hwAgent;
  }

  std::shared_ptr<StrictMock<MockCounterAgent>> swAgent_{
      std::make_shared<StrictMock<MockCounterAgent>>()};

 private:
  template <typename Handler>
  static std::unique_ptr<apache::thrift::ScopedServerInterfaceThread>
  startServer(std::shared_ptr<Handler> handler) {
    return std::make_unique<apache::thrift::ScopedServerInterfaceThread>(
        std::move(handler), "::1", 0, createFastMockServerConfig());
  }

  std::unique_ptr<apache::thrift::ScopedServerInterfaceThread> swAgentServer_;
  std::vector<std::unique_ptr<apache::thrift::ScopedServerInterfaceThread>>
      hwAgentServers_;
};

TEST_F(CmdShowFb303CountersTestFixture, queryClientMonoSwitchReadsSwAgent) {
  serveCounters(*swAgent_, {{"b.sum", 2}, {"a.sum", 1}});
  serveRunState(false, 1);

  const auto expected = makeModel({
      {"swagent", "a.sum", 1},
      {"swagent", "b.sum", 2},
  });
  EXPECT_THRIFT_EQ(expected, CmdShowFb303Counters().queryClient(localhost()));
}

TEST_F(CmdShowFb303CountersTestFixture, queryClientRegexMatchesSubstring) {
  setOptions("agent", "link_state\\.flap");
  serveRegexCounters(
      *swAgent_,
      {
          {"eth1/1/1.fec_uncorrectable_errors.sum", 41},
          {"eth1/1/1.link_state.flap.sum", 3},
          {"eth1/2/1.link_state.flap.sum.60", 0},
      });
  serveRunState(false, 1);

  const auto expected = makeModel({
      {"swagent", "eth1/1/1.link_state.flap.sum", 3},
      {"swagent", "eth1/2/1.link_state.flap.sum.60", 0},
  });
  EXPECT_THRIFT_EQ(expected, CmdShowFb303Counters().queryClient(localhost()));
}

TEST_F(CmdShowFb303CountersTestFixture, queryClientRegexKeepsAnchors) {
  setOptions("agent", "^eth1/1/1\\.link_state\\.flap\\.sum$");
  serveRegexCounters(
      *swAgent_,
      {
          {"eth1/1/1.link_state.flap.sum", 3},
          {"eth1/1/1.link_state.flap.sum.60", 0},
      });
  serveRunState(false, 1);

  const auto expected =
      makeModel({{"swagent", "eth1/1/1.link_state.flap.sum", 3}});
  EXPECT_THRIFT_EQ(expected, CmdShowFb303Counters().queryClient(localhost()));
}

TEST_F(CmdShowFb303CountersTestFixture, queryClientMultiSwitchReadsHwAgents) {
  serveCounters(*swAgent_, {{"sw.counter", 1}});
  serveRunState(true, 2);
  serveCounters(addHwAgent(0), {{"asic.counter", 5}});
  serveCounters(addHwAgent(1), {{"asic.counter", 7}});

  const auto expected = makeModel({
      {"swagent", "sw.counter", 1},
      {"hwagent0", "asic.counter", 5},
      {"hwagent1", "asic.counter", 7},
  });
  EXPECT_THRIFT_EQ(expected, CmdShowFb303Counters().queryClient(localhost()));
}

TEST_F(CmdShowFb303CountersTestFixture, queryClientSkipsFailedHwAgent) {
  serveCounters(*swAgent_, {{"sw.counter", 1}});
  serveRunState(true, 2);
  failCounters(addHwAgent(0));
  serveCounters(addHwAgent(1), {{"asic.counter", 7}});

  const auto expected = makeModel({
      {"swagent", "sw.counter", 1},
      {"hwagent1", "asic.counter", 7},
  });
  testing::internal::CaptureStderr();
  EXPECT_THRIFT_EQ(expected, CmdShowFb303Counters().queryClient(localhost()));
  EXPECT_THAT(
      testing::internal::GetCapturedStderr(),
      AllOf(
          HasSubstr("Warning: test.host: hwagent0 unreachable: "),
          HasSubstr("agent down")));
}

TEST_F(CmdShowFb303CountersTestFixture, queryClientKeepsHwAgentsWhenSwFails) {
  failCounters(*swAgent_);
  serveRunState(true, 1);
  serveCounters(addHwAgent(0), {{"asic.counter", 5}});

  const auto expected = makeModel({{"hwagent0", "asic.counter", 5}});
  testing::internal::CaptureStderr();
  EXPECT_THRIFT_EQ(expected, CmdShowFb303Counters().queryClient(localhost()));
  EXPECT_THAT(
      testing::internal::GetCapturedStderr(),
      AllOf(
          HasSubstr("Warning: test.host: swagent unreachable: "),
          HasSubstr("agent down")));
}

TEST_F(CmdShowFb303CountersTestFixture, queryClientKeepsSwWhenRunStateFails) {
  serveCounters(*swAgent_, {{"sw.counter", 1}});
  EXPECT_CALL(*swAgent_, getMultiSwitchRunState(_))
      .WillOnce(Throw(std::runtime_error("run state unavailable")));

  const auto expected = makeModel({{"swagent", "sw.counter", 1}});
  testing::internal::CaptureStderr();
  EXPECT_THRIFT_EQ(expected, CmdShowFb303Counters().queryClient(localhost()));
  EXPECT_THAT(
      testing::internal::GetCapturedStderr(),
      AllOf(
          HasSubstr("Warning: test.host: could not read multi-switch state: "),
          HasSubstr("run state unavailable")));
}

TEST_F(CmdShowFb303CountersTestFixture, queryClientFailsWhenNoAgentAnswers) {
  failCounters(*swAgent_);
  serveRunState(true, 1);
  failCounters(addHwAgent(0));

  try {
    CmdShowFb303Counters().queryClient(localhost());
    FAIL() << "expected std::runtime_error";
  } catch (const std::runtime_error& ex) {
    EXPECT_THAT(
        ex.what(),
        AllOf(
            HasSubstr("swagent unreachable: "),
            HasSubstr("hwagent0 unreachable: ")));
  }
}

TEST_F(CmdShowFb303CountersTestFixture, queryClientRejectsUnknownService) {
  setOptions("no_such_service", "");

  try {
    CmdShowFb303Counters().queryClient(localhost());
    FAIL() << "expected std::invalid_argument";
  } catch (const std::invalid_argument& ex) {
    EXPECT_THAT(ex.what(), HasSubstr("unknown --service 'no_such_service'"));
  }
}

TEST(CmdShowFb303CountersTest, createModelFlattensSourcesInOrder) {
  const std::vector<std::pair<std::string, CounterMap>> bySource = {
      {"swagent", {{"b", 2}, {"a", 1}}},
      {"hwagent0", {{"c", 3}}},
      {"hwagent1", {}},
  };

  const auto expected = makeModel({
      {"swagent", "a", 1},
      {"swagent", "b", 2},
      {"hwagent0", "c", 3},
  });
  EXPECT_THRIFT_EQ(expected, CmdShowFb303Counters::createModel(bySource));
}

TEST(CmdShowFb303CountersTest, printOutputShowsSourceCounterValue) {
  const auto model = makeModel({
      {"swagent", "a.sum", 3},
      {"hwagent0", "bb.sum", 41},
  });
  std::stringstream ss;

  CmdShowFb303Counters().printOutput(model, ss);

  EXPECT_EQ(
      ss.str(),
      " Source    Counter  Value \n"
      "------------------------------\n"
      " swagent   a.sum    3     \n"
      " hwagent0  bb.sum   41    \n\n");
}

} // namespace facebook::fboss
