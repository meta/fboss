/*
 *  Copyright (c) Meta Platforms, Inc. and affiliates.
 *  All rights reserved.
 *
 *  This source code is licensed under the BSD-style license found in the
 *  LICENSE file in the root directory of this source tree. An additional grant
 *  of patent rights can be found in the PATENTS file in the same directory.
 *
 */

#include "fboss/agent/test/utils/CbfcTestUtils.h"

#include "fboss/agent/test/utils/ConfigUtils.h"
#include "fboss/agent/test/utils/OlympicTestUtils.h"

namespace facebook::fboss::utility {

const std::map<int16_t, int16_t>& cbfcVcMap() {
  static const std::map<int16_t, int16_t> kVcMap{
      {kCbfcRdmaVc, kCbfcRdmaVc}, {kCbfcMonitoringVc, kCbfcMonitoringVc}};
  return kVcMap;
}

void addCbfcConfig(
    cfg::SwitchConfig& cfg,
    const std::vector<const HwAsic*>& asics,
    const std::vector<PortID>& ports) {
  cfg::PortVcConfig rdma;
  rdma.id() = kCbfcRdmaVc;
  rdma.name() = "rdma";
  rdma.senderEnable() = true;
  rdma.receiverEnable() = true;
  rdma.reservedCreditSize() = kCbfcRdmaReservedCredits;

  cfg::PortVcConfig monitoring;
  monitoring.id() = kCbfcMonitoringVc;
  monitoring.name() = "monitoring";
  monitoring.senderEnable() = true;
  monitoring.receiverEnable() = true;
  monitoring.reservedCreditSize() = kCbfcMonitoringReservedCredits;

  cfg::CbfcConfig cbfc;
  cbfc.virtualChannels() = {rdma, monitoring};
  cbfc.senderCreditLimit() = kCbfcSenderCreditLimit;
  cbfc.senderCreditSize() = kCbfcSenderCreditSize;
  cbfc.senderPacketOverhead() = kCbfcSenderPacketOverhead;
  cbfc.receiverCreditLimit() = kCbfcReceiverCreditLimit;
  cfg.cbfcConfigs() = {{kCbfcConfigName, cbfc}};

  addOlympicQosMaps(cfg, asics);
  for (auto& policy : *cfg.qosPolicies()) {
    auto& qosMap = policy.qosMap().ensure();
    qosMap.trafficClassToVcId() = cbfcVcMap();
    qosMap.queueToVcId() = cbfcVcMap();
  }

  for (const auto& portId : ports) {
    findCfgPort(cfg, portId)->cbfcConfigName() = kCbfcConfigName;
  }
}

} // namespace facebook::fboss::utility
