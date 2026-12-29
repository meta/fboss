// Copyright 2004-present Facebook. All Rights Reserved.

#include <gtest/gtest.h>
#include <netinet/icmp6.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <mutex>
#include <string_view>

#include "fboss/agent/AsicUtils.h"
#include "fboss/agent/TxPacket.h"
#include "fboss/agent/packet/ICMPHdr.h"
#include "fboss/agent/packet/PktFactory.h"
#include "fboss/agent/state/StateUtils.h"
#include "fboss/agent/test/AgentHwTest.h"
#include "fboss/agent/test/EcmpSetupHelper.h"
#include "fboss/agent/test/TestUtils.h"
#include "fboss/agent/test/utils/ConfigUtils.h"
#include "fboss/agent/test/utils/CoppTestUtils.h"
#include "fboss/agent/test/utils/NeighborTestUtils.h"
#include "fboss/agent/test/utils/PacketSnooper.h"
#include "fboss/agent/test/utils/TrapPacketUtils.h"

#include "fboss/lib/CommonUtils.h"

/*
 * Adding a new flag which can be used to setup ports in non-loopback
 * mode. Some vendors have HwTests from OSS running in their environment
 * against simulator. This new option will provide a control plane
 * (from the test binary) to program forwarding plane (setup neighbors,
 * bringup ports etc.) of simulator. Once the dataplane is programmed,
 * network namespaces could be used to setup an environment to inject
 * traffic to the simulator. This can be used for throughput test of
 * ASIC simulator in the same env vendors use for regular HwTests.
 */
DEFINE_bool(disable_loopback, false, "Disable loopback on test ports");

using namespace ::testing;

namespace {
facebook::fboss::utility::NeighborInfo getNeighborInfo(
    const facebook::fboss::InterfaceID& interfaceId,
    const folly::IPAddress& ip,
    facebook::fboss::AgentEnsemble& ensemble) {
  auto state = ensemble.getProgrammedState();
  auto intf = state->getInterfaces()->getNodeIf(interfaceId);
  if (!intf) {
    throw facebook::fboss::FbossError("no such interface ", interfaceId);
  }
  auto switchId =
      ensemble.getSw()->getScopeResolver()->scope(intf, state).switchId();
  auto client = ensemble.getHwAgentTestClient(switchId);
  facebook::fboss::IfAndIP neighbor;
  neighbor.interfaceID() = interfaceId;
  neighbor.ip() = facebook::network::toBinaryAddress(ip);
  facebook::fboss::utility::NeighborInfo neighborInfo;
  client->sync_getNeighborInfo(neighborInfo, std::move(neighbor));
  return neighborInfo;
}
} // namespace

namespace facebook::fboss {

// The typed test parameter now encodes only the Port-vs-Trunk axis. Address
// family (v4/v6) is no longer a type parameter; each test exercises both
// families in a single setup/verify cycle via the template member helpers
// below.
struct PortNeighbor {
  static constexpr bool isTrunk = false;
};
struct TrunkNeighbor {
  static constexpr bool isTrunk = true;
};

const facebook::fboss::AggregatePortID kAggID{1};

using NeighborTypes = ::testing::Types<PortNeighbor, TrunkNeighbor>;

template <typename NeighborT>
class AgentNeighborTest : public AgentHwTest {
 protected:
  static auto constexpr programToTrunk = NeighborT::isTrunk;
  template <typename AddrT>
  using NeighborTableT = std::conditional_t<
      std::is_same_v<AddrT, folly::IPAddressV4>,
      ArpTable,
      NdpTable>;

  template <typename AddrT>
  static AddrT getNeighborAddressForFamily() {
    if constexpr (std::is_same_v<AddrT, folly::IPAddressV4>) {
      return folly::IPAddressV4("1.0.0.2");
    } else {
      return folly::IPAddressV6("1::2");
    }
  }

  template <typename AddrT>
  static AddrT getLinkLocalNeighborAddressForFamily() {
    if constexpr (std::is_same_v<AddrT, folly::IPAddressV4>) {
      return folly::IPAddressV4("192.168.0.1");
    } else {
      return folly::IPAddressV6("fe80::2ae7:1dff:fe73:f21a");
    }
  }

  void setCmdLineFlagOverrides() const override {
    AgentHwTest::setCmdLineFlagOverrides();
  }

  std::vector<ProductionFeature> getProductionFeaturesVerified()
      const override {
    std::vector<ProductionFeature> features = {
        ProductionFeature::L3_FORWARDING};
    features.push_back(ProductionFeature::INTERFACE_NEIGHBOR_TABLE);

    if (programToTrunk) {
      features.push_back(ProductionFeature::LAG);
    }
    return features;
  }

  cfg::SwitchConfig initialConfig(
      const AgentEnsemble& ensemble) const override {
    auto switchId = getSwitchIdUnderTest(ensemble);
    auto asic = ensemble.getSw()->getHwAsicTable()->getHwAsic(switchId);
    auto ports = ensemble.masterLogicalPortIds({switchId});
    std::vector<PortID> members;
    std::vector<utility::AggregatePortInfo> aggPorts;
    if (programToTrunk) {
      // Keep member size to be less than/equal to HW limitation, but first add
      // the two ports for testing. Only use ports from masterLogicalPortIds()
      // which are scoped to the test switch ID, to avoid adding ports from
      // other switches in multi-NPU setups.
      // Only use INTERFACE_PORT ports for aggPorts
      auto masterPorts = ensemble.masterLogicalInterfacePortIds({switchId});
      std::set<int> portSet{masterPorts[0], masterPorts[1]};
      int idx = 0;
      while (portSet.size() < std::min(
                                  asic->getMaxLagMemberSize(),
                                  static_cast<uint32_t>(masterPorts.size()))) {
        portSet.insert(masterPorts[idx]);
        idx++;
      }
      for (auto member : portSet) {
        members.emplace_back(member);
      }
      aggPorts = {{kAggID, members}};
    }
    return utility::oneAggregatePortPerInterfaceConfig(
        ensemble.getSw(), programToTrunk ? members : ports, aggPorts);
  }

  InterfaceID kIntfID() const {
    auto switchType =
        checkSameAndGetAsicForTesting(getAgentEnsemble()->getL3Asics())
            ->getSwitchType();
    if (switchType == cfg::SwitchType::NPU) {
      auto portId = portIdsForTest()[0];
      auto switchId = getAgentEnsemble()
                          ->getSw()
                          ->getScopeResolver()
                          ->scope(portId)
                          .switchId();
      return utility::firstInterfaceIDWithPorts(getProgrammedState(), switchId);
    } else if (switchType == cfg::SwitchType::VOQ) {
      CHECK(!programToTrunk) << " Trunks not supported yet on VOQ switches";
      auto portId = this->portDescriptor().phyPortID();
      return InterfaceID((*getProgrammedState()
                               ->getPorts()
                               ->getNodeIf(portId)
                               ->getInterfaceIDs()
                               .begin()));
    }
    XLOG(FATAL) << "Unexpected switch type " << static_cast<int>(switchType);
  }

  std::vector<PortID> portIdsForTest() const {
    if (FLAGS_hyper_port) {
      return masterLogicalHyperPortIds();
    }
    return masterLogicalInterfacePortIds();
  }

