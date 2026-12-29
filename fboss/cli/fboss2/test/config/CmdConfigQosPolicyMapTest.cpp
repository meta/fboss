// Copyright (c) Meta Platforms, Inc. and affiliates.
// All rights reserved.
//
// This source code is licensed under the BSD-style license found in the
// LICENSE file in the root directory of this source tree. An additional grant
// of patent rights can be found in the PATENTS file in the same directory.

#include "fboss/agent/gen-cpp2/agent_config_types.h"
#include "fboss/agent/gen-cpp2/switch_config_types.h"
#include "fboss/cli/fboss2/test/config/CmdConfigTestBase.h"

#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <thrift/lib/cpp2/protocol/Serializer.h>

#include <folly/String.h>

#include <cstdint>
#include <iterator>
#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "fboss/cli/fboss2/commands/config/qos/policy/CmdConfigQosPolicy.h"
#include "fboss/cli/fboss2/commands/config/qos/policy/CmdConfigQosPolicyMap.h"
#include "fboss/cli/fboss2/session/ConfigSession.h"

namespace facebook::fboss {

// "existing" already maps DSCP 0 and 1 to traffic class 0; "no-map" has no
// qosMap at all, so every optional map starts out unset.
static const std::string kSeedConfig = R"({
  "sw": {
    "qosPolicies": [
      {
        "name": "existing",
        "rules": [],
        "qosMap": {
          "dscpMaps": [
            {"internalTrafficClass": 0, "fromDscpToTrafficClass": [0, 1]}
          ],
          "expMaps": [],
          "trafficClassToQueueId": {"0": 0}
        }
      },
      {"name": "no-map", "rules": []}
    ]
  }
})";

namespace {

cfg::DscpQosMap dscpEntry(
    int16_t trafficClass,
    std::vector<int8_t> fromDscp,
    std::optional<int8_t> toDscp = std::nullopt) {
  cfg::DscpQosMap entry;
  entry.internalTrafficClass() = trafficClass;
  entry.fromDscpToTrafficClass() = std::move(fromDscp);
  if (toDscp.has_value()) {
    entry.fromTrafficClassToDscp() = *toDscp;
  }
  return entry;
}

} // namespace

class CmdConfigQosPolicyMapTestFixture : public CmdConfigTestBase {
 public:
  CmdConfigQosPolicyMapTestFixture()
      : CmdConfigTestBase(
            "fboss_qos_policy_map_test_%%%%-%%%%-%%%%-%%%%",
            kSeedConfig) {}

 protected:
  void SetUp() override {
    CmdConfigTestBase::SetUp();
    setupTestableConfigSession("config qos policy", "existing map");
  }

  std::string run(
      const std::string& policy,
      const std::vector<std::string>& mapArgs) {
    return CmdConfigQosPolicyMap().queryClient(
        localhost(), QosPolicyName({policy}), QosMapConfig(mapArgs));
  }

  static const cfg::QosMap& qosMapOf(const std::string& name) {
    for (const auto& policy :
         *ConfigSession::getInstance().getAgentConfig().sw()->qosPolicies()) {
      if (*policy.name() == name) {
        EXPECT_TRUE(policy.qosMap().has_value()) << name << " has no qosMap";
        return *policy.qosMap();
      }
    }
    throw std::runtime_error("no QoS policy named " + name);
  }
};

// ---------------------------------------------------------------- arg parsing

TEST_F(CmdConfigQosPolicyMapTestFixture, parsesSimpleMapTypes) {
  const std::vector<std::pair<std::string, QosMapType>> cases = {
      {"tc-to-queue", QosMapType::TC_TO_QUEUE},
      {"pfc-pri-to-queue", QosMapType::PFC_PRI_TO_QUEUE},
      {"tc-to-pg", QosMapType::TC_TO_PG},
      {"pfc-pri-to-pg", QosMapType::PFC_PRI_TO_PG},
  };
  for (const auto& [token, mapType] : cases) {
    SCOPED_TRACE(token);
    const QosMapConfig config({token, "3", "7"});

    EXPECT_EQ(config.getMapType(), mapType);
    EXPECT_EQ(config.getKey(), 3);
    EXPECT_EQ(config.getValue(), 7);
    EXPECT_FALSE(config.isListMapType());
  }
}

TEST_F(CmdConfigQosPolicyMapTestFixture, parsesIngressListMaps) {
  const std::vector<std::tuple<std::string, std::string, QosMapType>> cases = {
      {"dscp", "63", QosMapType::DSCP},
      {"mpls-exp", "7", QosMapType::MPLS_EXP},
      {"dot1p", "7", QosMapType::DOT1P},
  };
  for (const auto& [token, value, mapType] : cases) {
    SCOPED_TRACE(token);
    const QosMapConfig config({token, value, "traffic-class", "5"});

    EXPECT_EQ(config.getMapType(), mapType);
    EXPECT_EQ(config.getDirection(), QosMapDirection::INGRESS);
    EXPECT_EQ(config.getValue(), std::stoi(value));
    EXPECT_EQ(config.getTrafficClass(), 5);
    EXPECT_TRUE(config.isListMapType());
  }
}

