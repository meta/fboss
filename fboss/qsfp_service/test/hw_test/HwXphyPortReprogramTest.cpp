/*
 *  Copyright (c) 2004-present, Facebook, Inc.
 *  All rights reserved.
 *
 *  This source code is licensed under the BSD-style license found in the
 *  LICENSE file in the root directory of this source tree. An additional grant
 *  of patent rights can be found in the PATENTS file in the same directory.
 *
 */

#include "fboss/qsfp_service/test/hw_test/HwExternalPhyPortTest.h"

#include "fboss/agent/hw/sai/switch/SaiManagerTable.h"
#include "fboss/agent/hw/sai/switch/SaiPortManager.h"
#include "fboss/agent/hw/sai/switch/SaiSwitch.h"
#include "fboss/agent/state/Port.h"
#include "fboss/agent/state/SwitchState.h"
#include "fboss/lib/HwWriteBehavior.h"
#include "fboss/lib/phy/PhyManager.h"
#include "fboss/lib/phy/SaiPhyManager.h"
#include "fboss/qsfp_service/test/hw_test/HwPortUtils.h"
#include "fboss/qsfp_service/test/hw_test/HwQsfpEnsemble.h"

#include <folly/logging/xlog.h>

#include <map>
#include <optional>
#include <vector>

namespace facebook::fboss {

namespace {

using XphyPorts = std::vector<std::pair<PortID, cfg::PortProfileID>>;

std::map<PortID, state::PortFields> getPortFields(
    const std::shared_ptr<SwitchState>& state) {
  std::map<PortID, state::PortFields> fields;
  for (const auto& portMap : std::as_const(*state->getPorts())) {
    for (const auto& port : std::as_const(*portMap.second)) {
      fields.emplace(port.second->getID(), port.second->toThrift());
    }
  }
  return fields;
}

std::vector<PortID> getPortIds(
    const std::map<PortID, state::PortFields>& fields) {
  std::vector<PortID> ids;
  ids.reserve(fields.size());
  for (const auto& [portId, _] : fields) {
    ids.push_back(portId);
  }
  return ids;
}

void expectXphyStateMatchesHw(
    SaiPhyManager& saiPhyManager,
    GlobalXphyID xphyID) {
  const auto qsfpPorts = getPortFields(saiPhyManager.getXphyState(xphyID));
  const auto hwPorts =
      getPortFields(saiPhyManager.getSaiSwitch(xphyID)->getProgrammedState());
  ASSERT_EQ(getPortIds(qsfpPorts), getPortIds(hwPorts))
      << "xphy " << static_cast<int>(xphyID);
  for (const auto& [portId, fields] : hwPorts) {
    EXPECT_TRUE(qsfpPorts.at(portId) == fields)
        << "xphy " << static_cast<int>(xphyID) << " port " << portId;
  }
}

std::map<GlobalXphyID, XphyPorts> groupPortsByXphy(
    const PhyManager& phyManager,
    const XphyPorts& xphyPorts) {
  std::map<GlobalXphyID, XphyPorts> ports;
  for (const auto& portAndProfile : xphyPorts) {
    ports[phyManager.getGlobalXphyIDbyPortID(portAndProfile.first)].push_back(
        portAndProfile);
  }
  return ports;
}

struct XphyPortSaiIds {
  PortSaiId sysPort;
  PortSaiId linePort;
  PortConnectorSaiId connector;

  bool operator==(const XphyPortSaiIds&) const = default;
};

std::optional<XphyPortSaiIds> getXphyPortSaiIds(
    SaiPhyManager& saiPhyManager,
    PortID portId) {
  const auto* handle = saiPhyManager.getSaiSwitch(portId)
                           ->managerTable()
                           ->portManager()
                           .getPortHandle(portId);
  if (!handle) {
    return std::nullopt;
  }
  return XphyPortSaiIds{
      handle->sysPort->adapterKey(),
      handle->port->adapterKey(),
      handle->connector->adapterKey()};
}

std::shared_ptr<Port> getHwPort(SaiPhyManager& saiPhyManager, PortID portId) {
  return saiPhyManager.getSaiSwitch(portId)
      ->getProgrammedState()
      ->getPorts()
      ->getNodeIf(portId);
}

struct XphyPortSnapshot {
  std::optional<XphyPortSaiIds> saiIds;
  std::optional<state::PortFields> hwPort;
  std::optional<cfg::PortProfileID> profile;