  PortDescriptor portDescriptor() const {
    if (programToTrunk) {
      return PortDescriptor(kAggID);
    }
    return PortDescriptor(portIdsForTest()[0]);
  }

  template <typename AddrT>
  auto getNeighborTable(std::shared_ptr<SwitchState> state) {
    auto switchType =
        checkSameAndGetAsicForTesting(getAgentEnsemble()->getL3Asics())
            ->getSwitchType();

    if (switchType == cfg::SwitchType::VOQ ||
        switchType == cfg::SwitchType::NPU) {
      return state->getInterfaces()
          ->getNode(kIntfID())
          ->template getNeighborEntryTable<AddrT>()
          ->modify(kIntfID(), &state);
    }

    XLOG(FATAL) << "Unexpected switch type " << static_cast<int>(switchType);
  }
  template <typename AddrT>
  std::shared_ptr<SwitchState> addNeighbor(
      const std::shared_ptr<SwitchState>& inState,
      bool linkLocal = false) {
    auto ip = getNeighborAddress<AddrT>(linkLocal);
    auto outState{inState->clone()};
    auto neighborTable = getNeighborTable<AddrT>(outState);
    neighborTable->addPendingEntry(ip, kIntfID());
    return outState;
  }

  template <typename AddrT>
  std::shared_ptr<SwitchState> removeNeighbor(
      const std::shared_ptr<SwitchState>& inState,
      bool linkLocal = false) {
    auto ip = getNeighborAddress<AddrT>(linkLocal);
    auto outState{inState->clone()};

    auto neighborTable = getNeighborTable<AddrT>(outState);
    auto intf = outState->getInterfaces()->getNode(kIntfID());
    if (intf->needL2EntryForNeighbor()) {
      outState = utility::NeighborTestUtils::pruneMacEntryForDelNbrEntry(
          outState, intf->getVlanID(), neighborTable->getEntryIf(ip));
    }
    neighborTable->removeEntry(ip);
    return outState;
  }

  template <typename AddrT>
  std::shared_ptr<SwitchState> resolveNeighbor(
      const std::shared_ptr<SwitchState>& inState,
      std::optional<cfg::AclLookupClass> lookupClass = std::nullopt,
      bool linkLocal = false) {
    auto ip = getNeighborAddress<AddrT>(linkLocal);
    auto outState{inState->clone()};
    auto neighborTable = getNeighborTable<AddrT>(outState);
    auto switchType =
        checkSameAndGetAsicForTesting(this->getAgentEnsemble()->getL3Asics())
            ->getSwitchType();
    PortDescriptor port = portDescriptor();
    SystemPortID systemPortID;
    // VOQ switches stores system port ID in switch state
    if (switchType == cfg::SwitchType::VOQ) {
      systemPortID = SystemPortID(kIntfID());
      port = PortDescriptor(SystemPortID(systemPortID));
    }

    neighborTable->updateEntry(
        ip,
        kNeighborMac,
        port,
        kIntfID(),
        NeighborState::REACHABLE,
        lookupClass);

    auto intf = outState->getInterfaces()->getNode(kIntfID());
    if (intf->needL2EntryForNeighbor()) {
      outState = utility::NeighborTestUtils::addMacEntryForNewNbrEntry(
          outState, intf->getVlanID(), neighborTable->getEntryIf(ip));
    }
    return outState;
  }

  template <typename AddrT>
  std::shared_ptr<SwitchState> unresolveNeighbor(
      const std::shared_ptr<SwitchState>& inState,
      bool linkLocal = false) {
    return addNeighbor<AddrT>(
        removeNeighbor<AddrT>(inState, linkLocal), linkLocal);
  }

  template <typename AddrT>
  void verifyClassId(int classID, bool linkLocal = false) {
    /*
     * Queue-per-host classIDs are only supported for physical ports.
     * Pending entry should not have a classID (0) associated with it.
     * Resolved entry should have a classID associated with it.
     */
    WITH_RETRIES({
      auto neighborInfo = getNeighborInfo(
          kIntfID(), getNeighborAddress<AddrT>(linkLocal), *getAgentEnsemble());
      EXPECT_EVENTUALLY_TRUE(neighborInfo.classId().has_value());
      if (neighborInfo.classId().has_value()) {
        EXPECT_EVENTUALLY_TRUE(
            programToTrunk || classID == neighborInfo.classId().value());
      }
    });
  }

  template <typename AddrT>
  bool nbrExists(bool linkLocal = false) {
    auto neighborInfo = getNeighborInfo(
        kIntfID(), getNeighborAddress<AddrT>(linkLocal), *getAgentEnsemble());
    return *neighborInfo.exists();
  }
  template <typename AddrT>
  AddrT getNeighborAddress(bool linkLocal) const {
    return linkLocal ? getLinkLocalNeighborAddressForFamily<AddrT>()
                     : getNeighborAddressForFamily<AddrT>();
  }

  template <typename AddrT>
  bool isProgrammedToCPU(bool linkLocal = false) {
    auto neighborInfo = getNeighborInfo(
        kIntfID(), getNeighborAddress<AddrT>(linkLocal), *getAgentEnsemble());
    return *neighborInfo.isProgrammedToCpu();
  }

  const folly::MacAddress kNeighborMac{"2:3:4:5:6:7"};
  const cfg::AclLookupClass kLookupClass{
      cfg::AclLookupClass::CLASS_QUEUE_PER_HOST_QUEUE_2};
  const cfg::AclLookupClass kLookupClass2{
      cfg::AclLookupClass::CLASS_QUEUE_PER_HOST_QUEUE_3};
};

template <typename NeighborT>
class AgentNeighborResolutionTest : public AgentNeighborTest<NeighborT> {
 protected:
  void setCmdLineFlagOverrides() const override {
    AgentHwTest::setCmdLineFlagOverrides();
    // Enable neighbor cache so that class id is set
    FLAGS_disable_neighbor_updates = false;
    // enable neighbor update failure protection
    FLAGS_enable_hw_update_protection = true;
  }

  // Get the neighbor cache for the given address family
  template <typename AddrT>
  auto getNeighborCache() {
    auto switchType =
        checkSameAndGetAsicForTesting(this->getAgentEnsemble()->getL3Asics())
            ->getSwitchType();

    if constexpr (std::is_same_v<AddrT, folly::IPAddressV6>) {
      if (switchType == cfg::SwitchType::VOQ ||
          switchType == cfg::SwitchType::NPU) {
        return this->getSw()
            ->getNeighborUpdater()
            ->getNdpCacheDataForIntf()
            .get();
      } else {
        XLOG(FATAL) << "Unexpected switch type "
                    << static_cast<int>(switchType);
      }
    } else if constexpr (std::is_same_v<AddrT, folly::IPAddressV4>) {
      if (switchType == cfg::SwitchType::VOQ ||
          switchType == cfg::SwitchType::NPU) {
        return this->getSw()
            ->getNeighborUpdater()
            ->getArpCacheDataForIntf()
            .get();
      } else {
        XLOG(FATAL) << "Unexpected switch type "
                    << static_cast<int>(switchType);
      }
    } else {
      XLOG(FATAL) << "Unsupported address type";
    }
  }