TEST_F(CmdConfigQosPolicyMapTestFixture, parsesEgressListMaps) {
  const QosMapConfig config({"traffic-class", "2", "dscp", "46"});

  EXPECT_EQ(config.getMapType(), QosMapType::DSCP);
  EXPECT_EQ(config.getDirection(), QosMapDirection::EGRESS);
  EXPECT_EQ(config.getTrafficClass(), 2);
  EXPECT_EQ(config.getValue(), 46);
}

TEST_F(CmdConfigQosPolicyMapTestFixture, rejectsInvalidArgs) {
  const std::vector<std::vector<std::string>> invalid = {
      {},
      {"no-such-map", "1", "2"},
      // simple maps: arity and the 0..7 range of key and value
      {"tc-to-queue", "1"},
      {"tc-to-queue", "8", "0"},
      {"tc-to-queue", "0", "-1"},
      // ingress list maps
      {"dscp", "1", "traffic-class"},
      {"dscp", "1", "queue", "2"},
      {"dscp", "64", "traffic-class", "0"},
      {"mpls-exp", "8", "traffic-class", "0"},
      {"dot1p", "-1", "traffic-class", "0"},
      {"dscp", "1", "traffic-class", "8"},
      // egress list maps
      {"traffic-class", "1", "dscp"},
      {"traffic-class", "8", "dscp", "1"},
      {"traffic-class", "1", "queue-id", "1"},
      {"traffic-class", "1", "dscp", "64"},
      {"traffic-class", "1", "dot1p", "8"},
  };
  for (const auto& args : invalid) {
    SCOPED_TRACE(folly::join(" ", args));
    EXPECT_THROW(QosMapConfig{args}, std::invalid_argument);
  }
}

TEST_F(CmdConfigQosPolicyMapTestFixture, rejectsNonNumericArgs) {
  const std::vector<std::pair<std::vector<std::string>, std::string>> cases = {
      {{"tc-to-queue", "x", "1"}, "Invalid key 'x'. Must be an integer"},
      {{"tc-to-queue", "1", "x"}, "Invalid value 'x'. Must be an integer"},
      {{"dscp", "x", "traffic-class", "1"},
       "Invalid dscp value 'x'. Must be an integer"},
      {{"dscp", "1", "traffic-class", "x"},
       "Invalid traffic class 'x'. Must be an integer"},
      {{"traffic-class", "x", "dscp", "1"},
       "Invalid traffic class 'x'. Must be an integer"},
      {{"traffic-class", "1", "mpls-exp", "x"},
       "Invalid mpls-exp value 'x'. Must be an integer"},
      // Integers that do not fit the 16-bit field are named as such.
      {{"tc-to-queue", "40000", "1"}, "Invalid key '40000'. Out of range"},
      {{"dscp", "-40000", "traffic-class", "1"},
       "Invalid dscp value '-40000'. Out of range"},
  };
  for (const auto& [args, message] : cases) {
    SCOPED_TRACE(folly::join(" ", args));
    try {
      QosMapConfig{args};
      ADD_FAILURE() << "accepted non-numeric input";
    } catch (const std::invalid_argument& ex) {
      EXPECT_EQ(ex.what(), message);
    }
  }
}

// ---------------------------------------------------------------- simple maps

TEST_F(CmdConfigQosPolicyMapTestFixture, createsMissingPolicy) {
  EXPECT_EQ(
      run("new-policy", {"tc-to-queue", "3", "4"}),
      "Successfully set QoS policy 'new-policy' trafficClassToQueueId [3] = 4");

  const std::map<int16_t, int16_t> expected{{3, 4}};
  EXPECT_EQ(*qosMapOf("new-policy").trafficClassToQueueId(), expected);
}

TEST_F(CmdConfigQosPolicyMapTestFixture, overwritesExistingQueueMapping) {
  run("existing", {"tc-to-queue", "0", "5"});
  run("existing", {"tc-to-queue", "1", "1"});

  const std::map<int16_t, int16_t> expected{{0, 5}, {1, 1}};
  EXPECT_EQ(*qosMapOf("existing").trafficClassToQueueId(), expected);
}

