/*
 *  Copyright (c) 2004-present, Facebook, Inc.
 *  All rights reserved.
 *
 *  This source code is licensed under the BSD-style license found in the
 *  LICENSE file in the root directory of this source tree. An additional grant
 *  of patent rights can be found in the PATENTS file in the same directory.
 *
 */
#include <algorithm>
#include <optional>
#include <type_traits>
#include <unordered_set>
#include "fboss/agent/FbossError.h"
#include "fboss/agent/HwSwitch.h"
#include "fboss/agent/hw/sai/fake/FakeSai.h"
#include "fboss/agent/hw/sai/switch/SaiAclTableManager.h"
#include "fboss/agent/hw/sai/switch/SaiMirrorManager.h"
#include "fboss/agent/hw/sai/switch/SaiPolicerManager.h"
#include "fboss/agent/hw/sai/switch/SaiPortManager.h"
#include "fboss/agent/hw/sai/switch/tests/ManagerTestBase.h"
#include "fboss/agent/hw/switch_asics/FakeAsic.h"
#include "fboss/agent/hw/test/HwTestThriftHandler.h"
#include "fboss/agent/platforms/sai/SaiFakePlatform.h"
#include "fboss/agent/state/MatchAction.h"
#include "fboss/agent/state/Mirror.h"
#include "fboss/agent/state/Policer.h"
#include "fboss/agent/state/PolicerMap.h"
#include "fboss/agent/state/StateDelta.h"
#include "fboss/agent/state/SwitchState.h"
#include "fboss/agent/types.h"
#include "fboss/lib/HwWriteBehavior.h"

#include <folly/ScopeGuard.h>

using namespace facebook::fboss;
class MirrorManagerTest : public ManagerTestBase {
 public:
  void SetUp() override {
    ManagerTestBase::SetUp();
    fs = FakeSai::getInstance();
    p0 = testInterfaces[0].remoteHosts[0].port;
    p1 = testInterfaces[1].remoteHosts[0].port;
  }
  TestInterface intf0;
  TestRemoteHost h0;
  TestPort p0;
  TestPort p1;

  std::shared_ptr<Policer> makePolicer(
      std::string label,
      int64_t rate = 1000,
      int64_t burst = 100,
      cfg::PolicerMeterType meterType = cfg::PolicerMeterType::PACKETS) {
    cfg::Policer policer;
    policer.label() = std::move(label);
    policer.meterType() = meterType;
    policer.committedInformationRate() = rate;
    policer.committedBurstSize() = burst;
    return std::make_shared<Policer>(policer);
  }

  std::shared_ptr<Mirror> makeGreMirror(
      std::string name = "mirror1",
      std::optional<std::string> label = std::nullopt,
      bool resolved = true) {
    auto mirror = std::make_shared<Mirror>(
        std::move(name),
        std::optional<PortDescriptor>{PortDescriptor(PortID(p1.id))},
        std::optional<folly::IPAddress>{folly::IPAddress{"43.43.43.43"}},
        std::optional<folly::IPAddress>{folly::IPAddress{"42.42.42.42"}},
        std::optional<TunnelUdpPorts>{},
        uint8_t{8},
        false,
        std::optional<uint32_t>{},
        std::move(label));
    if (resolved) {
      mirror->setMirrorTunnel(
          MirrorTunnel{
              folly::IPAddress{"42.42.42.42"},
              folly::IPAddress{"43.43.43.43"},
              folly::MacAddress{"00:11:11:11:11:11"},
              folly::MacAddress{"00:22:22:22:22:22"},
              20});
    }
    return mirror;
  }

  std::shared_ptr<Mirror> makeMirror(
      Mirror::Type type,
      std::string name = "mirror1",
      std::optional<std::string> label = std::nullopt) {
    if (type == Mirror::Type::SPAN) {
      auto mirror = std::make_shared<Mirror>(
          std::move(name),
          std::optional<PortDescriptor>{PortDescriptor(PortID(p1.id))},
          std::optional<folly::IPAddress>{});
      mirror->setPolicerLabel(label);
      return mirror;
    }
    auto mirror = makeGreMirror(std::move(name), std::move(label));
    if (type == Mirror::Type::SFLOW) {
      auto fields = mirror->toThrift();
      fields.udpSrcPort() = 1234;
      fields.udpDstPort() = 4321;
      mirror->fromThrift(fields);
      auto tunnel = mirror->getMirrorTunnel().value();
      tunnel.udpPorts = TunnelUdpPorts{1234, 4321};
      mirror->setMirrorTunnel(tunnel);
    }
    return mirror;
  }

  void checkNoPolicer(const std::string& name) {
    auto* handle = saiManagerTable->mirrorManager().getMirrorHandle(name);
    ASSERT_NE(handle, nullptr);
    EXPECT_FALSE(handle->policerLabel);
    std::visit(
        [this](const auto& mirror) {
          if constexpr (!std::is_same_v<
                            std::decay_t<decltype(mirror)>,
                            std::shared_ptr<SaiMirror2Port>>) {
            using Policer = SaiEnhancedRemoteMirrorTraits::Attributes::Policer;
            EXPECT_EQ(
                saiApiTable->mirrorApi().getAttribute(
                    mirror->adapterKey(), Policer{}),
                SAI_NULL_OBJECT_ID);
            const auto& policer =
                std::get<std::optional<Policer>>(mirror->attributes());
            if (saiPlatform->getAsic()->isSupported(
                    HwAsic::Feature::MIRROR_SESSION_POLICER)) {
              ASSERT_TRUE(policer);
              EXPECT_EQ(policer->value(), SAI_NULL_OBJECT_ID);
            } else {
              EXPECT_FALSE(policer);
            }
          }
        },
        handle->mirror);
  }

  void checkMirrorReadback(const Mirror& mirror, bool expected) {
    utility::HwTestThriftHandler handler(saiPlatform->getHwSwitch());
    EXPECT_EQ(
        handler.isMirrorProgrammed(
            std::make_unique<state::MirrorFields>(mirror.toThrift())),
        expected);
    EXPECT_EQ(
        handler.verifyResolvedMirror(
            std::make_unique<state::MirrorFields>(mirror.toThrift())),
        expected);
  }

  void checkPolicerStateUpdate(Mirror::Type type, bool expected) {
    auto base = getProgrammedState();
    auto* hwSwitch = saiPlatform->getHwSwitch();
    ASSERT_TRUE(hwSwitch->isValidStateUpdate(StateDelta(base, base)));
    auto withMirror = [&](const std::shared_ptr<Mirror>& mirror) {
      auto state = base->clone();
      auto mirrors = std::make_shared<MultiSwitchMirrorMap>();
      mirrors->addNode(
          mirror, HwSwitchMatcher(std::unordered_set<SwitchID>{SwitchID(0)}));
      state->resetMirrors(mirrors);
      if (const auto label = mirror->getPolicerLabel()) {
        auto policers = std::make_shared<MultiSwitchPolicerMap>();
        const auto policer = makePolicer(*label);
        policers->addNode(policer, scopeResolver().scope(policer));
        state->resetPolicers(policers);
      }
      return state;
    };
    auto unpoliced = withMirror(makeMirror(type));
    auto policed = withMirror(makeMirror(type, "mirror1", "export"));
    ASSERT_TRUE(hwSwitch->isValidStateUpdate(StateDelta(base, unpoliced)));
    EXPECT_EQ(
        hwSwitch->isValidStateUpdate(StateDelta(base, policed)), expected);
    EXPECT_EQ(
        hwSwitch->isValidStateUpdate(StateDelta(unpoliced, policed)), expected);
  }