  // Verify that neighbor entries are programmed in the neighbor cache and
  // switchState neighbor table has the correct port
  template <typename AddrT>
  void verifyNeighborCache(
      const PortDescriptor& port,
      const std::shared_ptr<SwitchState>& inState) {
    auto outState{inState->clone()};
    auto ipAddress = this->template getNeighborAddress<AddrT>(false);
    auto neighborTable = this->template getNeighborTable<AddrT>(outState);
    auto switchType =
        checkSameAndGetAsicForTesting(this->getAgentEnsemble()->getL3Asics())
            ->getSwitchType();

    WITH_RETRIES({
      auto neighborCache = getNeighborCache<AddrT>();

      auto cacheEntry = std::find_if(
          neighborCache.begin(),
          neighborCache.end(),
          [&ipAddress](const auto& entry) {
            return entry.ip() == network::toBinaryAddress(ipAddress);
          });
      EXPECT_EVENTUALLY_TRUE(cacheEntry != neighborCache.end());
      auto nbrEntry = neighborTable->getEntryIf(ipAddress);
      EXPECT_EVENTUALLY_TRUE(nbrEntry != nullptr);

      if (nbrEntry) {
        XLOG(DBG2) << "NDP : " << ipAddress.str() << " " << nbrEntry->str()
                   << " port " << nbrEntry->getPort().intID() << " port type "
                   << (int)nbrEntry->getPort().type();
        XLOG(DBG2) << "Neighbor port in cache: " << cacheEntry->port().value()
                   << " Port in switchState: " << port.intID();
        if (switchType == cfg::SwitchType::VOQ) {
          // VOQ switches store physical port ID in neighbor cache
          EXPECT_EVENTUALLY_EQ(cacheEntry->port().value(), port.intID());
          // VOQ switches store system port ID in switch state which is same as
          // interface ID
          EXPECT_EVENTUALLY_EQ(
              nbrEntry->getPort().intID(), cacheEntry->interfaceID().value());
        } else {
          EXPECT_EVENTUALLY_EQ(
              cacheEntry->port().value(), nbrEntry->getPort().intID());
        }
      }
    });
  }

