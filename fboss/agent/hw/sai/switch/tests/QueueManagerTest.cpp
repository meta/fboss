/*
 *  Copyright (c) 2004-present, Facebook, Inc.
 *  All rights reserved.
 *
 *  This source code is licensed under the BSD-style license found in the
 *  LICENSE file in the root directory of this source tree. An additional grant
 *  of patent rights can be found in the PATENTS file in the same directory.
 *
 */
#include "fboss/agent/hw/HwPortFb303Stats.h"
#include "fboss/agent/hw/HwSysPortFb303Stats.h"
#include "fboss/agent/hw/sai/store/SaiStore.h"
#include "fboss/agent/hw/sai/switch/SaiPortManager.h"
#include "fboss/agent/hw/sai/switch/SaiQueueManager.h"
#include "fboss/agent/hw/sai/switch/SaiSystemPortManager.h"
#include "fboss/agent/hw/sai/switch/tests/ManagerTestBase.h"
#include "fboss/agent/state/PortQueue.h"
#include "fboss/agent/state/SwitchState.h"
#include "fboss/agent/types.h"

#include <string>

#include <fmt/format.h>
#include <gtest/gtest.h>

using namespace facebook::fboss;

class QueueManagerTest : public ManagerTestBase {
 public:
  void SetUp() override {
    setupStage = SetupStage::PORT | SetupStage::QUEUE | SetupStage::SYSTEM_PORT;
    ManagerTestBase::SetUp();
  }

  SaiQueueConfig makeSaiQueueConfig(
      cfg::StreamType streamType,
      uint8_t queueId) {
    return std::make_pair(queueId, streamType);
  }

  Port* getPort11() {
    static std::shared_ptr<Port> port{};
    if (!port) {
      state::PortFields portFields;
      portFields.portId() = 11;
      portFields.portName() = folly::to<std::string>("p11");
      port = std::make_shared<Port>(std::move(portFields));
    }
    return port.get();
  }

  void checkQueue(
      const SaiQueueHandles& queueHandles,
      PortSaiId saiPortId,
      cfg::StreamType streamType,
      std::vector<uint8_t>& queueIds) {
    auto& queueApi = saiApiTable->queueApi();
    for (auto queueId : queueIds) {
      auto saiQueueConfig = makeSaiQueueConfig(streamType, queueId);
      auto queueHandle = queueHandles.find(saiQueueConfig);
      EXPECT_TRUE(queueHandle != queueHandles.end());
      QueueSaiId queueSaiId = queueHandle->second->queue->adapterKey();
      SaiQueueTraits::Attributes::Type type;
      auto gotType = queueApi.getAttribute(queueSaiId, type);
      SaiQueueTraits::Attributes::Port port;
      auto gotPort = queueApi.getAttribute(queueSaiId, port);
      SaiQueueTraits::Attributes::Index queueIndex;
      auto gotQueueId = queueApi.getAttribute(queueSaiId, queueIndex);
      auto expectedType = streamType == cfg::StreamType::UNICAST
          ? SAI_QUEUE_TYPE_UNICAST
          : SAI_QUEUE_TYPE_MULTICAST;
      EXPECT_EQ(gotType, expectedType);
      EXPECT_EQ(gotPort, saiPortId);
      EXPECT_EQ(gotQueueId, queueId);
    }
  }

  void compareQueueHandles(
      const SaiQueueHandles& queueHandles1,
      const SaiQueueHandles& queueHandles2) {
    EXPECT_EQ(queueHandles1.size(), queueHandles2.size());
    EXPECT_NE(queueHandles1.size(), 0);
    EXPECT_NE(queueHandles2.size(), 0);
    for (auto& queueHandle1 : queueHandles1) {
      auto queueHandle2 = queueHandles2.find(queueHandle1.first);
      EXPECT_TRUE(queueHandle2 != queueHandles2.end());
      EXPECT_EQ(queueHandle1.second->queue, queueHandle2->second->queue);
    }
  }
  SystemPortID firstSysPortId() const {
    return SystemPortID(
        kSysPortOffset + testInterfaces[0].remoteHosts[0].port.id);
  }
  std::shared_ptr<SystemPort> firstSysPort() const {
    return programmedState->getSystemPorts()->getNode(firstSysPortId());
  }
  std::vector<int> voqIds(SystemPortID sysPortId) const {
    std::vector<int> voqs;
    auto sysPort = programmedState->getSystemPorts()->getNode(sysPortId);
    if (sysPort->getQosPolicy()) {
      for (const auto& queue : std::as_const(*sysPort->getPortQueues())) {
        voqs.push_back(queue->getID());
      }
    }
    return voqs;
  }
  std::vector<int> voqIds() const {
    return voqIds(firstSysPortId());
  }
};