  void checkPolicerOnlyStateUpdate() {
    auto base = getProgrammedState();
    auto state = base->clone();
    const auto policer = makePolicer("unused");
    auto policers = std::make_shared<MultiSwitchPolicerMap>();
    policers->addNode(policer, scopeResolver().scope(policer));
    state->resetPolicers(policers);

    auto* hwSwitch = saiPlatform->getHwSwitch();
    ASSERT_TRUE(hwSwitch->isValidStateUpdate(StateDelta(base, state)));
    ASSERT_NO_THROW(applyNewState(state));
    const auto* handle =
        saiManagerTable->policerManager().getPolicerHandle("unused");
#if SAI_API_VERSION >= SAI_VERSION(1, 16, 0)
    ASSERT_NE(handle, nullptr);
    ASSERT_NE(handle->policer, nullptr);
    EXPECT_TRUE(fs->policerManager.exists(handle->policer->adapterKey()));
#else
    EXPECT_EQ(handle, nullptr);
    EXPECT_TRUE(fs->policerManager.map().empty());
#endif
  }

  void checkPolicer(
      const std::string& name,
      int64_t rate,
      int64_t burst,
      cfg::PolicerMeterType meterType = cfg::PolicerMeterType::PACKETS) {
    auto* handle = saiManagerTable->mirrorManager().getMirrorHandle(name);
    ASSERT_NE(handle, nullptr);
    auto id = PolicerSaiId(saiApiTable->mirrorApi().getAttribute(
        handle->adapterKey(),
        SaiEnhancedRemoteMirrorTraits::Attributes::Policer{}));
    ASSERT_NE(id, PolicerSaiId{SAI_NULL_OBJECT_ID});
    auto& api = saiApiTable->policerApi();
    auto actual = api.getAttribute(id, SaiPolicerTraits::CreateAttributes{});
#if SAI_API_VERSION >= SAI_VERSION(1, 16, 0)
    ASSERT_TRUE(handle->policerLabel);
    const auto& label = *handle->policerLabel;
    const auto* policer =
        saiManagerTable->policerManager().getPolicerHandle(label);
    ASSERT_NE(policer, nullptr);
    EXPECT_EQ(policer->policer->adapterKey(), id);
    SaiCharArray32 expectedLabel{};
    std::copy(label.begin(), label.end(), expectedLabel.begin());
#endif
    SaiPolicerTraits::CreateAttributes expected{
        meterType == cfg::PolicerMeterType::PACKETS ? SAI_METER_TYPE_PACKETS
                                                    : SAI_METER_TYPE_BYTES,
        SAI_POLICER_MODE_SR_TCM,
        SAI_POLICER_COLOR_SOURCE_AWARE,
        static_cast<uint64_t>(rate),
        static_cast<uint64_t>(burst),
        0,
        SAI_PACKET_ACTION_FORWARD,
        SAI_PACKET_ACTION_DROP,
        SAI_PACKET_ACTION_DROP,
#if SAI_API_VERSION >= SAI_VERSION(1, 16, 0)
        expectedLabel,
#endif
    };
    EXPECT_EQ(actual, expected);
    std::visit(
        [id](const auto& mirror) {
          if constexpr (std::is_same_v<
                            std::decay_t<decltype(mirror)>,
                            std::shared_ptr<SaiMirror2Port>>) {
            ADD_FAILURE() << "Local mirror has a policer";
          } else {
            const auto& policer = std::get<std::optional<
                SaiEnhancedRemoteMirrorTraits::Attributes::Policer>>(
                mirror->attributes());
            ASSERT_TRUE(policer);
            EXPECT_EQ(policer->value(), id);
          }
        },
        handle->mirror);
  }

  void createLocalMirror(
      std::string mirrorId = "mirror1",
      PortID portId = PortID(1)) {
    auto mirror = std::make_shared<Mirror>(
        mirrorId,
        std::make_optional<PortDescriptor>(PortDescriptor(portId)),
        std::optional<folly::IPAddress>());
    saiManagerTable->mirrorManager().addNode(mirror);
  }

  void createTunnelMirror(
      sai_mirror_session_type_t type,
      std::string mirrorId = "mirror1",
      PortID portId = PortID(1),
      folly::IPAddress srcIp = folly::IPAddress{"42.42.42.42"},
      folly::IPAddress dstIp = folly::IPAddress{"43.43.43.43"},
      folly::MacAddress srcMac = folly::MacAddress{"00:11:11:11:11:11"},
      folly::MacAddress dstMac = folly::MacAddress{"00:22:22:22:22:22"},
      uint8_t ttl = 20,
      uint8_t tos = 8,
      uint32_t udpSrcPort = 1246,
      uint32_t udpDstPort = 7962) {
    auto mirror = std::make_shared<Mirror>(
        mirrorId,
        std::make_optional<PortDescriptor>(PortDescriptor(portId)),
        std::make_optional<folly::IPAddress>(dstIp),
        std::make_optional<folly::IPAddress>(srcIp),
        std::optional<TunnelUdpPorts>(),
        tos);
    mirror->setEgressPortDesc(PortDescriptor(portId));
    auto mirrorTunnel = type == SAI_MIRROR_SESSION_TYPE_ENHANCED_REMOTE
        ? MirrorTunnel{srcIp, dstIp, srcMac, dstMac, ttl}
        : MirrorTunnel{
              srcIp,
              dstIp,
              srcMac,
              dstMac,
              TunnelUdpPorts{udpSrcPort, udpDstPort},
              ttl};
    mirror->setMirrorTunnel(mirrorTunnel);
    saiManagerTable->mirrorManager().addNode(mirror);
  }

  void checkLocalMirror(
      std::string mirrorId = "mirror1",
      PortID portId = PortID(1)) {
    auto portHandle = saiManagerTable->portManager().getPortHandle(portId);
    auto mirrorHandle =
        saiManagerTable->mirrorManager().getMirrorHandle(mirrorId);
    auto mirrorSaiId = mirrorHandle->adapterKey();
    auto& mirrorApi = saiApiTable->mirrorApi();
    auto gotMonitorPort = mirrorApi.getAttribute(
        mirrorSaiId, SaiLocalMirrorTraits::Attributes::MonitorPort{});
    EXPECT_EQ(gotMonitorPort, portHandle->port->adapterKey());
    auto gotMirrorType = mirrorApi.getAttribute(
        mirrorSaiId, SaiLocalMirrorTraits::Attributes::Type{});
    EXPECT_EQ(gotMirrorType, SAI_MIRROR_SESSION_TYPE_LOCAL);
  }