  // Populate the neighbor cache from the switchState
  template <typename AddrT>
  void populateNeighborsCache(const PortDescriptor& port) {
    auto interface =
        this->getProgrammedState()->getInterfaces()->getNodeIf(this->kIntfID());
    if constexpr (std::is_same_v<AddrT, folly::IPAddressV6>) {
      this->populateNdpNeighborsToCache(interface);
    } else if constexpr (std::is_same_v<AddrT, folly::IPAddressV4>) {
      this->populateArpNeighborsToCache(interface);
    }
  }
};

TYPED_TEST_SUITE(AgentNeighborTest, NeighborTypes);

TYPED_TEST(AgentNeighborTest, AddPendingEntry) {
  auto setup = [this]() {
    this->applyNewState([&](const std::shared_ptr<SwitchState>& in) {
      auto state = this->template addNeighbor<folly::IPAddressV4>(in);
      return this->template addNeighbor<folly::IPAddressV6>(state);
    });
  };
  auto verify = [this]() {
    {
      SCOPED_TRACE("v4");
      EXPECT_TRUE(this->template isProgrammedToCPU<folly::IPAddressV4>());
    }
    {
      SCOPED_TRACE("v6");
      EXPECT_TRUE(this->template isProgrammedToCPU<folly::IPAddressV6>());
    }
  };
  this->verifyAcrossWarmBoots(setup, verify);
}

TYPED_TEST(AgentNeighborTest, ResolvePendingEntry) {
  auto setup = [this]() {
    this->applyNewState([&](const std::shared_ptr<SwitchState>& in) {
      auto state = this->template addNeighbor<folly::IPAddressV4>(in);
      state = this->template resolveNeighbor<folly::IPAddressV4>(state);
      state = this->template addNeighbor<folly::IPAddressV6>(state);
      return this->template resolveNeighbor<folly::IPAddressV6>(state);
    });
  };
  auto verify = [this]() {
    {
      SCOPED_TRACE("v4");
      EXPECT_FALSE(this->template isProgrammedToCPU<folly::IPAddressV4>());
    }
    {
      SCOPED_TRACE("v6");
      EXPECT_FALSE(this->template isProgrammedToCPU<folly::IPAddressV6>());
    }
  };
  this->verifyAcrossWarmBoots(setup, verify);
}

TYPED_TEST(AgentNeighborTest, ResolveLinkLocalEntry) {
  bool linkLocal = true;
  auto setup = [this, linkLocal]() {
    this->applyNewState([&](const std::shared_ptr<SwitchState>& in) {
      auto state =
          this->template addNeighbor<folly::IPAddressV4>(in, linkLocal);
      state = this->template resolveNeighbor<folly::IPAddressV4>(
          state, std::nullopt, linkLocal);
      state = this->template addNeighbor<folly::IPAddressV6>(state, linkLocal);
      return this->template resolveNeighbor<folly::IPAddressV6>(
          state, std::nullopt, linkLocal);
    });
  };
  // LL neighbors are not programmed in HW. So
  // there is nothing to verify. However we must
  // be able to come up and WB with LL neighbors
  // present
  this->verifyAcrossWarmBoots(setup, []() {});
}

TYPED_TEST(AgentNeighborTest, UnresolveResolvedEntry) {
  auto setup = [this]() {
    this->applyNewState([&](const std::shared_ptr<SwitchState>& in) {
      auto state = this->template resolveNeighbor<folly::IPAddressV4>(
          this->template addNeighbor<folly::IPAddressV4>(in));
      state = this->template unresolveNeighbor<folly::IPAddressV4>(state);
      state = this->template resolveNeighbor<folly::IPAddressV6>(
          this->template addNeighbor<folly::IPAddressV6>(state));
      return this->template unresolveNeighbor<folly::IPAddressV6>(state);
    });
  };
  auto verify = [this]() {
    {
      SCOPED_TRACE("v4");
      EXPECT_TRUE(this->template isProgrammedToCPU<folly::IPAddressV4>());
    }
    {
      SCOPED_TRACE("v6");
      EXPECT_TRUE(this->template isProgrammedToCPU<folly::IPAddressV6>());
    }
  };
  this->verifyAcrossWarmBoots(setup, verify);
}

TYPED_TEST(AgentNeighborTest, ResolveThenUnresolveEntry) {
  auto setup = [this]() {
    this->applyNewState([&](const std::shared_ptr<SwitchState>& in) {
      auto state = this->template resolveNeighbor<folly::IPAddressV4>(
          this->template addNeighbor<folly::IPAddressV4>(in));
      return this->template resolveNeighbor<folly::IPAddressV6>(
          this->template addNeighbor<folly::IPAddressV6>(state));
    });
    this->applyNewState([&](const std::shared_ptr<SwitchState>& in) {
      auto state = this->template unresolveNeighbor<folly::IPAddressV4>(in);
      return this->template unresolveNeighbor<folly::IPAddressV6>(state);
    });
  };
  auto verify = [this]() {
    {
      SCOPED_TRACE("v4");
      EXPECT_TRUE(this->template isProgrammedToCPU<folly::IPAddressV4>());
    }
    {
      SCOPED_TRACE("v6");
      EXPECT_TRUE(this->template isProgrammedToCPU<folly::IPAddressV6>());
    }
  };
  this->verifyAcrossWarmBoots(setup, verify);
}

TYPED_TEST(AgentNeighborTest, RemoveResolvedEntry) {
  auto setup = [this]() {
    this->applyNewState([&](const std::shared_ptr<SwitchState>& in) {
      auto state = this->template resolveNeighbor<folly::IPAddressV4>(
          this->template addNeighbor<folly::IPAddressV4>(in));
      state = this->template removeNeighbor<folly::IPAddressV4>(state);
      state = this->template resolveNeighbor<folly::IPAddressV6>(
          this->template addNeighbor<folly::IPAddressV6>(state));
      return this->template removeNeighbor<folly::IPAddressV6>(state);
    });
  };
  auto verify = [this]() {
    {
      SCOPED_TRACE("v4");
      EXPECT_FALSE(this->template nbrExists<folly::IPAddressV4>());
    }
    {
      SCOPED_TRACE("v6");
      EXPECT_FALSE(this->template nbrExists<folly::IPAddressV6>());
    }
  };
  this->verifyAcrossWarmBoots(setup, verify);
}

TYPED_TEST(AgentNeighborTest, AddPendingRemovedEntry) {
  auto setup = [this]() {
    this->applyNewState([&](const std::shared_ptr<SwitchState>& in) {
      auto state = this->template resolveNeighbor<folly::IPAddressV4>(
          this->template addNeighbor<folly::IPAddressV4>(in));
      state = this->template removeNeighbor<folly::IPAddressV4>(state);
      state = this->template resolveNeighbor<folly::IPAddressV6>(
          this->template addNeighbor<folly::IPAddressV6>(state));
      return this->template removeNeighbor<folly::IPAddressV6>(state);
    });
    this->applyNewState([&](const std::shared_ptr<SwitchState>& in) {
      auto state = this->template addNeighbor<folly::IPAddressV4>(in);
      return this->template addNeighbor<folly::IPAddressV6>(state);
    });
  };
  auto verify = [this]() {
    {
      SCOPED_TRACE("v4");
      EXPECT_TRUE(this->template isProgrammedToCPU<folly::IPAddressV4>());
    }
    {
      SCOPED_TRACE("v6");
      EXPECT_TRUE(this->template isProgrammedToCPU<folly::IPAddressV6>());
    }
  };
  this->verifyAcrossWarmBoots(setup, verify);
}

TYPED_TEST(AgentNeighborTest, LinkDownOnResolvedEntry) {
  auto setup = [this]() {
    this->applyNewState([&](const std::shared_ptr<SwitchState>& in) {
      auto state = this->template addNeighbor<folly::IPAddressV4>(in);
      state = this->template resolveNeighbor<folly::IPAddressV4>(state);
      state = this->template addNeighbor<folly::IPAddressV6>(state);
      return this->template resolveNeighbor<folly::IPAddressV6>(state);
    });
    this->bringDownPort(this->portIdsForTest()[0]);
  };
  auto verify = [this]() {
    // There is a behavior differnce b/w SAI and BcmSwitch on link down
    // w.r.t. to neighbor entries. In BcmSwitch, we leave the nbr entries
    // intact and rely on SwSwitch to prune them. In SaiSwitch we prune
    // the fdb and neighbor entries on in SaiSwitch itself
    {
      SCOPED_TRACE("v4");
      if (this->template nbrExists<folly::IPAddressV4>()) {
        // egress to neighbor entry is not updated on link down
        // if it is not part of ecmp group
        EXPECT_FALSE(this->template isProgrammedToCPU<folly::IPAddressV4>());
      }
    }
    {
      SCOPED_TRACE("v6");
      if (this->template nbrExists<folly::IPAddressV6>()) {
        EXPECT_FALSE(this->template isProgrammedToCPU<folly::IPAddressV6>());
      }
    }
  };
  this->verifyAcrossWarmBoots(setup, verify);
}

TYPED_TEST(AgentNeighborTest, LinkDownAndUpOnResolvedEntry) {
  auto setup = [this]() {
    this->applyNewState([&](const std::shared_ptr<SwitchState>& in) {
      auto state = this->template addNeighbor<folly::IPAddressV4>(in);
      state = this->template resolveNeighbor<folly::IPAddressV4>(state);
      state = this->template addNeighbor<folly::IPAddressV6>(state);
      return this->template resolveNeighbor<folly::IPAddressV6>(state);
    });
    this->bringDownPort(this->portIdsForTest()[0]);
    this->bringUpPort(this->portIdsForTest()[0]);
  };
  auto verify = [this]() {
    // There is a behavior differnce b/w SAI and BcmSwitch on link down
    // w.r.t. to neighbor entries. In BcmSwitch, we leave the nbr entries
    // intact and rely on SwSwitch to prune them. In SaiSwitch we prune
    // the fdb and neighbor entries on in SaiSwitch itself
    {
      SCOPED_TRACE("v4");
      if (this->template nbrExists<folly::IPAddressV4>()) {
        // egress to neighbor entry is not updated on link down
        // if it is not part of ecmp group
        EXPECT_FALSE(this->template isProgrammedToCPU<folly::IPAddressV4>());
      }
    }
    {
      SCOPED_TRACE("v6");
      if (this->template nbrExists<folly::IPAddressV6>()) {
        EXPECT_FALSE(this->template isProgrammedToCPU<folly::IPAddressV6>());
      }
    }
  };

  this->verifyAcrossWarmBoots(setup, verify);
}

TYPED_TEST_SUITE(AgentNeighborResolutionTest, NeighborTypes);
// This test verifies that the neighbor cache is populated correctly
// from the switchState. This is done by adding a neighbor entry
// and then populating the cache. The cache is then verified to
// have the correct port associated with the neighbor entry
TYPED_TEST(AgentNeighborResolutionTest, ResolveNeighborAndCheckCache) {
  auto setup = [this]() {
    this->applyNewState([&](const std::shared_ptr<SwitchState>& in) {
      auto state = this->template resolveNeighbor<folly::IPAddressV4>(
          this->template addNeighbor<folly::IPAddressV4>(in));
      return this->template resolveNeighbor<folly::IPAddressV6>(
          this->template addNeighbor<folly::IPAddressV6>(state));
    });

    this->template populateNeighborsCache<folly::IPAddressV4>(
        this->portDescriptor());
    this->template populateNeighborsCache<folly::IPAddressV6>(
        this->portDescriptor());
  };
  auto verify = [this]() {
    {
      SCOPED_TRACE("v4");
      this->template verifyNeighborCache<folly::IPAddressV4>(
          this->portDescriptor(), this->getProgrammedState());
    }
    {
      SCOPED_TRACE("v6");
      this->template verifyNeighborCache<folly::IPAddressV6>(
          this->portDescriptor(), this->getProgrammedState());
    }
  };
  this->verifyAcrossWarmBoots(setup, verify);
}

class AgentNdpFastGpuNeighborProbingTest
    : public AgentNeighborResolutionTest<PortNeighbor> {
 protected:
  static constexpr int kConfiguredMaxNeighborProbes = 8;
  static constexpr int kGpuMaxNeighborProbes = 5;
  static constexpr int kReachableTimeoutSeconds = 16;
  static constexpr int kFastReachableTimeoutSeconds = 3;

  void setCmdLineFlagOverrides() const override {
    AgentNeighborResolutionTest<PortNeighbor>::setCmdLineFlagOverrides();
    FLAGS_ndp_static_neighbor = true;
    FLAGS_ndp_fast_gpu_neighbor_probing = true;
    FLAGS_ndp_demote_unresponsive_desired_peer = true;
    FLAGS_max_punt_neighbor_probes = 0;
    FLAGS_disable_neighbor_solicitation = false;
  }

  std::vector<ProductionFeature> getProductionFeaturesVerified()
      const override {
    return {
        ProductionFeature::L3_FORWARDING,
        ProductionFeature::INTERFACE_NEIGHBOR_TABLE,
        ProductionFeature::COPP};
  }

  cfg::SwitchConfig initialConfig(
      const AgentEnsemble& ensemble) const override {
    auto config =
        AgentNeighborResolutionTest<PortNeighbor>::initialConfig(ensemble);
    utility::setDefaultCpuTrafficPolicyConfig(
        config, ensemble.getL3Asics(), ensemble.isSai());
    utility::addCpuQueueConfig(config, ensemble.getL3Asics(), ensemble.isSai());
    const auto* asic = checkSameAndGetAsicForTesting(ensemble.getL3Asics());
    if (asic->getAsicVendor() == cfg::AsicVendor::ASIC_VENDOR_TAJO) {
      utility::addTrapPacketAcl(
          asic,
          &config,
          folly::CIDRNetwork{peerIP(), 128},
          cfg::ToCpuAction::TRAP);
    }
    config.maxNeighborProbes() = kConfiguredMaxNeighborProbes;
    config.arpTimeoutSeconds() = kReachableTimeoutSeconds;
    for (auto& intf : *config.interfaces()) {
      intf.ndp() = cfg::NdpConfig();
      intf.ndp()->routerAdvertisementSeconds() = 0;
      intf.desiredPeerAddressIPv6().reset();
    }
    return config;
  }

  folly::IPAddressV6 localIP() const {
    return folly::IPAddressV6("fd00:fb05::1");
  }

  folly::IPAddressV6 peerIP() const {
    return folly::IPAddressV6("fd00:fb05::2");
  }

  auto peerHardwareInfo() {
    return getNeighborInfo(kIntfID(), peerIP(), *getAgentEnsemble());
  }

  auto programmedPeer() {
    return getProgrammedState()
        ->getInterfaces()
        ->getNode(kIntfID())
        ->getNdpTable()
        ->getEntryIf(peerIP());
  }

  folly::MacAddress probeMac() const {
    // The target is not a local IP, so the agent must not answer it.
    return getProgrammedState()->getInterfaces()->getNode(kIntfID())->getMac();
  }

  void configureDesiredPeer() {
    auto config = initialConfig(*getAgentEnsemble());
    auto intf = std::find_if(
        config.interfaces()->begin(),
        config.interfaces()->end(),
        [this](const auto& entry) {
          return InterfaceID(*entry.intfID()) == kIntfID();
        });
    ASSERT_NE(intf, config.interfaces()->end());
    intf->ipAddresses() = {localIP().str() + "/64", "10.252.0.1/24"};
    intf->desiredPeerAddressIPv6() = peerIP().str() + "/64";
    applyNewConfig(config);
    waitForNeighborCacheThread(getSw());
    ASSERT_TRUE(
        getSw()->hasQualifiedConfiguredDesiredPeer(kIntfID(), peerIP()));
    auto interface = getProgrammedState()->getInterfaces()->getNode(kIntfID());
    ASSERT_TRUE(interface->canReachAddress(peerIP()));
    ASSERT_FALSE(interface->getNdpResponseTable()->getEntry(peerIP()));
  }

  std::optional<NdpEntryThrift> cacheEntry(const folly::IPAddressV6& ip) {
    auto cache = getNeighborCache<folly::IPAddressV6>();
    auto entry = std::find_if(cache.begin(), cache.end(), [&](const auto& nbr) {
      return InterfaceID(*nbr.interfaceID()) == kIntfID() &&
          nbr.ip() == network::toBinaryAddress(ip);
    });
    return entry == cache.end() ? std::nullopt : std::make_optional(*entry);
  }

  std::chrono::steady_clock::time_point seedPeer(bool resolved) {
    captureArmed_.store(false);
    getSw()->getNeighborUpdater()->flushEntryForIntf(kIntfID(), peerIP()).get();
    waitForStateUpdates(getSw());
    captureArmed_.store(true);
    const auto start = std::chrono::steady_clock::now();
    if (resolved) {
      getSw()
          ->getNeighborUpdater()
          ->receivedNdpMineForIntf(
              kIntfID(),
              peerIP(),
              probeMac(),
              portDescriptor(),
              ICMPv6Type::ICMPV6_TYPE_NDP_NEIGHBOR_ADVERTISEMENT,
              ND_NA_FLAG_SOLICITED | ND_NA_FLAG_OVERRIDE)
          .get();
    } else {
      getSw()
          ->getNeighborUpdater()
          ->resolveNdpForIntf(kIntfID(), peerIP(), portDescriptor().phyPortID())
          .get();
    }
    waitForStateUpdates(getSw());
    return start;
  }

  void verifyPendingPeerPreserved() {
    WITH_RETRIES({
      auto entry = cacheEntry(peerIP());
      ASSERT_EVENTUALLY_TRUE(entry.has_value());
      EXPECT_EVENTUALLY_EQ(*entry->state(), "INCOMPLETE");
      EXPECT_EVENTUALLY_EQ(*entry->probesLeft(), 1);
      EXPECT_EVENTUALLY_EQ(
          *entry->maxNeighborProbes(), kConfiguredMaxNeighborProbes);
      // CPU-port pending entries are cache-only, not SwitchState/HW entries.
      EXPECT_EVENTUALLY_EQ(*entry->port(), 0);
      EXPECT_EVENTUALLY_FALSE(programmedPeer());
      EXPECT_EVENTUALLY_FALSE(*peerHardwareInfo().exists());
    });
  }

  void verifyPeerStillForwarding(const folly::MacAddress& mac) {
    auto nbr = programmedPeer();
    ASSERT_TRUE(nbr);
    EXPECT_FALSE(nbr->isPending());
    EXPECT_EQ(nbr->getMac(), mac);
    auto expectedPort =
        checkSameAndGetAsicForTesting(getAgentEnsemble()->getL3Asics())
                ->getSwitchType() == cfg::SwitchType::VOQ
        ? PortDescriptor(SystemPortID(kIntfID()))
        : portDescriptor();
    EXPECT_EQ(nbr->getPort(), expectedPort);
    const auto hw = peerHardwareInfo();
    EXPECT_TRUE(*hw.exists());
    EXPECT_FALSE(*hw.isProgrammedToCpu());
  }

  void verifyPeerDemoted() {
    WITH_RETRIES_N_TIMED(61, std::chrono::milliseconds(100), {
      auto entry = cacheEntry(peerIP());
      ASSERT_EVENTUALLY_TRUE(entry.has_value());
      EXPECT_EVENTUALLY_EQ(*entry->state(), "INCOMPLETE");
      auto nbr = programmedPeer();
      ASSERT_EVENTUALLY_TRUE(nbr);
      EXPECT_EVENTUALLY_TRUE(nbr->isPending());
      const auto hw = peerHardwareInfo();
      // SAI removes the neighbor; BCM can retain a host entry that punts.
      if (getAgentEnsemble()->isSai()) {
        EXPECT_EVENTUALLY_FALSE(*hw.exists());
      } else {
        EXPECT_EVENTUALLY_TRUE(!*hw.exists() || *hw.isProgrammedToCpu());
      }
    });
  }

  void sendPeerAdvertisement() {
    auto pkt = utility::makeNeighborAdvertisement(
        getSw(),
        getSw()->getVlanIDForTx(kIntfID()),
        kNeighborMac,
        probeMac(),
        peerIP(),
        localIP());
    ASSERT_TRUE(
        getSw()->sendPacketOutOfPortAsync(
            std::move(pkt), portDescriptor().phyPortID()));
  }

  void waitForPeerState(std::string_view state) {
    WITH_RETRIES_N_TIMED(61, std::chrono::milliseconds(100), {
      auto entry = cacheEntry(peerIP());
      ASSERT_EVENTUALLY_TRUE(entry.has_value());
      ASSERT_EVENTUALLY_EQ(*entry->state(), state);
    });
  }

  void verifyPeerDemotedAfterKeepaliveStops() {
    getSw()->getNeighborUpdater()->flushEntryForIntf(kIntfID(), peerIP()).get();
    waitForStateUpdates(getSw());
    ASSERT_NO_FATAL_FAILURE(sendPeerAdvertisement());
    ASSERT_NO_FATAL_FAILURE(waitForPeerState("PROBE"));

    ASSERT_NO_FATAL_FAILURE(sendPeerAdvertisement());
    ASSERT_NO_FATAL_FAILURE(waitForPeerState("REACHABLE"));
    waitForStateUpdates(getSw());
    ASSERT_NO_FATAL_FAILURE(verifyPeerStillForwarding(kNeighborMac));

    // No more advertisements: the refreshed peer should exhaust its probes.
    ASSERT_NO_FATAL_FAILURE(waitForPeerState("PROBE"));
    verifyPeerDemoted();
  }

  utility::PacketComparatorFn probeComparator(bool resolved) {
    return [this, ip = peerIP(), mac = probeMac(), resolved](
               const utility::EthFrame&, const utility::EthFrame& frame) {
      auto v6 = frame.v6PayLoad();
      if (!captureArmed_.load() || !v6 || frame.header().getSrcMac() != mac ||
          v6->header().hopLimit != 255 ||
          v6->header().nextHeader != IPPROTO_ICMPV6 ||
          v6->header().payloadLength < 24 ||
          v6->header().dstAddr !=
              (resolved ? ip : ip.getSolicitedNodeAddress())) {
        return false;
      }
      auto packet = frame.toIOBuf();
      folly::io::Cursor cursor(packet.get());
      cursor.skip(frame.header().size() + v6->header().size());
      if (cursor.read<uint8_t>() !=
          static_cast<uint8_t>(
              ICMPv6Type::ICMPV6_TYPE_NDP_NEIGHBOR_SOLICITATION)) {
        return false;
      }
      cursor.skip(7); // ICMP code/checksum and NS reserved word
      auto target = ip.toByteArray();
      cursor.pull(target.data(), target.size());
      if (target != ip.toByteArray()) {
        return false;
      }
      std::lock_guard<std::mutex> lock(probeTimesMutex_);
      probeTimes_.push_back(std::chrono::steady_clock::now());
      return true;
    };
  }

  bool consumeProbe(
      utility::SwSwitchPacketSnooper& snooper,
      uint32_t packetTimeoutSeconds) {
    if (!snooper.waitForPacket(packetTimeoutSeconds).has_value()) {
      return false;
    }
    ++probesConsumed_;
    return true;
  }

  std::chrono::steady_clock::time_point probeTimestamp(size_t index) {
    std::lock_guard<std::mutex> lock(probeTimesMutex_);
    return probeTimes_.at(index);
  }

  void verifyProbeCadence(
      utility::SwSwitchPacketSnooper& snooper,
      int probes,
      std::chrono::milliseconds minimum,
      std::chrono::milliseconds maximum,
      uint32_t packetTimeoutSeconds) {
    // Measure RX times, not dequeue times: HW/cache verification may leave
    // the next slow retry queued in the snooper.
    const auto start = probeTimestamp(probesConsumed_ - 1);
    for (int probe = 0; probe < probes; ++probe) {
      SCOPED_TRACE(probe);
      ASSERT_TRUE(consumeProbe(snooper, packetTimeoutSeconds));
    }
    const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
        probeTimestamp(probesConsumed_ - 1) - start);
    EXPECT_GE(elapsed, minimum);
    EXPECT_LT(elapsed, maximum);
  }

