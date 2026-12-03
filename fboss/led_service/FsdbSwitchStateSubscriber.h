// (c) Meta Platforms, Inc. and affiliates. Confidential and proprietary.

#pragma once

#include "fboss/agent/gen-cpp2/switch_state_types.h"
#include "fboss/fsdb/client/FsdbPubSubManager.h"
#include "fboss/fsdb/client/FsdbStreamClient.h"

#include <folly/Synchronized.h>

#include <memory>

namespace facebook::fboss {
namespace fsdb {
class FsdbPubSubManager;
}

class LedManager;

/*
 * FsdbSwitchStateSubscriber class:
 *
 * This class subscribes to FSDB for the Port Info state path. The callback
 * function is called in FSDB callback thread and it will update the Port Info
 * map in Led Service.
 */
class FsdbSwitchStateSubscriber {
 public:
  explicit FsdbSwitchStateSubscriber(fsdb::FsdbPubSubManager* pubSubMgr)
      : fsdbPubSubMgr_(pubSubMgr) {}

  fsdb::FsdbPubSubManager* pubSubMgr() {
    return fsdbPubSubMgr_;
  }

  void subscribeToStates(LedManager* ledManager);
  void removeStateSubscriptions();

  static std::vector<std::string> getSwitchStatePortMapsPath();
  static std::vector<std::string> getSwitchSettingsMapPath();
  static std::vector<std::string> getTransceiverStatePath();

 private:
  void subscribeToState(
      const std::vector<std::string>& portMapsPath,
      const std::vector<std::string>& switchSettingsPath,
      const std::vector<std::string>& transceiverPath,
      LedManager* ledManager);
  void removeStateSubscribe(
      const std::vector<std::string>& portMapsPath,
      const std::vector<std::string>& switchSettingsPath,
      const std::vector<std::string>& transceiverPath);

  // Latest port maps and per switch drain state, received on separate
  // subscriptions and combined into one LED switch state update.
  struct SwitchStateCache {
    std::map<
        fboss::state::SwitchIdList,
        std::map<int16_t, fboss::state::PortFields>>
        portMaps;
    std::map<fboss::state::SwitchIdList, bool> switchDrained;
  };

  fsdb::FsdbPubSubManager* fsdbPubSubMgr_;
  std::shared_ptr<folly::Synchronized<SwitchStateCache>> switchStateCache_{
      std::make_shared<folly::Synchronized<SwitchStateCache>>()};
};

} // namespace facebook::fboss