enum class ExpectExport { NO_EXPORT, EXPORT };

TEST_F(QueueManagerTest, loadQueue) {
  auto portHandle = saiManagerTable->portManager().getPortHandle(PortID(11));
  PortSaiId portSaiId = portHandle->port->adapterKey();
  auto streamType = cfg::StreamType::UNICAST;
  std::vector<uint8_t> queueIds = {4};
  auto queueConfig = makeQueueConfig({queueIds});
  auto queueSaiIds = getPortQueueSaiIds(portHandle);
  auto queueHandles = saiManagerTable->queueManager().loadQueues(queueSaiIds);
  saiManagerTable->queueManager().ensurePortQueueConfig(
      portSaiId, queueHandles, queueConfig, getPort11());
  checkQueue(queueHandles, portSaiId, streamType, {queueIds});
}

TEST_F(QueueManagerTest, loadDuplicateQueue) {
  auto portHandle = saiManagerTable->portManager().getPortHandle(PortID(11));
  PortSaiId portSaiId = portHandle->port->adapterKey();
  auto streamType = cfg::StreamType::UNICAST;
  std::vector<uint8_t> queueIds = {4};
  auto queueConfig = makeQueueConfig({queueIds});
  auto queueSaiIds = getPortQueueSaiIds(portHandle);
  auto queueHandles1 = saiManagerTable->queueManager().loadQueues(queueSaiIds);
  saiManagerTable->queueManager().ensurePortQueueConfig(
      portSaiId, queueHandles1, queueConfig, getPort11());
  checkQueue(queueHandles1, portSaiId, streamType, {queueIds});
  auto queueHandles2 = saiManagerTable->queueManager().loadQueues(queueSaiIds);
  saiManagerTable->queueManager().ensurePortQueueConfig(
      portSaiId, queueHandles2, queueConfig, getPort11());
  checkQueue(queueHandles2, portSaiId, streamType, {queueIds});
  compareQueueHandles(queueHandles1, queueHandles2);
}

TEST_F(QueueManagerTest, loadMultipleQueues) {
  auto portHandle = saiManagerTable->portManager().getPortHandle(PortID(11));
  PortSaiId portSaiId = portHandle->port->adapterKey();
  auto streamType = cfg::StreamType::UNICAST;
  std::vector<uint8_t> queueIds = {1, 2, 3, 4};
  auto queueConfig = makeQueueConfig({queueIds});
  auto queueSaiIds = getPortQueueSaiIds(portHandle);
  auto queueHandles = saiManagerTable->queueManager().loadQueues(queueSaiIds);
  saiManagerTable->queueManager().ensurePortQueueConfig(
      portSaiId, queueHandles, queueConfig, getPort11());
  checkQueue(queueHandles, portSaiId, streamType, {queueIds});
}