TEST_F(CmdConfigQosPolicyMapTestFixture, setsOptionalPfcAndPgMaps) {
  run("no-map", {"pfc-pri-to-queue", "3", "2"});
  run("no-map", {"tc-to-pg", "4", "1"});
  run("no-map", {"pfc-pri-to-pg", "6", "0"});

  const auto& qosMap = qosMapOf("no-map");
  EXPECT_EQ(
      *qosMap.pfcPriorityToQueueId(), (std::map<int16_t, int16_t>{{3, 2}}));
  EXPECT_EQ(*qosMap.trafficClassToPgId(), (std::map<int16_t, int16_t>{{4, 1}}));
  EXPECT_EQ(*qosMap.pfcPriorityToPgId(), (std::map<int16_t, int16_t>{{6, 0}}));
}

// ------------------------------------------------------------------ list maps

TEST_F(CmdConfigQosPolicyMapTestFixture, dscpIngressAddsToTrafficClass) {
  EXPECT_EQ(
      run("existing", {"dscp", "8", "traffic-class", "0"}),
      "Successfully set QoS policy 'existing' "
      "dscpMaps.fromDscpToTrafficClass [tc=0] = 8");
  // Mapping a codepoint the entry already has does not repeat it.
  run("existing", {"dscp", "1", "traffic-class", "0"});

  const std::vector<cfg::DscpQosMap> expected{dscpEntry(0, {0, 1, 8})};
  EXPECT_EQ(*qosMapOf("existing").dscpMaps(), expected);
}

TEST_F(CmdConfigQosPolicyMapTestFixture, dscpIngressCreatesTrafficClassEntry) {
  run("existing", {"dscp", "46", "traffic-class", "5"});

  const std::vector<cfg::DscpQosMap> expected{
      dscpEntry(0, {0, 1}), dscpEntry(5, {46})};
  EXPECT_EQ(*qosMapOf("existing").dscpMaps(), expected);
}

TEST_F(CmdConfigQosPolicyMapTestFixture, dscpIngressMovesCodepoint) {
  EXPECT_EQ(
      run("existing", {"dscp", "1", "traffic-class", "3"}),
      "Successfully set QoS policy 'existing' "
      "dscpMaps.fromDscpToTrafficClass [tc=3] = 1 "
      "(moved from traffic class 0)");

  const std::vector<cfg::DscpQosMap> expected{
      dscpEntry(0, {0}), dscpEntry(3, {1})};
  EXPECT_EQ(*qosMapOf("existing").dscpMaps(), expected);
}

TEST_F(CmdConfigQosPolicyMapTestFixture, dscpIngressDropsEmptiedTrafficClass) {
  run("existing", {"dscp", "46", "traffic-class", "5"});
  run("existing", {"dscp", "46", "traffic-class", "6"});

  const std::vector<cfg::DscpQosMap> expected{
      dscpEntry(0, {0, 1}), dscpEntry(6, {46})};
  EXPECT_EQ(*qosMapOf("existing").dscpMaps(), expected);
}

TEST_F(CmdConfigQosPolicyMapTestFixture, dscpIngressKeepsClassWithRewrite) {
  run("existing", {"dscp", "46", "traffic-class", "5"});
  run("existing", {"traffic-class", "5", "dscp", "46"});
  run("existing", {"dscp", "46", "traffic-class", "6"});

  const std::vector<cfg::DscpQosMap> expected{
      dscpEntry(0, {0, 1}), dscpEntry(5, {}, 46), dscpEntry(6, {46})};
  EXPECT_EQ(*qosMapOf("existing").dscpMaps(), expected);
}

TEST_F(CmdConfigQosPolicyMapTestFixture, dscpIngressCleansDuplicateEntries) {
  // The agent accepts duplicates, so a hand-written config can list a
  // codepoint twice and carry two entries for one traffic class.
  auto& dscpMaps = *ConfigSession::getInstance()
                        .getAgentConfig()
                        .sw()
                        ->qosPolicies()
                        ->front()
                        .qosMap()
                        ->dscpMaps();
  dscpMaps = {dscpEntry(1, {10, 10}), dscpEntry(1, {20})};

  EXPECT_EQ(
      run("existing", {"dscp", "10", "traffic-class", "3"}),
      "Successfully set QoS policy 'existing' "
      "dscpMaps.fromDscpToTrafficClass [tc=3] = 10 "
      "(moved from traffic class 1)");

  const std::vector<cfg::DscpQosMap> expected{
      dscpEntry(1, {20}), dscpEntry(3, {10})};
  EXPECT_EQ(*qosMapOf("existing").dscpMaps(), expected);
}

TEST_F(CmdConfigQosPolicyMapTestFixture, mplsExpIngressMovesCodepoint) {
  run("existing", {"mpls-exp", "5", "traffic-class", "2"});
  EXPECT_EQ(
      run("existing", {"mpls-exp", "5", "traffic-class", "4"}),
      "Successfully set QoS policy 'existing' "
      "expMaps.fromExpToTrafficClass [tc=4] = 5 "
      "(moved from traffic class 2)");

  cfg::ExpQosMap entry;
  entry.internalTrafficClass() = 4;
  entry.fromExpToTrafficClass() = {5};
  const std::vector<cfg::ExpQosMap> expected{entry};
  EXPECT_EQ(*qosMapOf("existing").expMaps(), expected);
}