  void verifyReachableLifetime(int reachableBaseSeconds) {
    auto entry = cacheEntry(peerIP());
    ASSERT_TRUE(entry.has_value());
    ASSERT_EQ(*entry->state(), "REACHABLE");
    EXPECT_EQ(*entry->maxNeighborProbes(), kConfiguredMaxNeighborProbes);
    EXPECT_EQ(*entry->probesLeft(), kConfiguredMaxNeighborProbes);
    // Leave 1.5s of scheduling tolerance below the randomized minimum.
    EXPECT_GT(*entry->ttl(), std::max(0, reachableBaseSeconds * 500 - 1500));
    EXPECT_LE(*entry->ttl(), reachableBaseSeconds * 1500);
  }

  void verifyPeerProbeBudget(bool resolved, int expectedInitialProbes) {
    captureArmed_.store(false);
    ASSERT_TRUE(
        getSw()->hasQualifiedConfiguredDesiredPeer(kIntfID(), peerIP()));
    ASSERT_FALSE(
        getProgrammedState()
            ->getInterfaces()
            ->getNode(kIntfID())
            ->getNdpResponseTable()
            ->getEntry(peerIP()));
    {
      std::lock_guard<std::mutex> lock(probeTimesMutex_);
      probeTimes_.clear();
    }
    probesConsumed_ = 0;
    utility::SwSwitchPacketSnooper snooper(
        getSw(),
        "gpuNdpProbes",
        portDescriptor().phyPortID(),
        utility::EthFrame(EthHdr{}),
        probeComparator(resolved));
    snooper.ignoreUnclaimedRxPkts();
    const auto start = seedPeer(resolved);
    const auto reachableBaseSeconds = FLAGS_ndp_fast_gpu_neighbor_probing
        ? kFastReachableTimeoutSeconds
        : kReachableTimeoutSeconds;
    const auto firstProbeDeadline =
        std::chrono::milliseconds(reachableBaseSeconds * 1500) +
        std::chrono::seconds(2);
    if (resolved) {
      verifyReachableLifetime(reachableBaseSeconds);
      ASSERT_FALSE(HasFatalFailure());
    }
    ASSERT_TRUE(consumeProbe(
        snooper,
        std::chrono::ceil<std::chrono::seconds>(firstProbeDeadline).count()));
    if (resolved) {
      EXPECT_LT(probeTimestamp(0) - start, firstProbeDeadline);
      ASSERT_NO_FATAL_FAILURE(verifyPeerStillForwarding(probeMac()));
    }
    const auto remainingInitialProbes = expectedInitialProbes - 1;
    ASSERT_NO_FATAL_FAILURE(verifyProbeCadence(
        snooper,
        remainingInitialProbes,
        std::chrono::milliseconds(750) * remainingInitialProbes,
        std::chrono::seconds(2) * remainingInitialProbes,
        3));
    if (resolved) {
      ASSERT_NO_FATAL_FAILURE(verifyPeerDemoted());
      EXPECT_FALSE(consumeProbe(snooper, 1));
      return;
    }
    ASSERT_NO_FATAL_FAILURE(verifyPendingPeerPreserved());
    ASSERT_NO_FATAL_FAILURE(verifyProbeCadence(
        snooper, 1, std::chrono::seconds(25), std::chrono::seconds(40), 40));
    verifyPendingPeerPreserved();
  }