TEST_F(QueueManagerTest, removeQueues) {
  auto portHandle = saiManagerTable->portManager().getPortHandle(PortID(11));
  PortSaiId portSaiId = portHandle->port->adapterKey();
  auto streamType = cfg::StreamType::UNICAST;
  std::vector<uint8_t> queueIds = {1, 2, 3, 4};
  auto queueConfig = makeQueueConfig({queueIds});
  auto queueSaiIds = getPortQueueSaiIds(portHandle);
  {
    auto queueHandles = saiManagerTable->queueManager().loadQueues(queueSaiIds);
    saiManagerTable->queueManager().ensurePortQueueConfig(
        portSaiId, queueHandles, queueConfig, getPort11());
    checkQueue(queueHandles, portSaiId, streamType, {queueIds});
  }
  // Queues will not be unloaded till the ports are deleted.
  for (auto queueId : queueIds) {
    auto saiQueueConfig = makeSaiQueueConfig(cfg::StreamType::UNICAST, queueId);
    auto queueHandle = saiManagerTable->portManager().getQueueHandle(
        PortID(11), saiQueueConfig);
    EXPECT_TRUE(queueHandle);
  }
}

TEST_F(QueueManagerTest, checkNonExistentQueues) {
  auto portHandle = saiManagerTable->portManager().getPortHandle(PortID(11));
  PortSaiId portSaiId = portHandle->port->adapterKey();
  auto streamType = cfg::StreamType::UNICAST;
  std::vector<uint8_t> queueIds = {1, 2, 3, 4};
  std::vector<uint8_t> nonExistentQueueIds = {8, 10};
  auto queueConfig = makeQueueConfig({queueIds});
  auto queueSaiIds = getPortQueueSaiIds(portHandle);
  auto queueHandles = saiManagerTable->queueManager().loadQueues(queueSaiIds);
  saiManagerTable->queueManager().ensurePortQueueConfig(
      portSaiId, queueHandles, queueConfig, getPort11());
  checkQueue(queueHandles, portSaiId, streamType, {queueIds});
  for (auto queueId : nonExistentQueueIds) {
    auto saiQueueConfig = makeSaiQueueConfig(cfg::StreamType::UNICAST, queueId);
    auto queueHandle = saiManagerTable->portManager().getQueueHandle(
        PortID(11), saiQueueConfig);
    EXPECT_FALSE(queueHandle);
  }
}

TEST_F(QueueManagerTest, getNonExistentQueues) {
  auto portHandle = saiManagerTable->portManager().getPortHandle(PortID(11));
  PortSaiId portSaiId = portHandle->port->adapterKey();
  auto streamType = cfg::StreamType::UNICAST;
  std::vector<uint8_t> queueIds = {1, 2, 3, 4};
  std::vector<uint8_t> nonExistentQueueIds = {8, 10};
  auto queueConfig = makeQueueConfig({queueIds});
  auto queueSaiIds = getPortQueueSaiIds(portHandle);
  auto queueHandles = saiManagerTable->queueManager().loadQueues(queueSaiIds);
  saiManagerTable->queueManager().ensurePortQueueConfig(
      portSaiId, queueHandles, queueConfig, getPort11());
  checkQueue(queueHandles, portSaiId, streamType, {queueIds});
  for (auto queueId : nonExistentQueueIds) {
    auto saiQueueConfig = makeSaiQueueConfig(cfg::StreamType::UNICAST, queueId);
    auto queueHandle = saiManagerTable->portManager().getQueueHandle(
        PortID(11), saiQueueConfig);
    EXPECT_FALSE(queueHandle);
  }
}

TEST_F(QueueManagerTest, changePortQueue) {
  auto p0 = testInterfaces[0].remoteHosts[0].port;
  std::shared_ptr<Port> oldPort = makePort(p0);
  auto streamType = cfg::StreamType::UNICAST;
  std::vector<uint8_t> queueIds = {1, 3, 5};
  auto queueConfig = makeQueueConfig({queueIds});
  auto newPort = oldPort->clone();
  newPort->resetPortQueues(queueConfig);
  saiManagerTable->portManager().changePort(oldPort, newPort);

  auto newNewPort = newPort->clone();
  std::vector<uint8_t> newQueueIds = {3, 4, 5, 6};
  auto newQueueConfig = makeQueueConfig({newQueueIds});
  newNewPort->resetPortQueues(newQueueConfig);
  saiManagerTable->portManager().changePort(newPort, newNewPort);

  auto portHandle =
      saiManagerTable->portManager().getPortHandle(newNewPort->getID());
  PortSaiId portSaiId = portHandle->port->adapterKey();

  checkQueue(portHandle->queues, portSaiId, streamType, {newQueueIds});
}

