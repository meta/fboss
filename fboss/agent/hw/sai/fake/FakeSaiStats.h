// Copyright (c) Meta Platforms, Inc. and affiliates.
//
// This source code is licensed under the BSD-style license found in the
// LICENSE file in the root directory of this source tree.
#pragma once

#include <folly/container/F14Map.h>

#include <cstdint>

extern "C" {
#include <sai.h>
}

namespace facebook::fboss {

// Counters the fake dataplane keeps for every SAI object it counts, keyed by
// the object and a SAI stat id (or, for ACL counters, the counter attribute
// id). Counters that were never incremented read as 0, so every get_*_stats
// API can serve any id it is asked for.
class FakeSaiStats {
 public:
  void add(sai_object_id_t oid, sai_stat_id_t id, uint64_t value = 1) {
    counters_[oid][id] += value;
  }
  uint64_t get(sai_object_id_t oid, sai_stat_id_t id) const;
  // get_*_stats_ext semantics: READ_AND_CLEAR zeroes what it returns.
  void read(
      sai_object_id_t oid,
      uint32_t count,
      const sai_stat_id_t* ids,
      sai_stats_mode_t mode,
      uint64_t* values);
  void clear(sai_object_id_t oid, uint32_t count, const sai_stat_id_t* ids);
  void clear(sai_object_id_t oid, sai_stat_id_t id) {
    clear(oid, 1, &id);
  }
  void clearAll() {
    counters_.clear();
  }

 private:
  folly::F14FastMap<sai_object_id_t, folly::F14FastMap<sai_stat_id_t, uint64_t>>
      counters_;
};

} // namespace facebook::fboss