  void checkErspanMirror(
      std::string mirrorId = "mirror1",
      PortID portId = PortID(1),
      folly::IPAddress srcIp = folly::IPAddress{"42.42.42.42"},
      folly::IPAddress dstIp = folly::IPAddress{"43.43.43.43"},
      folly::MacAddress srcMac = folly::MacAddress{"00:11:11:11:11:11"},
      folly::MacAddress dstMac = folly::MacAddress{"00:22:22:22:22:22"},
      uint8_t ttl = 20,
      uint8_t tos = 8) {
    auto portHandle = saiManagerTable->portManager().getPortHandle(portId);
    auto mirrorHandle =
        saiManagerTable->mirrorManager().getMirrorHandle(mirrorId);
    auto mirrorSaiId = mirrorHandle->adapterKey();
    auto& mirrorApi = saiApiTable->mirrorApi();
    auto gotMonitorPort = mirrorApi.getAttribute(
        mirrorSaiId, SaiEnhancedRemoteMirrorTraits::Attributes::MonitorPort{});
    EXPECT_EQ(gotMonitorPort, portHandle->port->adapterKey());
    auto gotMirrorType = mirrorApi.getAttribute(
        mirrorSaiId, SaiEnhancedRemoteMirrorTraits::Attributes::Type{});
    EXPECT_EQ(gotMirrorType, SAI_MIRROR_SESSION_TYPE_ENHANCED_REMOTE);
    auto gotSrcIp = mirrorApi.getAttribute(
        mirrorSaiId, SaiEnhancedRemoteMirrorTraits::Attributes::SrcIpAddress{});
    EXPECT_EQ(gotSrcIp, srcIp);
    auto gotDstIp = mirrorApi.getAttribute(
        mirrorSaiId, SaiEnhancedRemoteMirrorTraits::Attributes::DstIpAddress{});
    EXPECT_EQ(gotDstIp, dstIp);
    auto gotSrcMac = mirrorApi.getAttribute(
        mirrorSaiId,
        SaiEnhancedRemoteMirrorTraits::Attributes::SrcMacAddress{});
    EXPECT_EQ(gotSrcMac, srcMac);
    auto gotDstMac = mirrorApi.getAttribute(
        mirrorSaiId,
        SaiEnhancedRemoteMirrorTraits::Attributes::DstMacAddress{});
    EXPECT_EQ(gotDstMac, dstMac);
    auto gotTos = mirrorApi.getAttribute(
        mirrorSaiId, SaiEnhancedRemoteMirrorTraits::Attributes::Tos{});
    EXPECT_EQ(gotTos, tos);
    auto gotTtl = mirrorApi.getAttribute(
        mirrorSaiId, SaiEnhancedRemoteMirrorTraits::Attributes::Ttl{});
    EXPECT_EQ(gotTtl, ttl);
  }

  void checkSflowMirror(
      std::string mirrorId = "mirror1",
      PortID portId = PortID(1),
      folly::IPAddress srcIp = folly::IPAddress{"42.42.42.42"},
      folly::IPAddress dstIp = folly::IPAddress{"43.43.43.43"},
      folly::MacAddress srcMac = folly::MacAddress{"00:11:11:11:11:11"},
      folly::MacAddress dstMac = folly::MacAddress{"00:22:22:22:22:22"},
      uint8_t ttl = 20,
      uint8_t tos = 8,
      uint32_t udpSrcPort = 1246,
      uint32_t udpDstPort = 7962) {
    auto portHandle = saiManagerTable->portManager().getPortHandle(portId);
    auto mirrorHandle =
        saiManagerTable->mirrorManager().getMirrorHandle(mirrorId);
    auto mirrorSaiId = mirrorHandle->adapterKey();
    auto& mirrorApi = saiApiTable->mirrorApi();
    auto gotMonitorPort = mirrorApi.getAttribute(
        mirrorSaiId, SaiSflowMirrorTraits::Attributes::MonitorPort{});
    EXPECT_EQ(gotMonitorPort, portHandle->port->adapterKey());
    auto gotMirrorType = mirrorApi.getAttribute(
        mirrorSaiId, SaiSflowMirrorTraits::Attributes::Type{});
    EXPECT_EQ(gotMirrorType, SAI_MIRROR_SESSION_TYPE_SFLOW);
    auto gotSrcIp = mirrorApi.getAttribute(
        mirrorSaiId, SaiSflowMirrorTraits::Attributes::SrcIpAddress{});
    EXPECT_EQ(gotSrcIp, srcIp);
    auto gotDstIp = mirrorApi.getAttribute(
        mirrorSaiId, SaiSflowMirrorTraits::Attributes::DstIpAddress{});
    EXPECT_EQ(gotDstIp, dstIp);
    auto gotSrcMac = mirrorApi.getAttribute(
        mirrorSaiId, SaiSflowMirrorTraits::Attributes::SrcMacAddress{});
    EXPECT_EQ(gotSrcMac, srcMac);
    auto gotDstMac = mirrorApi.getAttribute(
        mirrorSaiId, SaiSflowMirrorTraits::Attributes::DstMacAddress{});
    EXPECT_EQ(gotDstMac, dstMac);
    auto gotTos = mirrorApi.getAttribute(
        mirrorSaiId, SaiSflowMirrorTraits::Attributes::Tos{});
    EXPECT_EQ(gotTos, tos);
    auto gotTtl = mirrorApi.getAttribute(
        mirrorSaiId, SaiSflowMirrorTraits::Attributes::Ttl{});
    EXPECT_EQ(gotTtl, ttl);
    auto gotUdpSrcPort = mirrorApi.getAttribute(
        mirrorSaiId, SaiSflowMirrorTraits::Attributes::UdpSrcPort{});
    EXPECT_EQ(gotUdpSrcPort, udpSrcPort);
    auto gotUdpDstPort = mirrorApi.getAttribute(
        mirrorSaiId, SaiSflowMirrorTraits::Attributes::UdpDstPort{});
    EXPECT_EQ(gotUdpDstPort, udpDstPort);
  }
};

TEST_F(MirrorManagerTest, createLocalMirror) {
  std::string mirrorId = "mirror1";
  std::shared_ptr<Port> swPort1 = makePort(p1);
  saiManagerTable->portManager().addPort(swPort1);
  createLocalMirror(mirrorId, PortID(p1.id));
  checkLocalMirror(mirrorId, PortID(p1.id));
}

TEST_F(MirrorManagerTest, createDuplicateLocalMirror) {
  std::string mirrorId = "mirror1";
  std::shared_ptr<Port> swPort1 = makePort(p1);
  saiManagerTable->portManager().addPort(swPort1);
  createLocalMirror(mirrorId, PortID(p1.id));
  EXPECT_THROW(createLocalMirror(mirrorId, PortID(p1.id)), FbossError);
}

TEST_F(MirrorManagerTest, removeMirror) {
  std::string mirrorId = "mirror1";
  std::shared_ptr<Port> swPort1 = makePort(p1);
  saiManagerTable->portManager().addPort(swPort1);
  auto mirror = std::make_shared<Mirror>(
      mirrorId,
      std::make_optional<PortDescriptor>(PortDescriptor(swPort1->getID())),
      std::optional<folly::IPAddress>());
  saiManagerTable->mirrorManager().addNode(mirror);
  saiManagerTable->mirrorManager().removeMirror(mirror);
  EXPECT_THROW(
      saiManagerTable->mirrorManager().removeMirror(mirror), FbossError);
}

TEST_F(MirrorManagerTest, createErspanMirror) {
  std::string mirrorId = "mirror1";
  std::shared_ptr<Port> swPort1 = makePort(p1);
  saiManagerTable->portManager().addPort(swPort1);
  createTunnelMirror(
      SAI_MIRROR_SESSION_TYPE_ENHANCED_REMOTE, mirrorId, PortID(p1.id));
  checkErspanMirror(mirrorId, PortID(p1.id));
}

