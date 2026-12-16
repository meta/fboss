// (c) Meta Platforms, Inc. and affiliates. Confidential and proprietary.

#include <folly/ScopeGuard.h>
#include <folly/String.h>
#include <gtest/gtest.h>
#include <thrift/lib/cpp2/TrustedServerException.h>
#include <algorithm>
#include <limits>
#include <sstream>
#include <string_view>

#include <algorithm>
#include <sstream>
#include <string>
#include <vector>

#include "fboss/cli/fboss2/commands/show/fsdb/CmdShowFsdbOperState.h"
#include "fboss/cli/fboss2/commands/show/fsdb/CmdShowFsdbOperStats.h"
#include "fboss/cli/fboss2/commands/show/fsdb/CmdShowFsdbPublishers.h"
#include "fboss/cli/fboss2/commands/show/fsdb/CmdShowFsdbSubscribers.h"
#include "fboss/cli/fboss2/commands/show/fsdb/CmdShowFsdbSubscribersHistory.h"
#include "fboss/cli/fboss2/commands/show/fsdb/CmdShowFsdbUtils.h"
#include "fboss/cli/fboss2/test/CmdHandlerTestBase.h"
#include "fboss/cli/fboss2/utils/CmdUtils.h"

namespace facebook::fboss {

class CmdShowFsdbTestFixture : public CmdHandlerTestBase {};

TEST_F(CmdShowFsdbTestFixture, testShowSubscibers) {
  setupMockedFsdbServer();
  auto subscribers = fsdb::SubscriberIdToOperSubscriberInfos();

  fsdb::OperSubscriberInfo sub1;
  subscribers["test-client1"] = {sub1};

  EXPECT_CALL(getMockFsdb(), sync_getAllOperSubscriberInfos(::testing::_))
      .Times(1)
      .WillOnce(([&](auto& ret) { ret = subscribers; }));

  EXPECT_CALL(
      getMockFsdb(), sync_getOperSubscriberInfos(::testing::_, ::testing::_))
      .Times(1)
      .WillOnce(([&](auto& ret, const auto&) {
        ret = fsdb::SubscriberIdToOperSubscriberInfos();
      }));

  std::vector<std::string> subIds = {};
  auto subInfos = CmdShowFsdbSubscribers().queryClient(localhost(), subIds);
  EXPECT_EQ(subInfos.size(), 1);

  subIds = {"test-client2"};
  subInfos = CmdShowFsdbSubscribers().queryClient(localhost(), subIds);
  EXPECT_EQ(subInfos.size(), 0);
}

TEST_F(CmdShowFsdbTestFixture, testShowPublishers) {
  setupMockedFsdbServer();
  auto publishers = fsdb::PublisherIdToOperPublisherInfo();

  fsdb::OperPublisherInfo pub1;
  publishers["test-client1"] = {pub1};

  EXPECT_CALL(getMockFsdb(), sync_getAllOperPublisherInfos(::testing::_))
      .Times(1)
      .WillOnce(([&](auto& ret) { ret = publishers; }));

  EXPECT_CALL(
      getMockFsdb(), sync_getOperPublisherInfos(::testing::_, ::testing::_))
      .Times(1)
      .WillOnce(([&](auto& ret, const auto&) {
        ret = fsdb::PublisherIdToOperPublisherInfo();
      }));

  std::vector<std::string> pubIds = {};
  auto pubInfos = CmdShowFsdbPublishers().queryClient(localhost(), pubIds);
  EXPECT_EQ(pubInfos.size(), 1);
  pubIds = {"test-client2"};
  pubInfos = CmdShowFsdbPublishers().queryClient(localhost(), pubIds);
  EXPECT_EQ(pubInfos.size(), 0);
}

// A subscriber path that cannot be resolved against the locally compiled
// FsdbModel (e.g. schema skew with the switch, or a deprecated path) must not
// abort the whole command. getSubscriptionPathStr() should fall back to the raw
// tokens instead of throwing "Invalid extended path".
TEST_F(CmdShowFsdbTestFixture, testGetSubscriptionPathStrPatchFallback) {
  fsdb::OperSubscriberInfo subscriber;
  subscriber.isStats() = false;
  fsdb::RawOperPath rawPath;
  // "99999" is not a valid field id/name in FsdbOperStateRoot, so conversion
  // fails and we expect the raw tokens to be displayed.
  rawPath.path() = {"99999", "12345"};
  subscriber.paths() = {{0, rawPath}};

  EXPECT_EQ(utils::getSubscriptionPathStr(subscriber), "99999/12345");
}

TEST_F(CmdShowFsdbTestFixture, testGetSubscriptionPathStrExtendedFallback) {
  fsdb::OperSubscriberInfo subscriber;
  subscriber.isStats() = false;
  fsdb::ExtendedOperPath extPath;
  fsdb::OperPathElem elem;
  elem.raw() = "99999";
  extPath.path() = {elem};
  subscriber.extendedPaths() = {extPath};

  EXPECT_EQ(utils::getSubscriptionPathStr(subscriber), "99999");
}

TEST_F(CmdShowFsdbTestFixture, serveIntervalFormatting) {
  fsdb::OperSubscriberInfo subscriber;
  EXPECT_EQ(
      fsdb_cli_format::serveIntervalToString(subscriber.serveIntervalSec()),
      "default");
  subscriber.serveIntervalSec() = 2;
  EXPECT_EQ(
      fsdb_cli_format::serveIntervalToString(subscriber.serveIntervalSec()),
      "2s");
}

TEST_F(CmdShowFsdbTestFixture, subscriberDetailShowsPeerAddress) {
  fsdb::SubscriberIdToOperSubscriberInfos subscribers;
  fsdb::OperSubscriberInfo withPeer;
  withPeer.subscriberId() = "with_peer";
  withPeer.peerAddress() = "[2401:db00::1]:41234";
  fsdb::OperSubscriberInfo withoutPeer;
  withoutPeer.subscriberId() = "without_peer";
  subscribers["with_peer"] = {withPeer};
  subscribers["without_peer"] = {withoutPeer};

  CmdGlobalOptions::getInstance()->setDetailed(true);
  SCOPE_EXIT {
    CmdGlobalOptions::getInstance()->setDetailed(false);
  };
  std::stringstream ss;
  CmdShowFsdbSubscribers().printOutput(subscribers, ss);

  auto output = ss.str();
  EXPECT_NE(
      output.find("Peer Address:                   [2401:db00::1]:41234"),
      std::string::npos);
  EXPECT_NE(
      output.find("Peer Address:                   --"), std::string::npos);
}

TEST_F(CmdShowFsdbTestFixture, subscriberDetailShowsSubscribeTimeline) {
  fsdb::SubscriberIdToOperSubscriberInfos subscribers;
  fsdb::OperSubscriberInfo served;
  served.subscriberId() = "served";
  served.requestReceivedAt() = 1700000000000;
  served.registeredAt() = 1700000000003;
  served.firstUpdateWrittenAt() = 1700000000250;
  fsdb::OperSubscriberInfo notServed;
  notServed.subscriberId() = "not_served";
  notServed.requestReceivedAt() = 1700000000000;
  notServed.registeredAt() = 1700000000003;
  fsdb::OperSubscriberInfo skewed;
  skewed.subscriberId() = "skewed";
  skewed.requestReceivedAt() = 1700000000000;
  skewed.registeredAt() = 0;
  skewed.firstUpdateWrittenAt() = 1699999999995;
  subscribers["served"] = {served};
  subscribers["not_served"] = {notServed};
  fsdb::OperSubscriberInfo writtenBeforeRegistered;
  writtenBeforeRegistered.subscriberId() = "written_before_registered";
  writtenBeforeRegistered.requestReceivedAt() = 1700000000000;
  writtenBeforeRegistered.registeredAt() = 1700000000020;
  writtenBeforeRegistered.firstUpdateWrittenAt() = 1700000000015;
  fsdb::OperSubscriberInfo extremes;
  extremes.subscriberId() = "extremes";
  extremes.requestReceivedAt() = 1;
  extremes.registeredAt() = std::numeric_limits<int64_t>::min();
  extremes.firstUpdateWrittenAt() = std::numeric_limits<int64_t>::max();
  subscribers["skewed"] = {skewed};
  subscribers["written_before_registered"] = {writtenBeforeRegistered};
  subscribers["extremes"] = {extremes};

  CmdGlobalOptions::getInstance()->setDetailed(true);
  SCOPE_EXIT {
    CmdGlobalOptions::getInstance()->setDetailed(false);
  };
  std::stringstream ss;
  CmdShowFsdbSubscribers().printOutput(subscribers, ss);

  auto output = ss.str();
  std::vector<std::string_view> lines;
  folly::split('\n', output, lines);
  auto lineEndingWith = [&](std::string_view label, std::string_view suffix) {
    return std::any_of(lines.begin(), lines.end(), [&](const auto& l) {
      return l.starts_with(label) && l.ends_with(suffix);
    });
  };
  EXPECT_TRUE(lineEndingWith("Request Received At:", ".000")) << output;
  EXPECT_TRUE(lineEndingWith("Registered At:", ".003")) << output;
  EXPECT_TRUE(lineEndingWith("First Update Written At:", ".250")) << output;
  EXPECT_TRUE(lineEndingWith("Registered At:", " --")) << output;
  EXPECT_TRUE(lineEndingWith("Request Received At:", ".001")) << output;
  EXPECT_EQ(output.find("--."), std::string::npos) << output;
  EXPECT_NE(
      output.find(
          "Subscribe Latency (ms):         registered +3, first write +250"),
      std::string::npos);
  EXPECT_NE(
      output.find(
          "Subscribe Latency (ms):         registered +3, first write --"),
      std::string::npos);
  EXPECT_NE(
      output.find(
          "Subscribe Latency (ms):         registered --, first write --"),
      std::string::npos);
  EXPECT_NE(
      output.find(
          "Subscribe Latency (ms):         registered +20, first write --"),
      std::string::npos);
  EXPECT_NE(
      output.find(
          "Subscribe Latency (ms):         registered --, first write +" +
          std::to_string(std::numeric_limits<int64_t>::max() - 1)),
      std::string::npos);
  EXPECT_EQ(output.find("+-"), std::string::npos);
}

namespace {

fsdb::OperSubscriptionEndInfo makeSubscriptionEnd(
    const std::string& subscriberId,
    int64_t endedAtMs,
    fsdb::SubscriptionEndReason reason) {
  fsdb::OperSubscriptionEndInfo end;
  end.info()->subscriberId() = subscriberId;
  end.info()->type() = fsdb::PubSubType::PATCH;
  end.info()->subscribedSince() = 1700000000;
  end.endedAt() = endedAtMs;
  end.endReason() = reason;
  return end;
}

// Oldest first, as returned by getSubscriptionHistory.
std::vector<fsdb::OperSubscriptionEndInfo> sampleSubscriptionEnds() {
  auto oldest = makeSubscriptionEnd(
      "agent_sub",
      1700000060000,
      fsdb::SubscriptionEndReason::CLIENT_CANCELLED);
  oldest.info()->peerAddress() = "[::1]:41000";
  oldest.info()->subscriptionUid() = 11;
  oldest.info()->numUpdatesServed() = 5;
  oldest.info()->lastUpdateWrittenAt() = 1700000058500;

  auto middle = makeSubscriptionEnd(
      "hrt_dev0_plane1",
      1700000120000,
      fsdb::SubscriptionEndReason::PUBLISHERS_GONE);
  middle.info()->peerAddress() = "[2401:db00::1]:41234";
  middle.info()->isStats() = true;
  middle.errorCode() = "ALL_PUBLISHERS_GONE";

  auto newest = makeSubscriptionEnd(
      "hrt_dev1_plane0",
      1700000180000,
      fsdb::SubscriptionEndReason::SERVE_QUEUE_FULL);
  return {oldest, middle, newest};
}

fsdb::OperSubscriptionEndInfo makeInvalidPathRejection() {
  auto rejected = makeSubscriptionEnd(
      "netstate", 1700000300000, fsdb::SubscriptionEndReason::REJECTED);
  rejected.info()->subscribedSince() = 1700000300;
  rejected.errorCode() = "INVALID_PATH";
  return rejected;
}

fsdb::OperSubscriptionEndInfo makeDupIdRejection() {
  auto rejected = makeSubscriptionEnd(
      "bgpd", 1700000240000, fsdb::SubscriptionEndReason::REJECTED);
  rejected.info()->peerAddress() = "[::1]:42000";
  rejected.info()->subscribedSince() = 1700000240;
  rejected.errorCode() = "ID_ALREADY_EXISTS";
  rejected.conflictingSubscription().ensure();
  rejected.conflictingSubscription()->subscriptionUid() = 7;
  rejected.conflictingSubscription()->peerAddress() = "[::1]:40000";
  return rejected;
}

} // namespace

TEST_F(CmdShowFsdbTestFixture, subscribersHistoryQueryNewestFirstAndFiltered) {
  setupMockedFsdbServer();
  EXPECT_CALL(getMockFsdb(), sync_getSubscriptionHistory(::testing::_))
      .Times(2)
      .WillRepeatedly([](auto& ret) { ret = sampleSubscriptionEnds(); });

  auto model = CmdShowFsdbSubscribersHistory().queryClient(
      localhost(), std::vector<std::string>{}, std::vector<std::string>{});
  ASSERT_EQ(model.size(), 3);
  EXPECT_EQ(*model[0].info()->subscriberId(), "hrt_dev1_plane0");
  EXPECT_EQ(*model[2].info()->subscriberId(), "agent_sub");

  model = CmdShowFsdbSubscribersHistory().queryClient(
      localhost(),
      std::vector<std::string>{"plane1"},
      std::vector<std::string>{"agent"});
  ASSERT_EQ(model.size(), 2);
  EXPECT_EQ(*model[0].info()->subscriberId(), "hrt_dev0_plane1");
  EXPECT_EQ(*model[1].info()->subscriberId(), "agent_sub");
}

TEST_F(CmdShowFsdbTestFixture, subscribersHistoryTable) {
  auto model =
      CmdShowFsdbSubscribersHistory::createModel(sampleSubscriptionEnds(), {});
  std::stringstream ss;
  CmdShowFsdbSubscribersHistory().printOutput(model, ss);
  auto output = ss.str();

  auto newestPos = output.find("hrt_dev1_plane0");
  auto middlePos = output.find("hrt_dev0_plane1");
  auto oldestPos = output.find("agent_sub");
  ASSERT_NE(newestPos, std::string::npos);
  ASSERT_NE(middlePos, std::string::npos);
  ASSERT_NE(oldestPos, std::string::npos);
  EXPECT_LT(newestPos, middlePos);
  EXPECT_LT(middlePos, oldestPos);

  EXPECT_NE(
      output.find("publishers_gone (ALL_PUBLISHERS_GONE)"), std::string::npos);
  EXPECT_NE(output.find("serve_queue_full"), std::string::npos);
  EXPECT_NE(output.find("[2401:db00::1]:41234"), std::string::npos);
  EXPECT_NE(output.find("[::1]:41000"), std::string::npos);
  // agent_sub: 60s duration, last write 1.5s before the end
  std::vector<std::string_view> lines;
  folly::split('\n', output, lines);
  auto agentLine = std::find_if(lines.begin(), lines.end(), [](const auto& l) {
    return l.find("agent_sub") != std::string::npos;
  });
  ASSERT_NE(agentLine, lines.end());
  EXPECT_NE(agentLine->find("client_cancelled"), std::string::npos);
  EXPECT_NE(agentLine->find(" 60s"), std::string::npos);
  EXPECT_NE(agentLine->find(" 1.5s"), std::string::npos);
}

TEST_F(CmdShowFsdbTestFixture, subscribersHistoryShowsRejectionHolder) {
  auto ends = sampleSubscriptionEnds();
  ends.push_back(makeDupIdRejection());
  ends.push_back(makeInvalidPathRejection());
  auto model = CmdShowFsdbSubscribersHistory::createModel(std::move(ends), {});
  std::stringstream ss;
  CmdShowFsdbSubscribersHistory().printOutput(model, ss);
  auto output = ss.str();

  EXPECT_NE(
      output.find("rejected (ID_ALREADY_EXISTS, held by uid 7 at [::1]:40000)"),
      std::string::npos)
      << output;
  EXPECT_NE(output.find("[::1]:42000"), std::string::npos);
  std::vector<std::string_view> lines;
  folly::split('\n', output, lines);
  for (const auto* subscriberId : {"bgpd", "netstate"}) {
    auto line = std::find_if(lines.begin(), lines.end(), [&](const auto& l) {
      return l.find(subscriberId) != std::string::npos;
    });
    ASSERT_NE(line, lines.end()) << subscriberId;
    EXPECT_EQ(line->find(" 0s"), std::string::npos) << *line;
  }
  auto invalidLine =
      std::find_if(lines.begin(), lines.end(), [](const auto& l) {
        return l.find("netstate") != std::string::npos;
      });
  EXPECT_NE(invalidLine->find("rejected (INVALID_PATH)"), std::string::npos)
      << *invalidLine;
  EXPECT_EQ(
      output.find("held by", output.find("held by") + 1), std::string::npos)
      << output;
}

TEST_F(CmdShowFsdbTestFixture, subscribersHistoryUnsupportedServer) {
  setupMockedFsdbServer();
  EXPECT_CALL(getMockFsdb(), sync_getSubscriptionHistory(::testing::_))
      .WillOnce(
          ::testing::Throw(
              apache::thrift::TrustedServerException::unimplementedMethodError(
                  "Function getSubscriptionHistory is unimplemented")));
  try {
    CmdShowFsdbSubscribersHistory().queryClient(
        localhost(), std::vector<std::string>{}, std::vector<std::string>{});
    FAIL() << "expected std::runtime_error";
  } catch (const std::runtime_error& ex) {
    EXPECT_STREQ(
        ex.what(),
        "getSubscriptionHistory is not supported by the FSDB on this host");
  }
}

TEST_F(CmdShowFsdbTestFixture, wikiDocHooksSubscribersHistory) {
  EXPECT_FALSE(CmdShowFsdbSubscribersHistoryTraits::description().empty());
  EXPECT_FALSE(CmdShowFsdbSubscribersHistory::sampleModel().empty());
}

TEST_F(CmdShowFsdbTestFixture, wikiDocHooksSubscribers) {
  auto description = CmdShowFsdbSubscriberTraits::description();
  EXPECT_FALSE(description.empty());

  auto model = CmdShowFsdbSubscribers::sampleModel();
  EXPECT_FALSE(model.empty());
}

TEST_F(CmdShowFsdbTestFixture, wikiDocHooksPublishers) {
  auto description = CmdShowFsdbPublisherTraits::description();
  EXPECT_FALSE(description.empty());

  auto model = CmdShowFsdbPublishers::sampleModel();
  EXPECT_FALSE(model.empty());
}

TEST_F(CmdShowFsdbTestFixture, wikiDocHooksOperState) {
  auto description = CmdShowFsdbOperState::description();
  EXPECT_FALSE(description.empty());

  auto model = CmdShowFsdbOperState::sampleModel();
  ASSERT_TRUE(model.contents().has_value());
  EXPECT_FALSE(model.contents()->empty());
}

TEST_F(CmdShowFsdbTestFixture, wikiDocHooksOperStats) {
  auto description = CmdShowFsdbOperStats::description();
  EXPECT_FALSE(description.empty());

  auto model = CmdShowFsdbOperStats::sampleModel();
  ASSERT_TRUE(model.contents().has_value());
  EXPECT_FALSE(model.contents()->empty());
}

namespace {

template <typename Model>
void expectRowsSortedById(const Model& model, const std::string& output) {
  std::vector<std::string> ids;
  for (const auto& [id, infos] : model) {
    ids.push_back(id);
  }
  std::sort(ids.begin(), ids.end());
  size_t previous = 0;
  for (const auto& id : ids) {
    auto pos = output.find(" " + id + " ");
    ASSERT_NE(pos, std::string::npos) << id;
    EXPECT_GE(pos, previous) << id << " is out of order in:\n" << output;
    previous = pos;
  }
}

} // namespace

TEST_F(CmdShowFsdbTestFixture, publishersPrintSortedById) {
  for (int i = 0; i < 5; ++i) {
    auto model = CmdShowFsdbPublishers::sampleModel();
    std::stringstream ss;
    CmdShowFsdbPublishers().printOutput(model, ss);
    expectRowsSortedById(model, ss.str());
  }
}

TEST_F(CmdShowFsdbTestFixture, subscribersPrintSortedById) {
  for (int i = 0; i < 5; ++i) {
    auto model = CmdShowFsdbSubscribers::sampleModel();
    std::stringstream ss;
    CmdShowFsdbSubscribers().printOutput(model, ss);
    expectRowsSortedById(model, ss.str());
  }
}

} // namespace facebook::fboss