template <typename PortStats>
void checkCounterExportAndValue(
    const std::string& portName,
    int queueId,
    const std::string& queueName,
    ExpectExport expectExport,
    const PortStats* portStat) {
  for (auto statKey : PortStats("dummy").kQueueMonotonicCounterStatKeys()) {
    switch (expectExport) {
      case ExpectExport::EXPORT:
        EXPECT_TRUE(
            facebook::fbData->getStatMap()->contains(
                PortStats::statName(statKey, portName, queueId, queueName)));
        EXPECT_EQ(
            portStat->getCounterLastIncrement(
                PortStats::statName(statKey, portName, queueId, queueName)),
            0);
        break;
      case ExpectExport::NO_EXPORT:
        EXPECT_FALSE(
            facebook::fbData->getStatMap()->contains(
                PortStats::statName(statKey, portName, queueId, queueName)));
        break;
    }
  }
}

template <typename PortStats>
void checkCounterExportAndValue(
    const std::string& portName,
    const QueueConfig& queueConfig,
    ExpectExport expectExport,
    const PortStats* portStat) {
  for (const auto& portQueue : queueConfig) {
    checkCounterExportAndValue(
        portName,
        portQueue->getID(),
        *portQueue->getName(),
        expectExport,
        portStat);
  }
}

template <typename PortStats>
void checkCounterExportAndValue(
    const std::string& portName,
    const std::vector<int>& queueIds,
    ExpectExport expectExport,
    const PortStats* portStat) {
  for (auto queueId : queueIds) {
    checkCounterExportAndValue(
        portName,
        queueId,
        folly::to<std::string>("queue", queueId),
        expectExport,
        portStat);
  }
}

TEST_F(QueueManagerTest, addPortQueueAndCheckStats) {
  auto p0 = testInterfaces[0].remoteHosts[0].port;
  std::shared_ptr<Port> swPort = makePort(p0);
  auto newPort = swPort->clone();
  std::vector<uint8_t> queueIds = {1, 2, 3, 4};
  auto queueConfig = makeQueueConfig({queueIds});
  newPort->resetPortQueues(queueConfig);
  saiManagerTable->portManager().changePort(swPort, newPort);
  saiManagerTable->portManager().updateStats(newPort->getID());
  auto portStat =
      saiManagerTable->portManager().getLastPortStat(swPort->getID());
  checkCounterExportAndValue(
      swPort->getName(), queueConfig, ExpectExport::EXPORT, portStat);
}

TEST_F(QueueManagerTest, checkSysPortVoqStats) {
  auto sysPort = firstSysPort();
  saiManagerTable->systemPortManager().updateStats(
      sysPort->getID(), true /* updateWatermarks */, true /* updateVoqStats */);
  auto portStat =
      saiManagerTable->systemPortManager().getLastPortStats(sysPort->getID());
  checkCounterExportAndValue(
      sysPort->getName(),
      voqIds(sysPort->getID()),
      ExpectExport::EXPORT,
      portStat);
}

TEST_F(QueueManagerTest, changeSysPortAndCheckVoqStats) {
  auto sysPort = firstSysPort();
  auto newSysPort = sysPort->clone();
  newSysPort->setName(fmt::format("new_{}", sysPort->getName()));
  saiManagerTable->systemPortManager().changeSystemPort(sysPort, newSysPort);
  saiManagerTable->systemPortManager().updateStats(
      newSysPort->getID(),
      true /* updateWatermarks */,
      true /* updateVoqStats */);
  auto portStat = saiManagerTable->systemPortManager().getLastPortStats(
      newSysPort->getID());
  checkCounterExportAndValue(
      newSysPort->getName(),
      voqIds(newSysPort->getID()),
      ExpectExport::EXPORT,
      portStat);
}