TEST_F(MirrorManagerTest, createSflowMirror) {
  std::string mirrorId = "mirror1";
  std::shared_ptr<Port> swPort1 = makePort(p1);
  saiManagerTable->portManager().addPort(swPort1);
  createTunnelMirror(SAI_MIRROR_SESSION_TYPE_SFLOW, mirrorId, PortID(p1.id));
  checkSflowMirror(mirrorId, PortID(p1.id));
}

TEST_F(MirrorManagerTest, portMirroring) {
  std::string mirrorId1 = "mirror1";
  std::shared_ptr<Port> swPort1 = makePort(p0);
  saiManagerTable->portManager().addPort(swPort1);
  createLocalMirror(mirrorId1, swPort1->getID());
  std::shared_ptr<Port> swPort2 = makePort(p1);
  swPort2->setIngressMirror(mirrorId1);
  saiManagerTable->portManager().addPort(swPort2);
  SaiPortHandle* portHandle =
      saiManagerTable->portManager().getPortHandle(swPort2->getID());
  SaiMirrorHandle* mirrorHandle =
      saiManagerTable->mirrorManager().getMirrorHandle(mirrorId1);
  auto& portApi = saiApiTable->portApi();
  auto gotMirrorSaiIdList = portApi.getAttribute(
      portHandle->port->adapterKey(),
      SaiPortTraits::Attributes::IngressMirrorSession{});
  EXPECT_EQ(gotMirrorSaiIdList[0], mirrorHandle->adapterKey());
}

TEST_F(MirrorManagerTest, portMirroringAndSampling) {
  std::string mirrorId1 = "mirror1";
  std::shared_ptr<Port> swPort1 = makePort(p0);
  saiManagerTable->portManager().addPort(swPort1);
  createTunnelMirror(
      SAI_MIRROR_SESSION_TYPE_ENHANCED_REMOTE, mirrorId1, swPort1->getID());
  std::shared_ptr<Port> swPort2 = makePort(p1);
  swPort2->setIngressMirror(mirrorId1);
  swPort2->setSflowIngressRate(100);
  swPort2->setSampleDestination(cfg::SampleDestination::MIRROR);
  saiManagerTable->portManager().addPort(swPort2);
  SaiPortHandle* portHandle =
      saiManagerTable->portManager().getPortHandle(swPort2->getID());
  SaiMirrorHandle* mirrorHandle =
      saiManagerTable->mirrorManager().getMirrorHandle(mirrorId1);
  auto& portApi = saiApiTable->portApi();
  auto gotMirrorSaiIdList = portApi.getAttribute(
      portHandle->port->adapterKey(),
      SaiPortTraits::Attributes::IngressMirrorSession{});
  EXPECT_EQ(gotMirrorSaiIdList.size(), 0);
  auto gotSamplePacketSaiId = portApi.getAttribute(
      portHandle->port->adapterKey(),
      SaiPortTraits::Attributes::IngressSamplePacketEnable{});
  EXPECT_EQ(
      gotSamplePacketSaiId, portHandle->ingressSamplePacket->adapterKey());
  auto gotSampleMirrorSaiIdList = portApi.getAttribute(
      portHandle->port->adapterKey(),
      SaiPortTraits::Attributes::IngressSampleMirrorSession{});
  EXPECT_EQ(gotSampleMirrorSaiIdList[0], mirrorHandle->adapterKey());
}

TEST_F(MirrorManagerTest, absentByDefault) {
  saiManagerTable->portManager().addPort(makePort(p1));
  for (auto type :
       {Mirror::Type::SPAN, Mirror::Type::ERSPAN, Mirror::Type::SFLOW}) {
    SCOPED_TRACE(type);
    auto mirror = makeMirror(type);
    saiManagerTable->mirrorManager().addNode(mirror);
    checkNoPolicer(mirror->getID());
    checkMirrorReadback(*mirror, true);
    saiManagerTable->mirrorManager().removeMirror(mirror);
  }
  EXPECT_TRUE(fs->policerManager.map().empty());
}

#if SAI_API_VERSION >= SAI_VERSION(1, 16, 0)
TEST_F(MirrorManagerTest, policerExistsBeforeResolutionAndAfterMirrorRemoval) {
  const std::string label(31, 'a');
  auto definition = makePolicer(label, int64_t{1} << 40, int64_t{1} << 36);
  auto& policerManager = saiManagerTable->policerManager();
  auto& mirrorManager = saiManagerTable->mirrorManager();

  auto unresolved = makeGreMirror("gre", label, false);
  EXPECT_THROW(mirrorManager.addNode(unresolved), FbossError);
  policerManager.addPolicer(definition);
  auto* policer = policerManager.getPolicerHandle(label);
  ASSERT_NE(policer, nullptr);
  const auto policerId = policer->policer->adapterKey();
  auto policerKey = policer->policer->adapterHostKey();
  ASSERT_TRUE(fs->policerManager.exists(policerId));
  mirrorManager.addNode(unresolved);
  EXPECT_EQ(mirrorManager.getMirrorHandle(unresolved->getID()), nullptr);
  EXPECT_TRUE(fs->mirrorManager.map().empty());

  saiManagerTable->portManager().addPort(makePort(p1));
  auto resolved = makeGreMirror("gre", label);
  mirrorManager.changeMirror(unresolved, resolved);
  checkPolicer(resolved->getID(), int64_t{1} << 40, int64_t{1} << 36);
  checkMirrorReadback(*resolved, true);

  auto mirrorId =
      mirrorManager.getMirrorHandle(resolved->getID())->adapterKey();
  mirrorManager.removeMirror(resolved);
  EXPECT_FALSE(fs->mirrorManager.exists(mirrorId));
  EXPECT_TRUE(fs->policerManager.exists(policerId));

  policerManager.removePolicer(definition);
  EXPECT_EQ(policerManager.getPolicerHandle(label), nullptr);
  EXPECT_FALSE(fs->policerManager.exists(policerId));
  EXPECT_EQ(saiStore->get<SaiPolicerTraits>().get(policerKey), nullptr);
}

TEST_F(MirrorManagerTest, rejectsMalformedDeserializedPolicer) {
  auto config = makePolicer("sample")->toThrift();
  auto invalid = config;
  invalid.label() = std::string(32, 'a');
  auto embeddedNull = config;
  embeddedNull.label() = std::string("a\0b", 3);
  auto negativeRate = config;
  negativeRate.committedInformationRate() = -1;
  for (const auto& badConfig : {invalid, embeddedNull, negativeRate}) {
    auto node = std::make_shared<Policer>();
    node->fromThrift(badConfig);
    auto& manager = saiManagerTable->policerManager();
    EXPECT_THROW(manager.addPolicer(node), FbossError);
    EXPECT_EQ(manager.getPolicerHandle(*badConfig.label()), nullptr);
    EXPECT_TRUE(fs->policerManager.map().empty());
  }
}