  bool operator==(const XphyPortSnapshot&) const = default;
};

XphyPortSnapshot snapshotXphyPort(SaiPhyManager& saiPhyManager, PortID portId) {
  const auto hwPort = getHwPort(saiPhyManager, portId);
  return XphyPortSnapshot{
      getXphyPortSaiIds(saiPhyManager, portId),
      hwPort ? std::make_optional(hwPort->toThrift()) : std::nullopt,
      saiPhyManager.getProgrammedProfile(portId)};
}

std::map<PortID, XphyPortSnapshot> snapshotXphyPorts(
    SaiPhyManager& saiPhyManager,
    const XphyPorts& ports) {
  std::map<PortID, XphyPortSnapshot> snapshots;
  for (const auto& [portId, _] : ports) {
    snapshots.emplace(portId, snapshotXphyPort(saiPhyManager, portId));
  }
  return snapshots;
}

void expectXphyPortsUntouched(
    SaiPhyManager& saiPhyManager,
    const std::map<PortID, XphyPortSnapshot>& before) {
  for (const auto& [portId, snapshot] : before) {
    EXPECT_TRUE(snapshotXphyPort(saiPhyManager, portId) == snapshot)
        << "Port " << portId << " changed";
  }
}

} // namespace

class HwXphyPortReprogramTest : public HwExternalPhyPortTest {
 public:
  const std::vector<phy::ExternalPhy::Feature>& neededFeatures()
      const override {
    static const std::vector<phy::ExternalPhy::Feature> kNeeded = {};
    return kNeeded;
  }

  std::vector<qsfp_production_features::QsfpProductionFeature>
  getProductionFeatures() const override {
    auto features = HwExternalPhyPortTest::getProductionFeatures();
    features.push_back(
        qsfp_production_features::QsfpProductionFeature::SAI_EXTERNAL_PHY);
    return features;
  }

 protected:
  void SetUp() override {
    HwExternalPhyPortTest::SetUp();
    if (IsSkipped() || HasFatalFailure()) {
      return;
    }
    ASSERT_NE(
        dynamic_cast<SaiPhyManager*>(getHwQsfpEnsemble()->getPhyManager()),
        nullptr)
        << "PhyManager is not a SaiPhyManager";
  }

  SaiPhyManager& getSaiPhyManager() {
    return *dynamic_cast<SaiPhyManager*>(getHwQsfpEnsemble()->getPhyManager());
  }

  XphyPorts getTestedXphyPorts() {
    auto xphyPorts = findAvailableXphyPorts();
    addTestedPorts(xphyPorts);
    return xphyPorts;
  }