TEST_F(QueueManagerTest, removeSysPortAndCheckVoqStats) {
  auto sysPort = firstSysPort();
  saiManagerTable->systemPortManager().removeSystemPort(sysPort);
  EXPECT_EQ(
      saiManagerTable->systemPortManager().getLastPortStats(firstSysPortId()),
      nullptr);
}

TEST_F(QueueManagerTest, changeSysPortVoQsAndCheckVoqStats) {
  auto sysPort = firstSysPort();
  auto oldVoqs = voqIds(firstSysPortId());
  auto newSysPort = sysPort->clone();
  newSysPort->setNumVoqs(sysPort->getNumVoqs() - 1);
  auto newVoqs = oldVoqs;
  newVoqs.pop_back();
  std::vector<uint8_t> queueIds;
  std::transform(
      newVoqs.begin(),
      newVoqs.end(),
      std::back_inserter(queueIds),
      [](const int queueId) { return static_cast<uint8_t>(queueId); });
  newSysPort->resetPortQueues(makeQueueConfig(queueIds));
  saiManagerTable->systemPortManager().changeSystemPort(sysPort, newSysPort);
  saiManagerTable->systemPortManager().updateStats(
      newSysPort->getID(),
      true /* updateWatermarks */,
      true /* updateVoqStats */);
  auto portStat = saiManagerTable->systemPortManager().getLastPortStats(
      newSysPort->getID());
  checkCounterExportAndValue(
      newSysPort->getName(), newVoqs, ExpectExport::EXPORT, portStat);

  // Stats for removed voqs should no longer show up
  checkCounterExportAndValue(
      newSysPort->getName(),
      {oldVoqs.back()},
      ExpectExport::NO_EXPORT,
      portStat);
}

TEST_F(QueueManagerTest, removePortQueueAndCheckQueueStats) {
  auto p0 = testInterfaces[0].remoteHosts[0].port;
  std::shared_ptr<Port> oldPort = makePort(p0);
  auto newPort = oldPort->clone();
  std::vector<uint8_t> queueIds = {1, 2, 3, 4};
  auto queueConfig = makeQueueConfig({queueIds});
  newPort->resetPortQueues(queueConfig);
  saiManagerTable->portManager().changePort(oldPort, newPort);
  newPort->publish();
  auto newNewPort = newPort->clone();
  std::vector<uint8_t> newQueueIds = {1, 2};
  auto newQueueConfig = makeQueueConfig({newQueueIds});
  newNewPort->resetPortQueues(newQueueConfig);
  saiManagerTable->portManager().changePort(newPort, newNewPort);
  saiManagerTable->portManager().updateStats(newPort->getID());
  auto portStat =
      saiManagerTable->portManager().getLastPortStat(newPort->getID());
  checkCounterExportAndValue(
      newNewPort->getName(), newQueueConfig, ExpectExport::EXPORT, portStat);
  checkCounterExportAndValue(
      newNewPort->getName(), {3, 4}, ExpectExport::NO_EXPORT, portStat);
}

TEST_F(QueueManagerTest, changePortQueueNameAndCheckStats) {
  auto p0 = testInterfaces[0].remoteHosts[0].port;
  std::shared_ptr<Port> oldPort = makePort(p0);
  auto newPort = oldPort->clone();
  std::vector<uint8_t> queueIds = {1};
  auto queueConfig = makeQueueConfig({queueIds});
  newPort->resetPortQueues(queueConfig);
  saiManagerTable->portManager().changePort(oldPort, newPort);
  saiManagerTable->portManager().updateStats(newPort->getID());
  auto newNewPort = newPort->clone();
  queueConfig[0]->setName("portQueue");
  newNewPort->resetPortQueues(queueConfig);
  saiManagerTable->portManager().changePort(newPort, newNewPort);
  auto portStat =
      saiManagerTable->portManager().getLastPortStat(newNewPort->getID());
  checkCounterExportAndValue(
      newNewPort->getName(), 1, "portQueue", ExpectExport::EXPORT, portStat);
  checkCounterExportAndValue(
      newNewPort->getName(), 1, "queue", ExpectExport::NO_EXPORT, portStat);
}

