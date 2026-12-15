/*
 *  Copyright (c) 2004-present, Facebook, Inc.
 *  All rights reserved.
 *
 *  This source code is licensed under the BSD-style license found in the
 *  LICENSE file in the root directory of this source tree. An additional grant
 *  of patent rights can be found in the PATENTS file in the same directory.
 *
 */

#include "fboss/agent/hw/sai/fake/FakeSaiCounter.h"

#include "fboss/agent/hw/sai/fake/FakeSai.h"
#include "fboss/agent/hw/sai/fake/FakeSaiPipeline.h"

extern "C" {
#include "fboss/agent/hw/sai/api/fake/saifakeextensions.h"
}

using facebook::fboss::FakeCounter;
using facebook::fboss::FakeSai;

sai_status_t set_counter_attribute_fn(
    sai_object_id_t id,
    const sai_attribute_t* attr) {
  if (!attr) {
    return SAI_STATUS_INVALID_PARAMETER;
  }
  auto& counterManager = FakeSai::getInstance()->counterManager;
  auto& counter = counterManager.get(id);
  switch (attr->id) {
    case SAI_COUNTER_ATTR_TYPE:
      counter.setType(static_cast<sai_counter_type_t>(attr->value.s32));
      break;
#if SAI_API_VERSION >= SAI_VERSION(1, 10, 0)
    case SAI_COUNTER_ATTR_LABEL:
      counter.setLabel(attr);
      break;
    case SAI_COUNTER_ATTR_EXT_LABEL_EXTENDED:
      counter.setLabelExtended(attr);
      break;
#endif
    default:
      return SAI_STATUS_INVALID_PARAMETER;
  }
  return SAI_STATUS_SUCCESS;
}

sai_status_t get_counter_attribute_fn(
    sai_object_id_t counter_id,
    uint32_t attr_count,
    sai_attribute_t* attr) {
  auto fs = FakeSai::getInstance();
  const auto& counter = fs->counterManager.get(counter_id);
  for (int i = 0; i < attr_count; ++i) {
    switch (attr[i].id) {
      case SAI_COUNTER_ATTR_TYPE:
        attr[i].value.u32 = counter.getType();
        break;
#if SAI_API_VERSION >= SAI_VERSION(1, 10, 0)
      case SAI_COUNTER_ATTR_LABEL:
        counter.getLabel(&attr[i]);
        break;
      case SAI_COUNTER_ATTR_EXT_LABEL_EXTENDED: {
        auto status = counter.getLabelExtended(&attr[i]);
        if (status != SAI_STATUS_SUCCESS) {
          return status;
        }
        break;
      }
#endif
      default:
        return SAI_STATUS_INVALID_PARAMETER;
    }
  }
  return SAI_STATUS_SUCCESS;
}

sai_status_t create_counter_fn(
    sai_object_id_t* id,
    sai_object_id_t /*switch_id*/,
    uint32_t attr_count,
    const sai_attribute_t* attr_list) {
  auto fs = FakeSai::getInstance();
  *id = fs->counterManager.create();
  for (int i = 0; i < attr_count; ++i) {
    set_counter_attribute_fn(*id, &attr_list[i]);
  }
  return SAI_STATUS_SUCCESS;
}

sai_status_t remove_counter_fn(sai_object_id_t counter_id) {
  auto fs = FakeSai::getInstance();
  fs->counterManager.remove(counter_id);
  return SAI_STATUS_SUCCESS;
}

namespace {
uint64_t* pipelineCounter(sai_object_id_t counterId, sai_stat_id_t id) {
  auto fs = FakeSai::getInstance();
  if (!fs->dataplaneEnabled) {
    return nullptr;
  }
  auto& counters = fs->pipeline->counterStats(counterId);
  switch (id) {
    case SAI_COUNTER_STAT_PACKETS:
      return &counters.packets;
    case SAI_COUNTER_STAT_BYTES:
      return &counters.bytes;
    default:
      return nullptr;
  }
}
} // namespace

// Counters come from the dataplane when it is enabled and are 0 otherwise.
sai_status_t get_counter_stats_ext_fn(
    sai_object_id_t counter_id,
    uint32_t number_of_counters,
    const sai_stat_id_t* counter_ids,
    sai_stats_mode_t mode,
    uint64_t* counters) {
  for (uint32_t i = 0; i < number_of_counters; ++i) {
    counters[i] = 0;
    if (auto* counter = pipelineCounter(counter_id, counter_ids[i])) {
      counters[i] = *counter;
      if (mode == SAI_STATS_MODE_READ_AND_CLEAR) {
        *counter = 0;
      }
    }
  }
  return SAI_STATUS_SUCCESS;
}

sai_status_t get_counter_stats_fn(
    sai_object_id_t counter_id,
    uint32_t number_of_counters,
    const sai_stat_id_t* counter_ids,
    uint64_t* counters) {
  return get_counter_stats_ext_fn(
      counter_id,
      number_of_counters,
      counter_ids,
      SAI_STATS_MODE_READ,
      counters);
}

sai_status_t clear_counter_stats_fn(
    sai_object_id_t counter_id,
    uint32_t number_of_counters,
    const sai_stat_id_t* counter_ids) {
  for (uint32_t i = 0; i < number_of_counters; ++i) {
    if (auto* counter = pipelineCounter(counter_id, counter_ids[i])) {
      *counter = 0;
    }
  }
  return SAI_STATUS_SUCCESS;
}

namespace facebook::fboss {

FakeCounter::FakeCounter() {}

static sai_counter_api_t _counter_api;

void populate_counter_api(sai_counter_api_t** counter_api) {
  _counter_api.create_counter = &create_counter_fn;
  _counter_api.remove_counter = &remove_counter_fn;
  _counter_api.set_counter_attribute = &set_counter_attribute_fn;
  _counter_api.get_counter_attribute = &get_counter_attribute_fn;
  _counter_api.get_counter_stats = &get_counter_stats_fn;
  _counter_api.get_counter_stats_ext = &get_counter_stats_ext_fn;
  _counter_api.clear_counter_stats = &clear_counter_stats_fn;
  *counter_api = &_counter_api;
}
} // namespace facebook::fboss
