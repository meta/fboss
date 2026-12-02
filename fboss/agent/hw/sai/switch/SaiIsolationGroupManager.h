// Copyright (c) Meta Platforms, Inc. and affiliates.

#pragma once

#include "fboss/agent/hw/sai/api/IsolationGroupApi.h"
#include "fboss/agent/hw/sai/store/SaiObject.h"
#include "fboss/agent/state/IsolationGroup.h"
#include "fboss/agent/types.h"

#include <folly/CppAttributes.h>
#include <folly/container/F14Map.h>

#include <memory>
#include <string>

namespace facebook::fboss {

class SaiManagerTable;
class Port;
class SaiPlatform;
class SaiStore;

using SaiIsolationGroup = SaiObject<SaiIsolationGroupTraits>;
using SaiIsolationGroupMember = SaiObject<SaiIsolationGroupMemberTraits>;

struct SaiIsolationGroupHandle {
  std::shared_ptr<SaiIsolationGroup> isolationGroup;
  /*
   * Keyed by PortID rather than the port's oid: removing a member must not
   * depend on the port handle still existing, since a port being deleted is
   * dropped from the group in the same config change and the two deltas are
   * not ordered relative to each other.
   */
  std::map<PortID, std::shared_ptr<SaiIsolationGroupMember>> members;
};

/*
 * Owns the SAI isolation group objects and their members. A group is bound to
 * an ingress port by SaiPortManager, which asks this manager for the group's
 * oid by name.
 *
 * The group object is keyed on the FBOSS group name, so its oid is stable
 * across membership changes: adding or removing a member creates or destroys a
 * member object without disturbing any port already bound to the group.
 */
class SaiIsolationGroupManager {
 public:
  SaiIsolationGroupManager(
      SaiStore* saiStore,
      SaiManagerTable* managerTable,
      SaiPlatform* platform)
      : saiStore_(saiStore), managerTable_(managerTable), platform_(platform) {}

  ~SaiIsolationGroupManager() = default;
  SaiIsolationGroupManager(const SaiIsolationGroupManager&) = delete;
  SaiIsolationGroupManager& operator=(const SaiIsolationGroupManager&) = delete;
  SaiIsolationGroupManager(SaiIsolationGroupManager&&) = delete;
  SaiIsolationGroupManager& operator=(SaiIsolationGroupManager&&) = delete;

  void addIsolationGroup(const std::shared_ptr<IsolationGroup>& group);
  void removeIsolationGroup(const std::shared_ptr<IsolationGroup>& group);
  void changeIsolationGroup(
      const std::shared_ptr<IsolationGroup>& oldGroup,
      const std::shared_ptr<IsolationGroup>& newGroup);
  // Drop a port that is about to be removed from every group it is a member
  // of, since the SDK cannot remove a port that a member still points at.
  void removePortFromGroups(const std::shared_ptr<Port>& removedPort);

  SaiIsolationGroupHandle* FOLLY_NULLABLE
  getIsolationGroupHandleIf(const std::string& name) const;
  SaiIsolationGroupHandle* getIsolationGroupHandle(
      const std::string& name) const;

 private:
  void addMember(SaiIsolationGroupHandle* handle, PortID memberPort);
  void removeMember(SaiIsolationGroupHandle* handle, PortID memberPort);

  SaiStore* saiStore_;
  SaiManagerTable* managerTable_;
  SaiPlatform* platform_;
  folly::F14FastMap<std::string, std::unique_ptr<SaiIsolationGroupHandle>>
      handles_;
};

} // namespace facebook::fboss
