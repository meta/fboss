/*
 *  Copyright (c) 2004-present, Facebook, Inc.
 *  All rights reserved.
 *
 *  This source code is licensed under the BSD-style license found in the
 *  LICENSE file in the root directory of this source tree. An additional grant
 *  of patent rights can be found in the PATENTS file in the same directory.
 *
 */
#pragma once
#include <atomic>
#include <condition_variable>
#include <functional>
#include <memory>
#include <mutex>
#include <set>
#include <string>

#include "fboss/agent/types.h"

namespace facebook::fboss {

class SwSwitch;

class HwSwitchConnectionStatusTable {
 public:
  // Called, instead of exiting for cold boot, when the last HwSwitch
  // disconnects and every HwSwitch sent a graceful exit notification first.
  // Returns false if it did not start an exit, in which case SwSwitch exits
  // for cold boot as before. The default sends SIGTERM to this process once
  // SwSwitch is configured, which runs the sw agent's regular graceful exit.
  using ExitForWarmBootFn = std::function<bool()>;
  explicit HwSwitchConnectionStatusTable(
      SwSwitch* sw,
      ExitForWarmBootFn exitForWarmBoot = nullptr);
  void connected(SwitchID switchId);
  // gracefulExit: the HwSwitch sent a graceful exit notification, i.e. it is
  // being stopped for warm boot rather than having crashed.
  bool disconnected(SwitchID switchId, bool gracefulExit = false);
  // Blocks until at least numSwitches are connected. One is enough for a
  // caller that just needs somewhere to send to. A caller that fans an update
  // out to every switch has to ask for all of them, because a switch that has
  // not registered yet takes no part in the update and reports it cancelled
  // rather than applied or failed.
  bool waitUntilHwSwitchConnected(size_t numSwitches = 1);
  void cancelWait();
  int getConnectionStatus(SwitchID switchId);
  // Whether SwSwitch is exiting for warm boot because every HwSwitch exited
  // gracefully. The sw agent then exits non-zero, so that its service manager
  // restarts it through its restart policy instead of treating it as stopped.
  bool exitingForWarmBootAfterGracefulHwExits() const {
    return exitingForWarmBootAfterGracefulHwExits_;
  }

 private:
  bool exitForWarmBootOnSigTerm();
  [[noreturn]] void exitForColdBoot();

  std::set<SwitchID> connectedSwitches_;
  // Switches whose last disconnect was not preceded by a graceful exit
  // notification and that have not reconnected since.
  std::set<SwitchID> ungracefullyDisconnectedSwitches_;
  std::condition_variable hwSwitchConnectedCV_;
  std::mutex hwSwitchConnectedMutex_;
  bool connectionWaitCancelled_{false};
  SwSwitch* sw_;
  ExitForWarmBootFn exitForWarmBoot_;
  std::atomic<bool> exitingForWarmBootAfterGracefulHwExits_{false};
};
} // namespace facebook::fboss
