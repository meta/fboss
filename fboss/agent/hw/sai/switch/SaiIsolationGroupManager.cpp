// Copyright (c) Meta Platforms, Inc. and affiliates.

#include "fboss/agent/hw/sai/switch/SaiIsolationGroupManager.h"

#include "fboss/agent/FbossError.h"
#include "fboss/agent/hw/sai/store/SaiStore.h"
#include "fboss/agent/hw/sai/switch/SaiManagerTable.h"
#include "fboss/agent/hw/sai/switch/SaiPortManager.h"

#include <set>

namespace facebook::fboss {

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