  std::optional<TransceiverInfo> getTransceiverInfo(PortID portId) {
    const auto tcvrId = utility::getTranscieverIdx(portId, getHwQsfpEnsemble());
    if (!tcvrId) {
      return std::nullopt;
    }
    std::map<int32_t, TransceiverInfo> transceivers;
    getHwQsfpEnsemble()->getWedgeManager()->getTransceiversInfo(
        transceivers,
        std::make_unique<std::vector<int32_t>>(
            utility::legacyTransceiverIds({*tcvrId})));
    auto tcvr = transceivers.find(static_cast<int32_t>(*tcvrId));
    if (tcvr == transceivers.end()) {
      return std::nullopt;
    }
    return tcvr->second;
  }
};

/*
 * Repeatedly remove and re-create all XPHY ports (SAI objects) for 3
 * iterations, verifying correct teardown and reprogramming each cycle.
 */
TEST_F(HwXphyPortReprogramTest, ProgramRemoveReprogramCycle) {
  addVerifiedProductionFeatures(
      {qsfp_production_features::QsfpProductionFeature::XPHY_PROGRAMMING});
  auto verify = [this]() {
    auto xphyPorts = findAvailableXphyPorts();
    ASSERT_FALSE(xphyPorts.empty())
        << "No available XPHY ports found for testing";
    addTestedPorts(xphyPorts);

    auto* phyManager = getHwQsfpEnsemble()->getPhyManager();
    auto* saiPhyManager = dynamic_cast<SaiPhyManager*>(phyManager);
    ASSERT_NE(saiPhyManager, nullptr)
        << "PhyManager is not a SaiPhyManager, cannot run this test";

    constexpr int kNumIterations = 3;

    // Ports are already programmed by the test setup
    // (waitTillCabledTcvrProgrammed). Verify they are programmed before
    // starting the remove/re-add cycles.
    XLOG(INFO) << "Verifying " << xphyPorts.size()
               << " XPHY ports are programmed by setup";
    for (const auto& [portId, profile] : xphyPorts) {
      EXPECT_TRUE(phyManager->getProgrammedProfile(portId).has_value())
          << "Port " << portId << " should already be programmed by setup";
      utility::verifyXphyPort(
          portId, profile, std::nullopt, getHwQsfpEnsemble());
    }

    for (int iter = 0; iter < kNumIterations; iter++) {
      XLOG(INFO) << "=== Iteration " << (iter + 1) << "/" << kNumIterations
                 << " ===";

      // Phase 1: Remove all XPHY ports (true SAI object deletion)
      XLOG(INFO) << "Phase 1: Removing " << xphyPorts.size() << " XPHY ports";
      for (const auto& [portId, profile] : xphyPorts) {
        EXPECT_NO_THROW(saiPhyManager->removeOnePort(portId));
      }

      // Phase 2: Verify removal (cache should be cleared)
      XLOG(INFO) << "Phase 2: Verifying ports are removed";
      for (const auto& [portId, profile] : xphyPorts) {
        EXPECT_FALSE(phyManager->getProgrammedProfile(portId).has_value())
            << "Port " << portId << " profile should be cleared after removal";
        EXPECT_FALSE(phyManager->getProgrammedSpeed(portId).has_value())
            << "Port " << portId << " speed should be cleared after removal";
      }

      // Phase 3: Re-program all XPHY ports from scratch
      XLOG(INFO) << "Phase 3: Re-programming " << xphyPorts.size()
                 << " XPHY ports";
      for (const auto& [portId, profile] : xphyPorts) {
        EXPECT_NO_THROW(saiPhyManager->programOnePort(
            portId, profile, std::nullopt, /*needResetDataPath=*/false));
      }

      // Phase 4: Verify all ports are programmed correctly
      XLOG(INFO) << "Phase 4: Verifying re-programmed ports";
      for (const auto& [portId, profile] : xphyPorts) {
        EXPECT_TRUE(phyManager->getProgrammedProfile(portId).has_value())
            << "Port " << portId << " should have a programmed profile";
        utility::verifyXphyPort(
            portId, profile, std::nullopt, getHwQsfpEnsemble());
      }
    }
  };

  verifyAcrossWarmBoots([]() {}, verify);
}

TEST_F(HwXphyPortReprogramTest, platformStateMatchesHw) {
  addVerifiedProductionFeatures(
      {qsfp_production_features::QsfpProductionFeature::XPHY_PROGRAMMING});
  auto verify = [this]() {
    auto& saiPhyManager = getSaiPhyManager();
    for (const auto& [xphyID, _] :
         groupPortsByXphy(saiPhyManager, getTestedXphyPorts())) {
      expectXphyStateMatchesHw(saiPhyManager, xphyID);
    }
  };

  verifyAcrossWarmBoots([]() {}, verify);
}

TEST_F(HwXphyPortReprogramTest, sameConfigIsNoop) {
  addVerifiedProductionFeatures(
      {qsfp_production_features::QsfpProductionFeature::XPHY_PROGRAMMING});
  auto verify = [this]() {
    auto& saiPhyManager = getSaiPhyManager();
    for (const auto& [portId, profile] : getTestedXphyPorts()) {
      const auto tcvrInfo = getTransceiverInfo(portId);
      const auto hwPortBefore = getHwPort(saiPhyManager, portId);
      ASSERT_NE(hwPortBefore, nullptr) << "Port " << portId;

      {
        // Any SAI create/remove/set aborts with "hw writes are blocked".
        HwWriteBehaviorRAII noHwWrites{HwWriteBehavior::FAIL};
        saiPhyManager.programOnePort(
            portId, profile, tcvrInfo, /*needResetDataPath=*/false);
      }

      const auto hwPortAfter = getHwPort(saiPhyManager, portId);
      ASSERT_NE(hwPortAfter, nullptr) << "Port " << portId;
      EXPECT_TRUE(hwPortAfter->toThrift() == hwPortBefore->toThrift())
          << "Port " << portId;
      EXPECT_EQ(saiPhyManager.getProgrammedProfile(portId), profile)
          << "Port " << portId;
    }
  };

  verifyAcrossWarmBoots([]() {}, verify);
}

TEST_F(HwXphyPortReprogramTest, neighborIsolation) {
  addVerifiedProductionFeatures(
      {qsfp_production_features::QsfpProductionFeature::XPHY_PROGRAMMING});
  auto verify = [this]() {
    auto& saiPhyManager = getSaiPhyManager();
    int numTestedXphys = 0;
    for (const auto& [xphyID, ports] :
         groupPortsByXphy(saiPhyManager, getTestedXphyPorts())) {
      if (ports.size() < 2) {
        continue;
      }
      ++numTestedXphys;
      const auto [targetPort, targetProfile] = ports.front();
      const auto targetBefore = snapshotXphyPort(saiPhyManager, targetPort);
      const auto neighbors = snapshotXphyPorts(
          saiPhyManager, XphyPorts(ports.begin() + 1, ports.end()));
      XLOG(INFO) << "xphy " << static_cast<int>(xphyID) << ": removing port "
                 << targetPort << ", " << neighbors.size() << " neighbors";

      saiPhyManager.removeOnePort(targetPort);
      EXPECT_EQ(getHwPort(saiPhyManager, targetPort), nullptr)
          << "Port " << targetPort;
      expectXphyPortsUntouched(saiPhyManager, neighbors);
      expectXphyStateMatchesHw(saiPhyManager, xphyID);

      saiPhyManager.programOnePort(
          targetPort,
          targetProfile,
          getTransceiverInfo(targetPort),
          /*needResetDataPath=*/false);
      const auto targetAfter = snapshotXphyPort(saiPhyManager, targetPort);
      EXPECT_TRUE(targetAfter.hwPort == targetBefore.hwPort)
          << "Port " << targetPort;
      EXPECT_EQ(targetAfter.profile, targetProfile) << "Port " << targetPort;
      expectXphyPortsUntouched(saiPhyManager, neighbors);
      expectXphyStateMatchesHw(saiPhyManager, xphyID);
    }
    if (numTestedXphys == 0) {
      GTEST_SKIP() << "No xphy carries more than one tested port";
    }
  };

  verifyAcrossWarmBoots([]() {}, verify);
}

} // namespace facebook::fboss
