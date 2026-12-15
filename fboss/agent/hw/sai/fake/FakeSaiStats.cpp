// Copyright (c) Meta Platforms, Inc. and affiliates.
//
// This source code is licensed under the BSD-style license found in the
// LICENSE file in the root directory of this source tree.
#include "fboss/agent/hw/sai/fake/FakeSaiStats.h"

namespace facebook::fboss {

uint64_t FakeSaiStats::get(sai_object_id_t oid, sai_stat_id_t id) const {
  auto objectIt = counters_.find(oid);
  if (objectIt == counters_.end()) {
    return 0;
  }
  auto it = objectIt->second.find(id);
  return it == objectIt->second.end() ? 0 : it->second;
}

void FakeSaiStats::read(
    sai_object_id_t oid,
    uint32_t count,
    const sai_stat_id_t* ids,
    sai_stats_mode_t mode,
    uint64_t* values) {
  for (uint32_t i = 0; i < count; ++i) {
    values[i] = get(oid, ids[i]);
  }
  if (mode == SAI_STATS_MODE_READ_AND_CLEAR) {
    clear(oid, count, ids);
  }
}

void FakeSaiStats::clear(
    sai_object_id_t oid,
    uint32_t count,
    const sai_stat_id_t* ids) {
  auto objectIt = counters_.find(oid);
  if (objectIt == counters_.end()) {
    return;
  }
  for (uint32_t i = 0; i < count; ++i) {
    objectIt->second.erase(ids[i]);
  }
}

} // namespace facebook::fboss