TEST_F(QueueManagerTest, changePortNameAndCheckStats) {
  auto p0 = testInterfaces[0].remoteHosts[0].port;
  std::shared_ptr<Port> oldPort = makePort(p0);
  auto newPort = oldPort->clone();
  std::vector<uint8_t> queueIds = {1};
  auto queueConfig = makeQueueConfig({queueIds});
  newPort->resetPortQueues(queueConfig);
  saiManagerTable->portManager().changePort(oldPort, newPort);
  auto newNewPort = newPort->clone();
  newNewPort->setName("eth1/1/1");
  saiManagerTable->portManager().changePort(newPort, newNewPort);
  saiManagerTable->portManager().updateStats(newPort->getID());
  auto portStat =
      saiManagerTable->portManager().getLastPortStat(newNewPort->getID());
  checkCounterExportAndValue(
      newNewPort->getName(), queueConfig, ExpectExport::EXPORT, portStat);
  checkCounterExportAndValue(
      newPort->getName(), queueConfig, ExpectExport::NO_EXPORT, portStat);
}

TEST_F(QueueManagerTest, portDisableStopsCounterExport) {
  auto p0 = testInterfaces[0].remoteHosts[0].port;
  std::shared_ptr<Port> oldPort = makePort(p0);
  CHECK(oldPort->isEnabled());
  auto newPort = oldPort->clone();
  std::vector<uint8_t> queueIds = {1};
  auto queueConfig = makeQueueConfig({queueIds});
  newPort->resetPortQueues(queueConfig);
  saiManagerTable->portManager().changePort(oldPort, newPort);
  auto portStat =
      saiManagerTable->portManager().getLastPortStat(newPort->getID());
  checkCounterExportAndValue(
      newPort->getName(), queueConfig, ExpectExport::EXPORT, portStat);
  auto newNewPort = newPort->clone();
  newNewPort->setAdminState(cfg::PortState::DISABLED);
  saiManagerTable->portManager().changePort(newPort, newNewPort);
  saiManagerTable->portManager().updateStats(newPort->getID());
  portStat =
      saiManagerTable->portManager().getLastPortStat(newNewPort->getID());
  EXPECT_EQ(portStat, nullptr);
  checkCounterExportAndValue(
      newNewPort->getName(), queueConfig, ExpectExport::NO_EXPORT, portStat);
}

TEST_F(QueueManagerTest, portReenableRestartsCounterExport) {
  auto p0 = testInterfaces[0].remoteHosts[0].port;
  std::shared_ptr<Port> oldPort = makePort(p0);
  CHECK(oldPort->isEnabled());
  auto newPort = oldPort->clone();
  std::vector<uint8_t> queueIds = {1};
  auto queueConfig = makeQueueConfig({queueIds});
  newPort->resetPortQueues(queueConfig);
  saiManagerTable->portManager().changePort(oldPort, newPort);
  auto portStat =
      saiManagerTable->portManager().getLastPortStat(newPort->getID());
  checkCounterExportAndValue(
      newPort->getName(), queueConfig, ExpectExport::EXPORT, portStat);
  auto newNewPort = newPort->clone();
  newNewPort->setAdminState(cfg::PortState::DISABLED);
  saiManagerTable->portManager().changePort(newPort, newNewPort);
  saiManagerTable->portManager().updateStats(newPort->getID());
  portStat =
      saiManagerTable->portManager().getLastPortStat(newNewPort->getID());
  EXPECT_EQ(portStat, nullptr);
  checkCounterExportAndValue(
      newNewPort->getName(), queueConfig, ExpectExport::NO_EXPORT, portStat);
  auto evenNewerPort = newNewPort->clone();
  evenNewerPort->setAdminState(cfg::PortState::ENABLED);
  saiManagerTable->portManager().changePort(newNewPort, evenNewerPort);
  portStat =
      saiManagerTable->portManager().getLastPortStat(newNewPort->getID());
  EXPECT_NE(portStat, nullptr);
  checkCounterExportAndValue(
      evenNewerPort->getName(), queueConfig, ExpectExport::EXPORT, portStat);
}
