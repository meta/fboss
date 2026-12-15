// Copyright 2004-present Facebook. All Rights Reserved.

#pragma once

#include "fboss/agent/hw/sai/fake/FakeManager.h"

#include <folly/IPAddressV4.h>
#include <folly/IPAddressV6.h>
#include <folly/MacAddress.h>

extern "C" {
#include <sai.h>
}

namespace facebook::fboss {

struct FakeLagMember {
  FakeLagMember(
      sai_object_id_t lagId,
      sai_object_id_t portId,
      bool egressDisable)
      : lagId_(lagId), portId_(portId), egressDisable_(egressDisable) {}
  sai_object_id_t lagId_;
  sai_object_id_t portId_;
  sai_object_id_t id;
  bool egressDisable_;
};

using FakeLagMemberManager = FakeManager<
    sai_object_id_t,
    FakeLagMember,
    fakeOidBase(SAI_OBJECT_TYPE_LAG_MEMBER)>;

struct FakeLag {
  sai_object_id_t id;
  std::array<char, 32> label;
  uint16_t vlan;
  FakeLagMemberManager& fm() {
    return fm_;
  }
  const FakeLagMemberManager& fm() const {
    return fm_;
  }
  FakeLagMemberManager fm_;
};

using FakeLagManager = FakeManagerWithMembers<
    FakeLag,
    FakeLagMember,
    fakeOidBase(SAI_OBJECT_TYPE_LAG)>;

void populate_lag_api(sai_lag_api_t** lag_api);

} // namespace facebook::fboss
