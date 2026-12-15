// (c) Meta Platforms, Inc. and affiliates. Confidential and proprietary.

#include <folly/ScopeGuard.h>
#include <gtest/gtest.h>
#include <sstream>

#include <algorithm>
#include <sstream>
#include <string>
#include <vector>

#include "fboss/cli/fboss2/commands/show/fsdb/CmdShowFsdbOperState.h"
#include "fboss/cli/fboss2/commands/show/fsdb/CmdShowFsdbOperStats.h"
#include "fboss/cli/fboss2/commands/show/fsdb/CmdShowFsdbPublishers.h"
#include "fboss/cli/fboss2/commands/show/fsdb/CmdShowFsdbSubscribers.h"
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