TEST_F(
    MirrorManagerTest,
    mirrorsKeepRemovedPolicerAliveUntilLastMirrorRemoval) {
  saiManagerTable->portManager().addPort(makePort(p1));
  auto& policers = saiManagerTable->policerManager();
  auto definition = makePolicer("export");
  policers.addPolicer(definition);
  const auto policerId =
      policers.getPolicerHandle("export")->policer->adapterKey();

  auto& mirrors = saiManagerTable->mirrorManager();
  auto first = makeGreMirror("first", "export");
  auto second = makeGreMirror("second", "export");
  mirrors.addNode(first);
  mirrors.addNode(second);
  auto* firstHandle = mirrors.getMirrorHandle(first->getID());
  auto* secondHandle = mirrors.getMirrorHandle(second->getID());
  ASSERT_NE(firstHandle, nullptr);
  ASSERT_NE(secondHandle, nullptr);
  const auto mirrorId = firstHandle->adapterKey();
  ASSERT_EQ(secondHandle->adapterKey(), mirrorId);

  using Binding = SaiEnhancedRemoteMirrorTraits::Attributes::Policer;
  auto& mirrorApi = saiApiTable->mirrorApi();
  mirrors.removeMirror(first);
  EXPECT_EQ(mirrorApi.getAttribute(mirrorId, Binding{}), policerId);
  policers.removePolicer(definition);
  EXPECT_EQ(policers.getPolicerHandle("export"), nullptr);
  EXPECT_TRUE(fs->policerManager.exists(policerId));

  auto mirrorMaps = std::make_shared<MultiSwitchMirrorMap>();
  mirrorMaps->addNode(second, scopeResolver().scope(definition));
  for (int i = 0; i < 2; ++i) {
    ASSERT_NO_THROW(mirrors.updatePolicers(*mirrorMaps, SwitchID(0)));
    ASSERT_TRUE(fs->mirrorManager.exists(mirrorId));
    EXPECT_EQ(mirrorApi.getAttribute(mirrorId, Binding{}), policerId);
  }

  mirrors.removeMirror(second);
  EXPECT_FALSE(fs->mirrorManager.exists(mirrorId));
  EXPECT_FALSE(fs->policerManager.exists(policerId));
}

TEST_F(
    MirrorManagerTest,
    policyOnlyDeltaReplacesSessionsAndRebindsPortsAndAcls) {
  saiManagerTable->portManager().addPort(makePort(p1));
  auto ingressPort = makePort(p0);
  auto gre = makeMirror(Mirror::Type::ERSPAN, "gre", "export");
  auto sflow = makeMirror(Mirror::Type::SFLOW, "sflow", "export");
  auto tunnel = sflow->getMirrorTunnel().value();
  tunnel.dstIp = folly::IPAddress{"44.44.44.44"};
  sflow->setMirrorTunnel(tunnel);
  ingressPort->setIngressMirror(gre->getID());
  saiManagerTable->portManager().addPort(ingressPort);
  const auto* ingress =
      saiManagerTable->portManager().getPortHandle(ingressPort->getID());
  ASSERT_NE(ingress, nullptr);

  auto state = getProgrammedState()->clone();
  auto mirrors = std::make_shared<MultiSwitchMirrorMap>();
  const auto initialPolicer =
      makePolicer("export", 512, 1024, cfg::PolicerMeterType::BYTES);
  const auto& scope = scopeResolver().scope(initialPolicer);
  mirrors->addNode(gre, scope);
  mirrors->addNode(sflow, scope);
  state->resetMirrors(mirrors);
  auto policers = std::make_shared<MultiSwitchPolicerMap>();
  policers->addNode(initialPolicer, scope);
  state->resetPolicers(policers);
  auto acl = std::make_shared<AclEntry>(1, std::string("mirrorAcl"));
  acl->setDscp(10);
  MatchAction action;
  action.setIngressMirror(gre->getID());
  action.setEgressMirror(gre->getID());
  acl->setAclAction(action);
  auto acls = std::make_shared<MultiSwitchAclMap>();
  acls->addNode(acl, scope);
  state->resetAcls(acls);
  applyNewState(state);

  auto& manager = saiManagerTable->mirrorManager();
  auto& policerManager = saiManagerTable->policerManager();
  auto greId = manager.getMirrorHandle(gre->getID())->adapterKey();
  auto sflowId = manager.getMirrorHandle(sflow->getID())->adapterKey();
  auto& aclManager = saiManagerTable->aclTableManager();
  const auto* table = aclManager.getAclTableHandle(
      cfg::switch_config_constants::DEFAULT_INGRESS_ACL_TABLE());
  ASSERT_NE(table, nullptr);
  const auto* entry =
      aclManager.getAclEntryHandle(table, acl->getPriority(), acl->getID());
  ASSERT_NE(entry, nullptr);
  auto oldPolicerId =
      policerManager.getPolicerHandle("export")->policer->adapterKey();
  checkPolicer(gre->getID(), 512, 1024, cfg::PolicerMeterType::BYTES);
  checkPolicer(sflow->getID(), 512, 1024, cfg::PolicerMeterType::BYTES);

  for (const auto& [rate, burst] :
       {std::pair{512, 2048},
        std::pair{128, 1024},
        std::pair{256, 1024},
        std::pair{512, 1024}}) {
    SCOPED_TRACE(rate);
    auto next = state->clone();
    auto changed = std::make_shared<MultiSwitchPolicerMap>();
    changed->addNode(
        makePolicer("export", rate, burst, cfg::PolicerMeterType::BYTES),
        scope);
    next->resetPolicers(changed);
    EXPECT_EQ(next->getMirrors(), state->getMirrors());
    applyNewState(next);
    const auto newPolicerId =
        policerManager.getPolicerHandle("export")->policer->adapterKey();
    EXPECT_NE(newPolicerId, oldPolicerId);
    EXPECT_FALSE(fs->policerManager.exists(oldPolicerId));
    const auto newGreId = manager.getMirrorHandle(gre->getID())->adapterKey();
    const auto newSflowId =
        manager.getMirrorHandle(sflow->getID())->adapterKey();
    EXPECT_NE(newGreId, greId);
    EXPECT_NE(newSflowId, sflowId);
    EXPECT_FALSE(fs->mirrorManager.exists(greId));
    EXPECT_FALSE(fs->mirrorManager.exists(sflowId));
    checkPolicer(gre->getID(), rate, burst, cfg::PolicerMeterType::BYTES);
    checkPolicer(sflow->getID(), rate, burst, cfg::PolicerMeterType::BYTES);
    EXPECT_EQ(
        saiApiTable->portApi().getAttribute(
            ingress->port->adapterKey(),
            SaiPortTraits::Attributes::IngressMirrorSession{}),
        std::vector<sai_object_id_t>{newGreId});
    const auto& sdkEntry =
        fs->aclEntryManager.get(entry->aclEntry->adapterKey());
    EXPECT_TRUE(sdkEntry.actionMirrorIngressEnable);
    EXPECT_TRUE(sdkEntry.actionMirrorEgressEnable);
    EXPECT_EQ(
        sdkEntry.actionMirrorIngressData,
        std::vector<sai_object_id_t>{newGreId});
    EXPECT_EQ(
        sdkEntry.actionMirrorEgressData,
        std::vector<sai_object_id_t>{newGreId});
    greId = newGreId;
    sflowId = newSflowId;
    oldPolicerId = newPolicerId;
    state = next;
  }

  // Detach one mirror and remove the other in the update that removes the
  // shared definition.
  auto detachedGre = gre->clone();
  detachedGre->setPolicerLabel(std::nullopt);
  auto detachedMirrors = std::make_shared<MultiSwitchMirrorMap>();
  detachedMirrors->addNode(detachedGre, scope);
  auto removed = state->clone();
  removed->resetMirrors(detachedMirrors);
  removed->resetPolicers(std::make_shared<MultiSwitchPolicerMap>());
  applyNewState(removed);
  checkNoPolicer(detachedGre->getID());
  EXPECT_FALSE(fs->mirrorManager.exists(greId));
  EXPECT_FALSE(fs->mirrorManager.exists(sflowId));
  EXPECT_FALSE(fs->policerManager.exists(oldPolicerId));
  EXPECT_EQ(policerManager.getPolicerHandle("export"), nullptr);
}

