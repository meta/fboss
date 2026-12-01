// Copyright (c) Meta Platforms, Inc. and affiliates.
/*
 *  All rights reserved.
 *
 *  This source code is licensed under the BSD-style license found in the
 *  LICENSE file in the root directory of this source tree. An additional grant
 *  of patent rights can be found in the PATENTS file in the same directory.
 *
 */

#pragma once

#include "fboss/agent/hw/sai/api/PolicerApi.h"
#include "fboss/agent/hw/sai/store/SaiObject.h"

#include <folly/container/F14Map.h>

#include <memory>
#include <string>

namespace facebook::fboss {

class Policer;
class SaiStore;

using SaiPolicer = SaiObject<SaiPolicerTraits>;

struct SaiPolicerHandle {
  std::shared_ptr<SaiPolicer> policer;
};

class SaiPolicerManager {
 public:
  explicit SaiPolicerManager(SaiStore* saiStore);

  void addPolicer(const std::shared_ptr<Policer>& policer);
  void changePolicer(
      const std::shared_ptr<Policer>& oldPolicer,
      const std::shared_ptr<Policer>& newPolicer);
  void removePolicer(const std::shared_ptr<Policer>& policer);
  const SaiPolicerHandle* FOLLY_NULLABLE
  getPolicerHandle(const std::string& label) const;

 private:
  std::shared_ptr<SaiPolicer> programPolicer(const Policer& policer);

  SaiStore* saiStore_;
  folly::F14FastMap<std::string, SaiPolicerHandle> handles_;
};

} // namespace facebook::fboss