  template <typename AddrT>
  void verifyLegacyPendingResolution(const AddrT& ip) {
    SCOPED_TRACE(ip.str());
    auto updater = getSw()->getNeighborUpdater();
    updater->flushEntryForIntf(kIntfID(), ip).get();
    waitForStateUpdates(getSw());
    const auto ingressPort = portDescriptor().phyPortID();
    if constexpr (std::is_same_v<AddrT, folly::IPAddressV6>) {
      updater->resolveNdpForIntf(kIntfID(), ip, ingressPort).get();
    } else {
      updater->resolveArpForIntf(kIntfID(), ip, ingressPort).get();
    }
    auto getEntry = [&]() {
      auto entries = getNeighborCache<AddrT>();
      auto entry =
          std::find_if(entries.begin(), entries.end(), [&](const auto& nbr) {
            return InterfaceID(*nbr.interfaceID()) == kIntfID() &&
                nbr.ip() == network::toBinaryAddress(ip);
          });
      return entry == entries.end() ? std::nullopt : std::make_optional(*entry);
    };
    auto entry = getEntry();
    ASSERT_TRUE(entry.has_value());
    ASSERT_EQ(*entry->state(), "INCOMPLETE");
    ASSERT_EQ(*entry->maxNeighborProbes(), kConfiguredMaxNeighborProbes);
    ASSERT_EQ(*entry->probesLeft(), kConfiguredMaxNeighborProbes - 1);
    const auto start = std::chrono::steady_clock::now();
    WITH_RETRIES_N_TIMED(151, std::chrono::milliseconds(20), {
      entry = getEntry();
      ASSERT_EVENTUALLY_TRUE(entry.has_value());
      ASSERT_EVENTUALLY_EQ(
          *entry->probesLeft(), kConfiguredMaxNeighborProbes - 3);
    });
    const auto elapsed = std::chrono::steady_clock::now() - start;
    EXPECT_GE(elapsed, std::chrono::milliseconds(1500));
    EXPECT_LT(elapsed, std::chrono::seconds(3));
    WITH_RETRIES_N_TIMED(501, std::chrono::milliseconds(20), {
      EXPECT_EVENTUALLY_FALSE(getEntry().has_value());
      auto interface =
          getProgrammedState()->getInterfaces()->getNode(kIntfID());
      EXPECT_EVENTUALLY_FALSE(
          interface->template getNeighborEntryTable<AddrT>()->getEntryIf(ip));
    });
  }