TEST_F(MirrorManagerTest, policerReplacementThrowsOnMirrorFailure) {
  saiManagerTable->portManager().addPort(makePort(p1));
  const auto previous = makePolicer("export");
  const auto replacement = makePolicer("export", 2000);
  const auto scope = scopeResolver().scope(previous);
  auto state = getProgrammedState()->clone();
  auto definitions = std::make_shared<MultiSwitchPolicerMap>();
  definitions->addNode(previous, scope);
  state->resetPolicers(definitions);
  auto mirrors = std::make_shared<MultiSwitchMirrorMap>();
  for (const auto* ip : {"43.43.43.43", "44.44.44.44", "45.45.45.45"}) {
    auto mirror = makeGreMirror(ip, "export");
    auto tunnel = mirror->getMirrorTunnel().value();
    tunnel.dstIp = folly::IPAddress{ip};
    mirror->setMirrorTunnel(tunnel);
    mirrors->addNode(mirror, scope);
  }
  state->resetMirrors(mirrors);
  applyNewState(state);

  struct CreateFailure {
    sai_create_mirror_session_fn create{};
    int calls{0};
  };
  static thread_local CreateFailure failure{};
  sai_mirror_api_t* api = nullptr;
  ASSERT_EQ(
      sai_api_query(SAI_API_MIRROR, reinterpret_cast<void**>(&api)),
      SAI_STATUS_SUCCESS);
  const auto create = api->create_mirror_session;
  failure = CreateFailure{create};
  SCOPE_EXIT {
    api->create_mirror_session = create;
  };
  api->create_mirror_session =
      [](sai_object_id_t* id,
         sai_object_id_t switchId,
         uint32_t count,
         const sai_attribute_t* attributes) -> sai_status_t {
    if (++failure.calls == 2) {
      return SAI_STATUS_FAILURE;
    }
    return failure.create(id, switchId, count, attributes);
  };

  auto next = state->clone();
  auto changed = std::make_shared<MultiSwitchPolicerMap>();
  changed->addNode(replacement, scope);
  next->resetPolicers(changed);
  EXPECT_THROW(applyNewState(next), FbossError);
  EXPECT_EQ(failure.calls, 2);
}

TEST_F(MirrorManagerTest, warmbootReclaimsGreAndSflowFromSaiAttributes) {
  saiManagerTable->portManager().addPort(makePort(p1));
  auto& mirrors = saiManagerTable->mirrorManager();
  auto& policers = saiManagerTable->policerManager();
  auto first = makePolicer("first");
  auto second = makePolicer("second");
  auto unused = makePolicer("unclaimed");
  auto gre = makeMirror(Mirror::Type::ERSPAN, "gre", "first");
  auto greOther = makeMirror(Mirror::Type::ERSPAN, "greOther", "second");
  auto otherTunnel = greOther->getMirrorTunnel().value();
  otherTunnel.dstIp = folly::IPAddress{"44.44.44.44"};
  greOther->setMirrorTunnel(otherTunnel);
  auto sflow = makeMirror(Mirror::Type::SFLOW, "sflow", "first");

  auto state = getProgrammedState()->clone();
  auto configuredMirrors = std::make_shared<MultiSwitchMirrorMap>();
  for (const auto& mirror : {gre, greOther, sflow}) {
    configuredMirrors->addNode(mirror, scopeResolver().scope(first));
  }
  state->resetMirrors(configuredMirrors);
  auto configuredPolicers = std::make_shared<MultiSwitchPolicerMap>();
  for (const auto& policer : {first, second, unused}) {
    configuredPolicers->addNode(policer, scopeResolver().scope(first));
  }
  state->resetPolicers(configuredPolicers);
  applyNewState(state);
  auto changed = makePolicer("first", 2000, 200, cfg::PolicerMeterType::BYTES);
  auto next = state->clone();
  auto updatedPolicers = std::make_shared<MultiSwitchPolicerMap>();
  for (const auto& policer : {changed, second, unused}) {
    updatedPolicers->addNode(policer, scopeResolver().scope(first));
  }
  next->resetPolicers(updatedPolicers);
  applyNewState(next);
  const auto greId = mirrors.getMirrorHandle(gre->getID())->adapterKey();
  const auto greOtherId =
      mirrors.getMirrorHandle(greOther->getID())->adapterKey();
  const auto sflowId = mirrors.getMirrorHandle(sflow->getID())->adapterKey();
  const auto firstId =
      policers.getPolicerHandle("first")->policer->adapterKey();
  const auto secondId =
      policers.getPolicerHandle("second")->policer->adapterKey();
  const auto unusedId =
      policers.getPolicerHandle("unclaimed")->policer->adapterKey();
  auto keys = saiStore->adapterKeysFollyDynamic();
  {
    HwWriteBehaviorRAII skipWrites{HwWriteBehavior::SKIP};
    mirrors.removeMirror(gre);
    mirrors.removeMirror(greOther);
    mirrors.removeMirror(sflow);
    policers.removePolicer(changed);
    policers.removePolicer(second);
    policers.removePolicer(unused);
  }
  EXPECT_EQ(
      saiApiTable->mirrorApi().getAttribute(
          greId, SaiEnhancedRemoteMirrorTraits::Attributes::Policer{}),
      firstId);

  saiStore->reload(
      &keys,
      nullptr,
      {SAI_OBJECT_TYPE_MIRROR_SESSION, SAI_OBJECT_TYPE_POLICER});
  policers.addPolicer(changed);
  policers.addPolicer(second);
  mirrors.addNode(gre);
  mirrors.addNode(greOther);
  mirrors.addNode(sflow);
  EXPECT_EQ(mirrors.getMirrorHandle(gre->getID())->adapterKey(), greId);
  EXPECT_EQ(
      mirrors.getMirrorHandle(greOther->getID())->adapterKey(), greOtherId);
  EXPECT_EQ(mirrors.getMirrorHandle(sflow->getID())->adapterKey(), sflowId);
  EXPECT_EQ(policers.getPolicerHandle("first")->policer->adapterKey(), firstId);
  EXPECT_EQ(
      policers.getPolicerHandle("second")->policer->adapterKey(), secondId);
  checkPolicer(gre->getID(), 2000, 200, cfg::PolicerMeterType::BYTES);
  checkPolicer(greOther->getID(), 1000, 100);
  checkPolicer(sflow->getID(), 2000, 200, cfg::PolicerMeterType::BYTES);
  saiStore->removeUnexpectedUnclaimedWarmbootHandles();
  EXPECT_FALSE(fs->policerManager.exists(unusedId));
  EXPECT_TRUE(fs->policerManager.exists(firstId));
  EXPECT_TRUE(fs->policerManager.exists(secondId));
}
#else
TEST_F(MirrorManagerTest, rejectsNamedPolicersOnOlderSai) {
  auto& manager = saiManagerTable->policerManager();
  EXPECT_THROW(manager.addPolicer(makePolicer("export")), FbossError);
  EXPECT_EQ(manager.getPolicerHandle("export"), nullptr);
  EXPECT_TRUE(fs->policerManager.map().empty());
}
#endif

