// Copyright (c) Meta Platforms, Inc. and affiliates.
/*
 *  All rights reserved.
 *
 *  This source code is licensed under the BSD-style license found in the
 *  LICENSE file in the root directory of this source tree. An additional grant
 *  of patent rights can be found in the PATENTS file in the same directory.
 *
 */

#include "fboss/agent/hw/sai/switch/SaiPolicerManager.h"

#include "fboss/agent/FbossError.h"
#include "fboss/agent/hw/sai/store/SaiStore.h"
#include "fboss/agent/state/Policer.h"

#include <algorithm>

namespace facebook::fboss {

SaiPolicerManager::SaiPolicerManager(SaiStore* saiStore)
    : saiStore_(saiStore) {}

std::shared_ptr<SaiPolicer> SaiPolicerManager::programPolicer(
    const Policer& policer) {
#if SAI_API_VERSION >= SAI_VERSION(1, 16, 0)
  // State deserialization can bypass the validating constructor.
  policer.validate();
  const auto label = policer.getLabel();
  SaiCharArray32 saiLabel{};
  std::copy(label.begin(), label.end(), saiLabel.begin());
  SaiPolicerTraits::CreateAttributes attributes{
      policer.getMeterType() == cfg::PolicerMeterType::PACKETS
          ? SAI_METER_TYPE_PACKETS
          : SAI_METER_TYPE_BYTES,
      SAI_POLICER_MODE_SR_TCM,
      SAI_POLICER_COLOR_SOURCE_AWARE,
      static_cast<uint64_t>(policer.getCommittedInformationRate()),
      static_cast<uint64_t>(policer.getCommittedBurstSize()),
      0,
      SAI_PACKET_ACTION_FORWARD,
      SAI_PACKET_ACTION_DROP,
      SAI_PACKET_ACTION_DROP,
      saiLabel};
  return saiStore_->get<SaiPolicerTraits>().setObject(attributes, attributes);
#else
  throw FbossError(
      "Named policer ", policer.getLabel(), " requires SAI 1.16 or later");
#endif
}

void SaiPolicerManager::addPolicer(const std::shared_ptr<Policer>& policer) {
  auto label = policer->getLabel();
  if (handles_.contains(label)) {
    throw FbossError("Policer already exists: ", label);
  }
  handles_.emplace(
      std::move(label), SaiPolicerHandle{programPolicer(*policer)});
}

void SaiPolicerManager::changePolicer(
    const std::shared_ptr<Policer>& oldPolicer,
    const std::shared_ptr<Policer>& newPolicer) {
  const auto label = oldPolicer->getLabel();
  auto it = handles_.find(label);
  if (it == handles_.end()) {
    throw FbossError("Policer does not exist: ", label);
  }
  if (label != newPolicer->getLabel()) {
    addPolicer(newPolicer);
    removePolicer(oldPolicer);
    return;
  }
  it->second = SaiPolicerHandle{programPolicer(*newPolicer)};
}

void SaiPolicerManager::removePolicer(const std::shared_ptr<Policer>& policer) {
  const auto label = policer->getLabel();
  if (!handles_.erase(label)) {
    throw FbossError("Policer does not exist: ", label);
  }
}

const SaiPolicerHandle* FOLLY_NULLABLE
SaiPolicerManager::getPolicerHandle(const std::string& label) const {
  const auto it = handles_.find(label);
  return it == handles_.end() ? nullptr : &it->second;
}

} // namespace facebook::fboss