TEST_F(CmdConfigQosPolicyMapTestFixture, dot1pIngressMovesCodepoint) {
  run("no-map", {"dot1p", "6", "traffic-class", "3"});
  EXPECT_EQ(
      run("no-map", {"dot1p", "6", "traffic-class", "1"}),
      "Successfully set QoS policy 'no-map' "
      "pcpMaps.fromPcpToTrafficClass [tc=1] = 6 "
      "(moved from traffic class 3)");

  cfg::PcpQosMap entry;
  entry.internalTrafficClass() = 1;
  entry.fromPcpToTrafficClass() = {6};
  const std::vector<cfg::PcpQosMap> expected{entry};
  EXPECT_EQ(*qosMapOf("no-map").pcpMaps(), expected);
}

TEST_F(CmdConfigQosPolicyMapTestFixture, dscpEgressSetsRewriteValue) {
  EXPECT_EQ(
      run("existing", {"traffic-class", "0", "dscp", "10"}),
      "Successfully set QoS policy 'existing' "
      "dscpMaps.fromTrafficClassToDscp [tc=0] = 10");
  run("existing", {"traffic-class", "0", "dscp", "12"});

  const std::vector<cfg::DscpQosMap> expected{dscpEntry(0, {0, 1}, 12)};
  EXPECT_EQ(*qosMapOf("existing").dscpMaps(), expected);
}

TEST_F(CmdConfigQosPolicyMapTestFixture, mplsExpMapsBothDirections) {
  run("existing", {"mpls-exp", "5", "traffic-class", "2"});
  run("existing", {"traffic-class", "2", "mpls-exp", "4"});

  cfg::ExpQosMap entry;
  entry.internalTrafficClass() = 2;
  entry.fromExpToTrafficClass() = {5};
  entry.fromTrafficClassToExp() = 4;
  const std::vector<cfg::ExpQosMap> expected{entry};
  EXPECT_EQ(*qosMapOf("existing").expMaps(), expected);
}

TEST_F(CmdConfigQosPolicyMapTestFixture, dot1pCreatesPcpMaps) {
  EXPECT_EQ(
      run("no-map", {"dot1p", "6", "traffic-class", "3"}),
      "Successfully set QoS policy 'no-map' "
      "pcpMaps.fromPcpToTrafficClass [tc=3] = 6");
  run("no-map", {"traffic-class", "3", "dot1p", "5"});

  cfg::PcpQosMap entry;
  entry.internalTrafficClass() = 3;
  entry.fromPcpToTrafficClass() = {6};
  entry.fromTrafficClassToPcp() = 5;
  const std::vector<cfg::PcpQosMap> expected{entry};
  EXPECT_EQ(*qosMapOf("no-map").pcpMaps(), expected);
}

// ---------------------------------------------------------------- persistence

TEST_F(CmdConfigQosPolicyMapTestFixture, savesSessionConfig) {
  run("existing", {"tc-to-queue", "2", "6"});

  const auto& session = ConfigSession::getInstance();
  const auto saved =
      apache::thrift::SimpleJSONSerializer::deserialize<cfg::AgentConfig>(
          readFile(session.getSessionConfigPath()));
  EXPECT_EQ(
      *saved.sw()->qosPolicies(),
      *ConfigSession::getInstance().getAgentConfig().sw()->qosPolicies());
  const std::map<int16_t, int16_t> expected{{0, 0}, {2, 6}};
  EXPECT_EQ(*qosMapOf("existing").trafficClassToQueueId(), expected);
}

// ------------------------------------------------------- completion, output

TEST(CmdConfigQosPolicyMapTest, completesOnlyTheMapType) {
  EXPECT_THAT(
      CmdConfigQosPolicyMapTraits::completeArgs({}),
      ::testing::UnorderedElementsAre(
          "tc-to-queue",
          "pfc-pri-to-queue",
          "tc-to-pg",
          "pfc-pri-to-pg",
          "dscp",
          "mpls-exp",
          "dot1p",
          "traffic-class"));
  EXPECT_THAT(
      CmdConfigQosPolicyMapTraits::completeArgs({"dscp"}),
      ::testing::IsEmpty());
}

TEST(CmdConfigQosPolicyMapTest, printOutputWritesMessage) {
  ::testing::internal::CaptureStdout();
  CmdConfigQosPolicyMap().printOutput("Successfully set QoS policy");

  EXPECT_EQ(
      ::testing::internal::GetCapturedStdout(),
      "Successfully set QoS policy\n");
}

} // namespace facebook::fboss