namespace {
class NoMirrorPolicerAsic : public FakeAsic {
 public:
  using FakeAsic::FakeAsic;
  bool isSupported(Feature feature) const override {
    return feature != Feature::MIRROR_SESSION_POLICER &&
        FakeAsic::isSupported(feature);
  }
};

class NoMirrorPolicerPlatform : public SaiFakePlatform {
 public:
  using SaiFakePlatform::SaiFakePlatform;
  HwAsic* getAsic() const override {
    return asic_.get();
  }

 private:
  void setupAsic(
      std::optional<int64_t> switchId,
      const cfg::SwitchInfo& switchInfo,
      std::optional<HwAsic::FabricNodeRole> /*fabricNodeRole*/) override {
    asic_ = std::make_unique<NoMirrorPolicerAsic>(switchId, switchInfo);
  }
  std::unique_ptr<NoMirrorPolicerAsic> asic_;
};
} // namespace

class UnsupportedMirrorPolicerTest : public MirrorManagerTest {
 public:
  std::unique_ptr<SaiPlatform> createSaiPlatformForTest(
      std::unique_ptr<PlatformProductInfo> productInfo) override {
    return std::make_unique<NoMirrorPolicerPlatform>(std::move(productInfo));
  }
};

TEST(MirrorPolicerCapabilityTest, enabledOnlyOnSupportedAsics) {
  for (auto type :
       {cfg::AsicType::ASIC_TYPE_FAKE,
        cfg::AsicType::ASIC_TYPE_FAKE_NO_WARMBOOT,
        cfg::AsicType::ASIC_TYPE_MOCK,
        cfg::AsicType::ASIC_TYPE_EBRO,
        cfg::AsicType::ASIC_TYPE_YUBA,
        cfg::AsicType::ASIC_TYPE_P200,
        cfg::AsicType::ASIC_TYPE_G202X,
        cfg::AsicType::ASIC_TYPE_CHENAB,
        cfg::AsicType::ASIC_TYPE_CHENAB2,
        cfg::AsicType::ASIC_TYPE_JERICHO2,
        cfg::AsicType::ASIC_TYPE_JERICHO3,
        cfg::AsicType::ASIC_TYPE_JERICHO4,
        cfg::AsicType::ASIC_TYPE_QUMRAN4D,
        cfg::AsicType::ASIC_TYPE_RAMON,
        cfg::AsicType::ASIC_TYPE_RAMON3,
        cfg::AsicType::ASIC_TYPE_ELBERT_8DD,
        cfg::AsicType::ASIC_TYPE_AGERA3,
        cfg::AsicType::ASIC_TYPE_TOMAHAWK,
        cfg::AsicType::ASIC_TYPE_TOMAHAWK3,
        cfg::AsicType::ASIC_TYPE_TOMAHAWK4,
        cfg::AsicType::ASIC_TYPE_TOMAHAWK5,
        cfg::AsicType::ASIC_TYPE_TOMAHAWK6,
        cfg::AsicType::ASIC_TYPE_TOMAHAWKULTRA1}) {
    cfg::SwitchInfo info;
    info.asicType() = type;
    info.switchType() = cfg::SwitchType::NPU;
    if (type == cfg::AsicType::ASIC_TYPE_JERICHO2 ||
        type == cfg::AsicType::ASIC_TYPE_JERICHO3 ||
        type == cfg::AsicType::ASIC_TYPE_JERICHO4 ||
        type == cfg::AsicType::ASIC_TYPE_QUMRAN4D) {
      info.switchType() = cfg::SwitchType::VOQ;
    } else if (
        type == cfg::AsicType::ASIC_TYPE_RAMON ||
        type == cfg::AsicType::ASIC_TYPE_RAMON3) {
      info.switchType() = cfg::SwitchType::FABRIC;
    } else if (
        type == cfg::AsicType::ASIC_TYPE_ELBERT_8DD ||
        type == cfg::AsicType::ASIC_TYPE_AGERA3) {
      info.switchType() = cfg::SwitchType::PHY;
    }
    info.switchMac() = "00:11:22:33:44:55";
    auto asic = HwAsic::makeAsic(
        0, info, std::nullopt, HwAsic::FabricNodeRole::SINGLE_STAGE_L1);
    EXPECT_EQ(
        asic->isSupported(HwAsic::Feature::MIRROR_SESSION_POLICER),
        type == cfg::AsicType::ASIC_TYPE_FAKE ||
            type == cfg::AsicType::ASIC_TYPE_FAKE_NO_WARMBOOT ||
            type == cfg::AsicType::ASIC_TYPE_EBRO)
        << asic->getAsicTypeStr();
  }
}

#if SAI_API_VERSION >= SAI_VERSION(1, 16, 0)
namespace {
std::shared_ptr<Policer> makeManagerPolicer(const std::string& label) {
  cfg::Policer config;
  config.label() = label;
  config.committedInformationRate() = 1000;
  config.committedBurstSize() = 100;
  return std::make_shared<Policer>(config);
}
} // namespace

TEST_F(MirrorManagerTest, renamePolicer) {
  auto oldPolicer = makeManagerPolicer("old");
  auto newPolicer = makeManagerPolicer("new");
  auto& manager = saiManagerTable->policerManager();
  manager.addPolicer(oldPolicer);
  const auto oldId = manager.getPolicerHandle("old")->policer->adapterKey();

  ASSERT_NO_THROW(manager.changePolicer(oldPolicer, newPolicer));

  EXPECT_EQ(manager.getPolicerHandle("old"), nullptr);
  const auto* handle = manager.getPolicerHandle("new");
  ASSERT_NE(handle, nullptr);
  EXPECT_NE(handle->policer->adapterKey(), oldId);
  EXPECT_FALSE(FakeSai::getInstance()->policerManager.exists(oldId));
  const SaiCharArray32 expectedLabel{'n', 'e', 'w'};
  EXPECT_EQ(
      saiApiTable->policerApi().getAttribute(
          handle->policer->adapterKey(), SaiPolicerTraits::Attributes::Label{}),
      expectedLabel);
}

TEST_F(MirrorManagerTest, renameToExistingPolicerKeepsBoth) {
  auto oldPolicer = makeManagerPolicer("old");
  auto newPolicer = makeManagerPolicer("new");
  auto& manager = saiManagerTable->policerManager();
  manager.addPolicer(oldPolicer);
  manager.addPolicer(newPolicer);
  const auto oldId = manager.getPolicerHandle("old")->policer->adapterKey();
  const auto newId = manager.getPolicerHandle("new")->policer->adapterKey();

  EXPECT_THROW(manager.changePolicer(oldPolicer, newPolicer), FbossError);

  ASSERT_NE(manager.getPolicerHandle("old"), nullptr);
  ASSERT_NE(manager.getPolicerHandle("new"), nullptr);
  EXPECT_EQ(manager.getPolicerHandle("old")->policer->adapterKey(), oldId);
  EXPECT_EQ(manager.getPolicerHandle("new")->policer->adapterKey(), newId);
}