 private:
  gflags::FlagSaver flagSaver_;
  std::atomic<bool> captureArmed_{false};
  std::mutex probeTimesMutex_;
  std::vector<std::chrono::steady_clock::time_point> probeTimes_;
  size_t probesConsumed_{0};
};

TEST_F(
    AgentNdpFastGpuNeighborProbingTest,
    PendingPeerKeepsConfiguredProbeBudget) {
  auto setup = [this] { ASSERT_NO_FATAL_FAILURE(configureDesiredPeer()); };
  verifyAcrossWarmBoots(setup, [this] {
    verifyPeerProbeBudget(false, kConfiguredMaxNeighborProbes);
  });
}

TEST_F(AgentNdpFastGpuNeighborProbingTest, ResolvedPeerUsesFiveInitialProbes) {
  auto setup = [this] { ASSERT_NO_FATAL_FAILURE(configureDesiredPeer()); };
  verifyAcrossWarmBoots(
      setup, [this] { verifyPeerProbeBudget(true, kGpuMaxNeighborProbes); });
}

TEST_F(
    AgentNdpFastGpuNeighborProbingTest,
    ResolvedPeerRemovedFromForwardingAfterKeepaliveStops) {
  verifyAcrossWarmBoots(
      [this] { ASSERT_NO_FATAL_FAILURE(configureDesiredPeer()); },
      [this] { verifyPeerDemotedAfterKeepaliveStops(); });
}

TEST_F(AgentNdpFastGpuNeighborProbingTest, OtherIPv6AndIPv4KeepLegacyProbing) {
  verifyAcrossWarmBoots(
      [this] { configureDesiredPeer(); },
      [this] {
        verifyLegacyPendingResolution(folly::IPAddressV6("fd00:fb05::3"));
        verifyLegacyPendingResolution(folly::IPAddressV4("10.252.0.2"));
      });
}

class AgentNdpFastGpuNeighborProbingDisabledTest
    : public AgentNdpFastGpuNeighborProbingTest {
 protected:
  void setCmdLineFlagOverrides() const override {
    AgentNdpFastGpuNeighborProbingTest::setCmdLineFlagOverrides();
    FLAGS_ndp_fast_gpu_neighbor_probing = false;
  }
};

TEST_F(
    AgentNdpFastGpuNeighborProbingDisabledTest,
    PendingPeerKeepsConfiguredProbeBudget) {
  auto setup = [this] { ASSERT_NO_FATAL_FAILURE(configureDesiredPeer()); };
  verifyAcrossWarmBoots(setup, [this] {
    verifyPeerProbeBudget(false, kConfiguredMaxNeighborProbes);
  });
}

TEST_F(
    AgentNdpFastGpuNeighborProbingDisabledTest,
    ResolvedPeerKeepsConfiguredProbeBudget) {
  auto setup = [this] { ASSERT_NO_FATAL_FAILURE(configureDesiredPeer()); };
  verifyAcrossWarmBoots(setup, [this] {
    verifyPeerProbeBudget(true, kConfiguredMaxNeighborProbes);
  });
}

class AgentNdpFastGpuNeighborProbingWithoutStaticNeighborTest
    : public AgentNdpFastGpuNeighborProbingTest {
 protected:
  void setCmdLineFlagOverrides() const override {
    AgentNdpFastGpuNeighborProbingTest::setCmdLineFlagOverrides();
    FLAGS_ndp_static_neighbor = false;
  }
};

