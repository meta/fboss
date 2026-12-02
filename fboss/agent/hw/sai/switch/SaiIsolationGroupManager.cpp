// Copyright (c) Meta Platforms, Inc. and affiliates.

#include "fboss/agent/hw/sai/switch/SaiIsolationGroupManager.h"

#include "fboss/agent/FbossError.h"
#include "fboss/agent/hw/sai/store/SaiStore.h"
#include "fboss/agent/hw/sai/switch/SaiManagerTable.h"
#include "fboss/agent/hw/sai/switch/SaiPortManager.h"
#include "fboss/agent/state/Port.h"

#include <folly/logging/xlog.h>

#include <set>

namespace facebook::fboss {

void SaiIsolationGroupManager::addIsolationGroup(
    const std::shared_ptr<IsolationGroup>& group) {
  const auto& name = group->getID();
  if (handles_.find(name) != handles_.end()) {
    throw FbossError("Attempted to add a duplicate isolation group: ", name);
  }

  auto handle = std::make_unique<SaiIsolationGroupHandle>();
  SaiIsolationGroupTraits::AdapterHostKey adapterHostKey{name};
  SaiIsolationGroupTraits::CreateAttributes attributes{
      static_cast<sai_int32_t>(SAI_ISOLATION_GROUP_TYPE_PORT)};
  auto& store = saiStore_->get<SaiIsolationGroupTraits>();
  handle->isolationGroup = store.setObject(adapterHostKey, attributes);

  for (auto memberPort : group->getMemberPorts()) {
    addMember(handle.get(), PortID(memberPort));
  }
  handles_.emplace(name, std::move(handle));
  XLOG(DBG2) << "added isolation group " << name << " with "
             << group->getMemberPorts().size() << " member(s)";
}

void SaiIsolationGroupManager::removeIsolationGroup(
    const std::shared_ptr<IsolationGroup>& group) {
  const auto& name = group->getID();
  auto itr = handles_.find(name);
  if (itr == handles_.end()) {
    throw FbossError("Attempted to remove an unknown isolation group: ", name);
  }
  // Members must go before the group they point at.
  itr->second->members.clear();
  itr->second->isolationGroup.reset();
  handles_.erase(itr);
  XLOG(DBG2) << "removed isolation group " << name;
}

void SaiIsolationGroupManager::changeIsolationGroup(
    const std::shared_ptr<IsolationGroup>& oldGroup,
    const std::shared_ptr<IsolationGroup>& newGroup) {
  auto handle = getIsolationGroupHandle(newGroup->getID());

  /*
   * Both member attributes are CREATE_ONLY, so a membership change is purely
   * add and remove. The group object itself is untouched, which is the point
   * of keying it on the name: ports bound to it keep pointing at the same oid.
   */
  const auto oldMembers = oldGroup->getMemberPorts();
  const auto newMembers = newGroup->getMemberPorts();

  // Add before removing, so a failed add leaves the old isolation in place.
  for (auto memberPort : newMembers) {
    if (!oldMembers.contains(memberPort)) {
      addMember(handle, PortID(memberPort));
    }
  }
  for (auto memberPort : oldMembers) {
    // A port removed in this same delta has already been dropped from its
    // groups, ahead of the port removal.
    if (!newMembers.contains(memberPort) &&
        handle->members.contains(PortID(memberPort))) {
      removeMember(handle, PortID(memberPort));
    }
  }
}

void SaiIsolationGroupManager::addMember(
    SaiIsolationGroupHandle* handle,
    PortID memberPort) {
  auto portHandle = managerTable_->portManager().getPortHandle(memberPort);
  if (!portHandle) {
    throw FbossError(
        "Isolation group member port does not exist: ", memberPort);
  }
  auto saiPortId = portHandle->port->adapterKey();
  auto saiGroupId = handle->isolationGroup->adapterKey();

  SaiIsolationGroupMemberTraits::AdapterHostKey adapterHostKey{
      saiGroupId, saiPortId};
  SaiIsolationGroupMemberTraits::CreateAttributes attributes{
      saiGroupId, saiPortId};
  auto& store = saiStore_->get<SaiIsolationGroupMemberTraits>();
  handle->members.emplace(
      memberPort, store.setObject(adapterHostKey, attributes));
}

void SaiIsolationGroupManager::removeMember(
    SaiIsolationGroupHandle* handle,
    PortID memberPort) {
  // Deliberately does not consult SaiPortManager: see SaiIsolationGroupHandle.
  auto itr = handle->members.find(memberPort);
  if (itr == handle->members.end()) {
    throw FbossError(
        "Attempted to remove an unknown isolation group member port: ",
        memberPort);
  }
  itr->second.reset();
  handle->members.erase(itr);
}

void SaiIsolationGroupManager::removePortFromGroups(
    const std::shared_ptr<Port>& removedPort) {
  for (auto& [name, handle] : handles_) {
    if (handle->members.contains(removedPort->getID())) {
      removeMember(handle.get(), removedPort->getID());
    }
  }
}

SaiIsolationGroupHandle* FOLLY_NULLABLE
SaiIsolationGroupManager::getIsolationGroupHandleIf(
    const std::string& name) const {
  auto itr = handles_.find(name);
  if (itr == handles_.end()) {
    return nullptr;
  }
  return itr->second.get();
}

SaiIsolationGroupHandle* SaiIsolationGroupManager::getIsolationGroupHandle(
    const std::string& name) const {
  auto handle = getIsolationGroupHandleIf(name);
  if (!handle) {
    throw FbossError("Isolation group does not exist: ", name);
  }
  return handle;
}

} // namespace facebook::fboss