TEST_F(MirrorManagerTest, changeMissingPolicer) {
  auto missingPolicer = makeManagerPolicer("missing");
  auto newPolicer = makeManagerPolicer("new");
  auto& manager = saiManagerTable->policerManager();

  EXPECT_THROW(manager.changePolicer(missingPolicer, newPolicer), FbossError);
  EXPECT_THROW(
      manager.changePolicer(missingPolicer, missingPolicer), FbossError);

  EXPECT_EQ(manager.getPolicerHandle("missing"), nullptr);
  EXPECT_EQ(manager.getPolicerHandle("new"), nullptr);
}
#endif

TEST_F(MirrorManagerTest, policerStateUpdatesRejectLocalMirrors) {
  ASSERT_TRUE(saiPlatform->getAsic()->isSupported(
      HwAsic::Feature::MIRROR_SESSION_POLICER));
  for (auto [type, expected] :
       {std::pair<Mirror::Type, bool>{Mirror::Type::SPAN, false},
        {Mirror::Type::ERSPAN, true},
        {Mirror::Type::SFLOW, true}}) {
    SCOPED_TRACE(type);
    checkPolicerStateUpdate(type, expected);
  }
}

TEST_F(MirrorManagerTest, unresolvedMirrorRequiresPolicerOnItsSwitch) {
  if (SAI_API_VERSION < SAI_VERSION(1, 16, 0)) {
    GTEST_SKIP() << "Named policers require SAI 1.16 or later";
  }
  auto* hwSwitch = saiPlatform->getHwSwitch();
  const auto base = getProgrammedState();
  const auto policy = makePolicer("export");
  const auto scope = scopeResolver().scope(policy);
  const auto mirror = makeGreMirror("gre", "export", false);
  ASSERT_FALSE(mirror->isResolved());

  auto withPolicer = base->clone();
  auto mirrors = std::make_shared<MultiSwitchMirrorMap>();
  mirrors->addNode(mirror, scope);
  withPolicer->resetMirrors(mirrors);
  auto policies = std::make_shared<MultiSwitchPolicerMap>();
  policies->addNode(policy, scope);
  withPolicer->resetPolicers(policies);
  withPolicer->publish();
  ASSERT_TRUE(hwSwitch->isValidStateUpdate(StateDelta(base, withPolicer)));

  auto removed = withPolicer->clone();
  removed->resetPolicers(std::make_shared<MultiSwitchPolicerMap>());
  ASSERT_EQ(removed->getMirrors(), withPolicer->getMirrors());
  EXPECT_FALSE(hwSwitch->isValidStateUpdate(StateDelta(withPolicer, removed)));

  auto wrongSwitch = withPolicer->clone();
  auto remotePolicies = std::make_shared<MultiSwitchPolicerMap>();
  remotePolicies->addNode(
      policy, HwSwitchMatcher(std::unordered_set<SwitchID>{SwitchID(1)}));
  wrongSwitch->resetPolicers(remotePolicies);
  ASSERT_EQ(wrongSwitch->getMirrors(), withPolicer->getMirrors());
  EXPECT_FALSE(
      hwSwitch->isValidStateUpdate(StateDelta(withPolicer, wrongSwitch)));
}

TEST_F(MirrorManagerTest, unusedPolicerStateUpdate) {
  checkPolicerOnlyStateUpdate();
}

TEST_F(UnsupportedMirrorPolicerTest, unusedPolicerDoesNotRequireMirrorSupport) {
  ASSERT_FALSE(saiPlatform->getAsic()->isSupported(
      HwAsic::Feature::MIRROR_SESSION_POLICER));
  checkPolicerOnlyStateUpdate();
}

TEST_F(UnsupportedMirrorPolicerTest, policerStateUpdatesRejectUnsupportedAsic) {
  ASSERT_FALSE(saiPlatform->getAsic()->isSupported(
      HwAsic::Feature::MIRROR_SESSION_POLICER));
  for (auto type : {Mirror::Type::ERSPAN, Mirror::Type::SFLOW}) {
    SCOPED_TRACE(type);
    checkPolicerStateUpdate(type, false);
  }
}

// A live config change that turns on sampling to a mirror on an existing port
// must program the sample packet object before the sample mirror session,
// and detach the sample mirror session before removing the sample packet.
TEST_F(MirrorManagerTest, changePortSamplingMirror) {
  std::string mirrorId1 = "mirror1";
  std::shared_ptr<Port> swPort1 = makePort(p0);
  saiManagerTable->portManager().addPort(swPort1);
  createTunnelMirror(
      SAI_MIRROR_SESSION_TYPE_SFLOW, mirrorId1, swPort1->getID());
  std::shared_ptr<Port> swPort2 = makePort(p1);
  saiManagerTable->portManager().addPort(swPort2);

  auto sampledPort = swPort2->clone();
  sampledPort->setIngressMirror(mirrorId1);
  sampledPort->setSflowIngressRate(100);
  sampledPort->setSampleDestination(cfg::SampleDestination::MIRROR);
  EXPECT_NO_THROW(
      saiManagerTable->portManager().changePort(swPort2, sampledPort));

  SaiPortHandle* portHandle =
      saiManagerTable->portManager().getPortHandle(sampledPort->getID());
  SaiMirrorHandle* mirrorHandle =
      saiManagerTable->mirrorManager().getMirrorHandle(mirrorId1);
  auto& portApi = saiApiTable->portApi();
  ASSERT_NE(portHandle->ingressSamplePacket, nullptr);
  EXPECT_EQ(
      portApi.getAttribute(
          portHandle->port->adapterKey(),
          SaiPortTraits::Attributes::IngressSamplePacketEnable{}),
      portHandle->ingressSamplePacket->adapterKey());
  auto gotSampleMirrorSaiIdList = portApi.getAttribute(
      portHandle->port->adapterKey(),
      SaiPortTraits::Attributes::IngressSampleMirrorSession{});
  ASSERT_EQ(gotSampleMirrorSaiIdList.size(), 1);
  EXPECT_EQ(gotSampleMirrorSaiIdList[0], mirrorHandle->adapterKey());
  EXPECT_TRUE(portHandle->mirrorInfo.isMirrorSampled());

  auto unsampledPort = sampledPort->clone();
  unsampledPort->setIngressMirror(std::nullopt);
  unsampledPort->setSflowIngressRate(0);
  unsampledPort->setSampleDestination(std::nullopt);
  EXPECT_NO_THROW(
      saiManagerTable->portManager().changePort(sampledPort, unsampledPort));
  EXPECT_EQ(
      portApi
          .getAttribute(
              portHandle->port->adapterKey(),
              SaiPortTraits::Attributes::IngressSampleMirrorSession{})
          .size(),
      0);
  EXPECT_EQ(
      portApi.getAttribute(
          portHandle->port->adapterKey(),
          SaiPortTraits::Attributes::IngressSamplePacketEnable{}),
      SAI_NULL_OBJECT_ID);
}