TEST_F(
    AgentNdpFastGpuNeighborProbingWithoutStaticNeighborTest,
    DesiredPeerKeepsLegacyTimingAndExpires) {
  verifyAcrossWarmBoots(
      [this] { configureDesiredPeer(); },
      [this] { verifyLegacyPendingResolution(peerIP()); });
}

class AgentNeighborOnMultiplePortsTest : public AgentHwTest {
 protected:
  void setCmdLineFlagOverrides() const override {
    AgentHwTest::setCmdLineFlagOverrides();
  }

  std::vector<ProductionFeature> getProductionFeaturesVerified()
      const override {
    std::vector<ProductionFeature> features = {
        ProductionFeature::L3_FORWARDING};
    features.push_back(ProductionFeature::INTERFACE_NEIGHBOR_TABLE);

    return features;
  }

  cfg::SwitchConfig initialConfig(
      const AgentEnsemble& ensemble) const override {
    auto switchId = getSwitchIdUnderTest(ensemble);
    auto ports = ensemble.masterLogicalPortIds({switchId});
    return utility::onePortPerInterfaceConfig(ensemble.getSw(), ports);
  }
  folly::IPAddressV6 neighborIP(PortID port) const {
    utility::EcmpSetupAnyNPorts6 ecmpHelper6(getProgrammedState());
    return ecmpHelper6.ip(PortDescriptor(port));
  }

  std::vector<PortID> portIdsForTest() {
    if (FLAGS_hyper_port) {
      return masterLogicalHyperPortIds();
    }
    return masterLogicalInterfacePortIds();
  }

  void oneNeighborPerPortSetup(const std::vector<PortID>& portIds) {
    auto cfg = initialConfig(*getAgentEnsemble());
    if (FLAGS_disable_loopback) {
      // Disable loopback on specific ports
      for (auto portId : portIds) {
        auto portCfg = utility::findCfgPortIf(cfg, portId);
        if (portCfg != cfg.ports()->end()) {
          portCfg->loopbackMode() = cfg::PortLoopbackMode::NONE;
        }
      }
      this->applyNewConfig(cfg);
    }

    // Create adjacencies on all test ports
    auto dstMac =
        getMacForFirstInterfaceWithPortsForTesting(this->getProgrammedState());
    for (int idx = 0; idx < portIds.size(); idx++) {
      this->applyNewState([&](const std::shared_ptr<SwitchState>& in) {
        utility::EcmpSetupAnyNPorts6 ecmpHelper6(
            in, utility::MacAddressGenerator().get(dstMac.u64NBO() + idx + 1));
        return ecmpHelper6.resolveNextHops(in, {PortDescriptor(portIds[idx])});
      });
    }

    // Dump the local interface config
    XLOG(DBG0) << "Dumping port configurations:";
    for (int idx = 0; idx < portIds.size(); idx++) {
      auto mac =
          getMacForFirstInterfaceWithPortsForTesting(getProgrammedState());
      XLOG(DBG0) << "   Port " << portIds[idx]
                 << ", IPv6: " << cfg.interfaces()[idx].ipAddresses()[1]
                 << ", Intf MAC: " << mac;
    }
  }

  InterfaceID getInterfaceId(const PortID& portId) const {
    auto switchType =
        checkSameAndGetAsicForTesting(getAgentEnsemble()->getL3Asics())
            ->getSwitchType();

    if (switchType == cfg::SwitchType::VOQ ||
        switchType == cfg::SwitchType::NPU) {
      return InterfaceID(*getProgrammedState()
                              ->getPorts()
                              ->getNodeIf(portId)
                              ->getInterfaceIDs()
                              .begin());
    }

    XLOG(FATAL) << "Unexpected switch type " << static_cast<int>(switchType);
  }

  bool isProgrammedToCPU(PortID& portId, folly::IPAddress ip) {
    auto intfId = getInterfaceId(portId);
    auto neighborInfo = getNeighborInfo(intfId, ip, *getAgentEnsemble());
    return *neighborInfo.isProgrammedToCpu();
  }
};

TEST_F(AgentNeighborOnMultiplePortsTest, ResolveOnTwoPorts) {
  auto setup = [&]() {
    this->oneNeighborPerPortSetup(
        {this->portIdsForTest()[0], this->portIdsForTest()[1]});
  };
  auto verify = [&]() {
    EXPECT_FALSE(this->isProgrammedToCPU(
        this->portIdsForTest()[0],
        this->neighborIP(this->portIdsForTest()[0])));
    EXPECT_FALSE(this->isProgrammedToCPU(
        this->portIdsForTest()[1],
        this->neighborIP(this->portIdsForTest()[1])));
  };
  this->verifyAcrossWarmBoots(setup, verify);
}

template <typename NeighborT>
class AgentNeighborMetadataTest : public AgentNeighborTest<NeighborT> {
 protected:
  static auto constexpr programToTrunk = NeighborT::isTrunk;

  std::vector<ProductionFeature> getProductionFeaturesVerified()
      const override {
    std::vector<ProductionFeature> features = {
        ProductionFeature::L3_FORWARDING,
        ProductionFeature::CLASS_ID_FOR_NEIGHBOR};
    features.push_back(ProductionFeature::INTERFACE_NEIGHBOR_TABLE);

    if (programToTrunk) {
      features.push_back(ProductionFeature::LAG);
    }
    return features;
  }
};

TYPED_TEST_SUITE(AgentNeighborMetadataTest, NeighborTypes);

TYPED_TEST(
    AgentNeighborMetadataTest,
    ResolvePendingEntryThenChangeLookupClass) {
  auto setup = [this]() {
    this->applyNewState([&](const std::shared_ptr<SwitchState>& in) {
      auto state = this->template addNeighbor<folly::IPAddressV4>(in);
      state = this->template resolveNeighbor<folly::IPAddressV4>(
          state, this->kLookupClass);
      state = this->template addNeighbor<folly::IPAddressV6>(state);
      return this->template resolveNeighbor<folly::IPAddressV6>(
          state, this->kLookupClass);
    });

    this->template verifyClassId<folly::IPAddressV4>(
        static_cast<int>(this->kLookupClass));
    this->template verifyClassId<folly::IPAddressV6>(
        static_cast<int>(this->kLookupClass));
    this->applyNewState([&](const std::shared_ptr<SwitchState>& in) {
      auto state = this->template resolveNeighbor<folly::IPAddressV4>(
          in, this->kLookupClass2);
      return this->template resolveNeighbor<folly::IPAddressV6>(
          state, this->kLookupClass2);
    });
  };
  auto verify = [this]() {
    {
      SCOPED_TRACE("v4");
      EXPECT_FALSE(this->template isProgrammedToCPU<folly::IPAddressV4>());
      this->template verifyClassId<folly::IPAddressV4>(
          static_cast<int>(this->kLookupClass2));
    }
    {
      SCOPED_TRACE("v6");
      EXPECT_FALSE(this->template isProgrammedToCPU<folly::IPAddressV6>());
      this->template verifyClassId<folly::IPAddressV6>(
          static_cast<int>(this->kLookupClass2));
    }
  };
  this->verifyAcrossWarmBoots(setup, verify);
}

} // namespace facebook::fboss
