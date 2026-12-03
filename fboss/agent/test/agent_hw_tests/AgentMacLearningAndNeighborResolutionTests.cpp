/*
 *  Copyright (c) 2004-present, Facebook, Inc.
 *  All rights reserved.
 *
 *  This source code is licensed under the BSD-style license found in the
 *  LICENSE file in the root directory of this source tree. An additional grant
 *  of patent rights can be found in the PATENTS file in the same directory.
 *
 */

#include <gtest/gtest.h>

#include <netinet/icmp6.h>
#include "fboss/agent/AgentFeatures.h"
#include "fboss/agent/AsicUtils.h"
#include "fboss/agent/FbossHwUpdateError.h"
#include "fboss/agent/NeighborUpdater.h"
#include "fboss/agent/TxPacket.h"
#include "fboss/agent/state/Port.h"
#include "fboss/agent/test/AgentHwTest.h"
#include "fboss/agent/test/ResourceLibUtil.h"
#include "fboss/agent/test/TestUtils.h"
#include "fboss/agent/test/TrunkUtils.h"
#include "fboss/agent/test/utils/ConfigUtils.h"
#include "fboss/agent/test/utils/L2LearningUpdateObserverUtil.h"
#include "fboss/agent/test/utils/MacTestUtils.h"
#include "fboss/agent/test/utils/NeighborTestUtils.h"
#include "fboss/agent/test/utils/PacketTestUtils.h"
#include "fboss/lib/CommonUtils.h"

namespace facebook::fboss {
namespace {
constexpr auto kHundredPercentage = 100;
const AggregatePortID kAggID{1};
const AggregatePortID kAggID2{2};
constexpr int kMinAgeInSecs{1};
const cfg::AclLookupClass kLookupClass{
    cfg::AclLookupClass::CLASS_QUEUE_PER_HOST_QUEUE_2};

template <
    cfg::L2LearningMode mode = cfg::L2LearningMode::HARDWARE,
    bool trunk = false>
struct LearningModeAndPortTypesT {
  static constexpr auto kLearningMode = mode;
  static constexpr auto kIsTrunk = trunk;

  static cfg::SwitchConfig initialConfig(cfg::SwitchConfig config) {
    config.switchSettings()->l2LearningMode() = kLearningMode;
    return config;
  }
};

using SwLearningModeAndTrunk =
    LearningModeAndPortTypesT<cfg::L2LearningMode::SOFTWARE, true>;
using SwLearningModeAndPort =
    LearningModeAndPortTypesT<cfg::L2LearningMode::SOFTWARE, false>;
using HwLearningModeAndTrunk =
    LearningModeAndPortTypesT<cfg::L2LearningMode::HARDWARE, true>;
using HwLearningModeAndPort =
    LearningModeAndPortTypesT<cfg::L2LearningMode::HARDWARE, false>;

using LearningAndPortTypes = ::testing::Types<
    SwLearningModeAndTrunk,
    SwLearningModeAndPort,
    HwLearningModeAndTrunk,
    HwLearningModeAndPort>;

} // namespace

class AgentNeighborResolutionTest : public AgentHwTest {
 protected:
  std::vector<ProductionFeature> getProductionFeaturesVerified()
      const override {
    return {ProductionFeature::MAC_LEARNING};
  }

  cfg::SwitchConfig initialConfig(
      const AgentEnsemble& ensemble) const override {
    auto switchId = getSwitchIdUnderTest(ensemble);
    auto asic = ensemble.getSw()->getHwAsicTable()->getHwAsic(switchId);
    auto cfg = utility::oneL3IntfTwoPortConfig(
        ensemble.getPlatformMapping(),
        asic,
        ensemble.masterLogicalPortIds()[0],
        ensemble.masterLogicalPortIds()[1],
        ensemble.getSw()->getPlatformSupportsAddRemovePort(),
        asic->desiredLoopbackModes(),
        ensemble.getSw()->getPlatformType());
    return cfg;
  }

  template <typename AddrT>
  AddrT neighborAddr() const {
    if constexpr (std::is_same_v<AddrT, folly::IPAddressV4>) {
      return folly::IPAddressV4("1.1.1.2");
    } else {
      return folly::IPAddressV6("1::2");
    }
  }

  PortDescriptor portDescriptor() const {
    return PortDescriptor(masterLogicalPortIds()[0]);
  }

  template <typename AddrT>
  std::shared_ptr<facebook::fboss::SwitchState> updateNeighborEntry(
      const std::shared_ptr<SwitchState>& in,
      const PortDescriptor& port,
      const AddrT& addr,
      const folly::MacAddress& mac,
      std::optional<cfg::AclLookupClass> lookupClass = std::nullopt) {
    using NeighborTableT = typename std::conditional_t<
        std::is_same<AddrT, folly::IPAddressV4>::value,
        ArpTable,
        NdpTable>;
    auto state = in->clone();
    const auto intf = state->getInterfaces()->getNode(kIntfID);
    NeighborTableT* neighborTable =
        intf->template getNeighborEntryTable<AddrT>()->modify(kIntfID, &state);

    auto reachableNeighborState = NeighborState::REACHABLE;
    if (auto existingEntry = neighborTable->getEntryIf(addr)) {
      neighborTable->updateEntry(
          addr, mac, port, kIntfID, reachableNeighborState, lookupClass);
      if (intf->needL2EntryForNeighbor()) {
        state = utility::NeighborTestUtils::updateMacEntryForUpdatedNbrEntry(
            state,
            intf->getVlanID(),
            existingEntry,
            neighborTable->getEntryIf(addr));
      }
    } else {
      neighborTable->addEntry(addr, mac, port, kIntfID);
      // Update entry to add classid if any
      neighborTable->updateEntry(
          addr, mac, port, kIntfID, reachableNeighborState, lookupClass);
      if (intf->needL2EntryForNeighbor()) {
        state = utility::NeighborTestUtils::addMacEntryForNewNbrEntry(
            state, intf->getVlanID(), neighborTable->getEntryIf(addr));
      }
    }
    return state;
  }

  // get neighbor table
  template <typename TableT, typename AddrT>
  const std::shared_ptr<TableT> getNeighborTable() {
    std::shared_ptr<TableT> neighborTable;
    auto state = getProgrammedState();
    neighborTable = state->getInterfaces()
                        ->getNode(kIntfID)
                        ->template getNeighborEntryTable<AddrT>();
    return neighborTable;
  }

  const VlanID kVlanID{utility::kBaseVlanId};
  const InterfaceID kIntfID{utility::kBaseVlanId};
  const folly::MacAddress kNeighborMac{"2:3:4:5:6:7"};
};

template <typename LearningModeAndPortT>
class AgentMacLearningAndNeighborResolutionTest
    : public AgentNeighborResolutionTest {
 public:
  static auto constexpr kLearningMode = LearningModeAndPortT::kLearningMode;
  static auto constexpr kIsTrunk = LearningModeAndPortT::kIsTrunk;

 protected:
  void setCmdLineFlagOverrides() const override {
    AgentHwTest::setCmdLineFlagOverrides();
    // enable neighbor update failure protection
    FLAGS_enable_hw_update_protection = true;
  }

  std::vector<ProductionFeature> getProductionFeaturesVerified()
      const override {
    std::vector<ProductionFeature> features = {
        ProductionFeature::MAC_LEARNING,
        ProductionFeature::INTERFACE_NEIGHBOR_TABLE};

    if (kIsTrunk) {
      features.push_back(ProductionFeature::LAG);
    }
    return features;
  }

  cfg::SwitchConfig initialConfig(
      const AgentEnsemble& ensemble) const override {
    auto switchId = getSwitchIdUnderTest(ensemble);
    auto asic = ensemble.getSw()->getHwAsicTable()->getHwAsic(switchId);
    auto configPorts = allConfigPorts(ensemble, switchId);
    auto inConfig = utility::oneL3IntfNPortConfig(
        ensemble.getPlatformMapping(),
        asic,
        configPorts,
        ensemble.getSw()->getPlatformSupportsAddRemovePort(),
        asic->desiredLoopbackModes(),
        true,
        utility::kBaseVlanId,
        true,
        true,
        ensemble.getSw()->getPlatformType());
    if (kIsTrunk) {
      auto addTrunk = [&inConfig, &configPorts](auto aggId, auto startIdx) {
        std::vector<int> ports;
        for (auto i = startIdx; i < startIdx + 2; ++i) {
          ports.push_back(configPorts[i]);
        }
        utility::addAggPort(aggId, ports, &inConfig);
      };
      addTrunk(kAggID, 0);
      addTrunk(kAggID2, 2);
    }
    return LearningModeAndPortT::initialConfig(inConfig);
  }
  PortDescriptor portDescriptor() const {
    return kIsTrunk ? PortDescriptor(kAggID)
                    : PortDescriptor(masterLogicalPortIds()[0]);
  }
  PortDescriptor portDescriptor2() const {
    return kIsTrunk ? PortDescriptor(kAggID2)
                    : PortDescriptor(masterLogicalPortIds()[1]);
  }

  void verifyForwarding() {
    enableTrunks();
    for (auto i = 0; i < 5; ++i) {
      verifySentPacket(neighborAddr<folly::IPAddressV4>());
      verifySentPacket(neighborAddr<folly::IPAddressV6>());
    }
  }

  void enableTrunks() {
    applyNewState(
        [&](const std::shared_ptr<SwitchState>& in) {
          auto newState = utility::enableTrunkPorts(in);
          return newState;
        },
        "enable trunk ports");
  }

  void learnMac(PortDescriptor port, bool wait = false) {
    L2LearningUpdateObserverUtil l2LearningObserver;
    bringUpPorts(physicalPortsFor(port));
    bringDownPorts(physicalPortsExcluding(port));

    // Disable aging, so entry stays in L2 table when we verify.
    utility::setMacAgeTimerSeconds(getAgentEnsemble(), 0);
    l2LearningObserver.startObserving(getAgentEnsemble());
    triggerMacLearning(port);
    if (wait) {
      l2LearningObserver.waitForLearningUpdates(1, 1);
    }
    l2LearningObserver.stopObserving();
    l2LearningObserver.reset();
  }

  void learnMacAndProgramNeighbors(
      PortDescriptor port,
      std::optional<cfg::AclLookupClass> lookupClass = std::nullopt) {
    programNeighbors(port, lookupClass);
    learnMac(port);
  }

  void updateMacEntry(std::optional<cfg::AclLookupClass> lookupClass) {
    applyNewStateWithProtectionIfSupported(
        [&](const std::shared_ptr<SwitchState>& in) {
          auto newState = in->clone();
          auto vlan = newState->getVlans()->getNodeIf(kVlanID).get();
          auto macTable = vlan->getMacTable().get();
          macTable = macTable->modify(&vlan, &newState);
          auto macEntry = macTable->getNode(kNeighborMac.toString());
          macTable->updateEntry(
              kNeighborMac,
              macEntry->getPort(),
              lookupClass,
              macEntry->getType());
          return newState;
        },
        "update mac entry");
  }
  void verifyMacEntry(std::optional<cfg::AclLookupClass> lookupClass) {
    WITH_RETRIES({
      auto state = getProgrammedState();
      auto vlan = state->getVlans()->getNodeIf(kVlanID);
      auto macTable = vlan->getMacTable();
      auto macEntry = macTable->getNodeIf(kNeighborMac.toString());
      EXPECT_EVENTUALLY_NE(macEntry, nullptr);
      if (macEntry) {
        if (lookupClass) {
          EXPECT_EVENTUALLY_EQ(macEntry->getClassID(), lookupClass.value());
          XLOG(DBG2) << "Lookup class matched";
        } else {
          XLOG(DBG2) << "Lookup class not set; skipping checking";
        }
      }
    });
  }

  void removeNeighbors() {
    removeNeighbor(neighborAddr<folly::IPAddressV4>());
    removeNeighbor(neighborAddr<folly::IPAddressV6>());
  }

  void programNeighbors(
      PortDescriptor port,
      std::optional<cfg::AclLookupClass> lookupClass) {
    programNeighbor(port, neighborAddr<folly::IPAddressV4>(), lookupClass);
    programNeighbor(port, neighborAddr<folly::IPAddressV6>(), lookupClass);
  }

  void verifyNeighborsAndMac(
      std::optional<cfg::AclLookupClass> lookupClass = std::nullopt,
      bool verifyMac = true) {
    verifyNeighbor(neighborAddr<folly::IPAddressV4>(), lookupClass);
    verifyNeighbor(neighborAddr<folly::IPAddressV6>(), lookupClass);
    if (verifyMac) {
      verifyMacEntry(lookupClass);
    }
  }

  std::vector<PortID> physicalPortsFor(PortDescriptor& port) const {
    if (!port.isAggregatePort()) {
      return {port.phyPortID()};
    } else if (port.aggPortID() == kAggID) {
      return {masterLogicalPortIds()[0], masterLogicalPortIds()[1]};
    } else {
      return {masterLogicalPortIds()[2], masterLogicalPortIds()[3]};
    }
  }
  std::vector<PortID> physicalPortsExcluding(PortDescriptor& port) {
    std::vector<PortID> otherPorts;
    auto portDescrPorts = physicalPortsFor(port);
    auto ensemble = getAgentEnsemble();
    for (const auto& configPort :
         allConfigPorts(*ensemble, getSwitchIdUnderTest(*ensemble))) {
      if (std::find(portDescrPorts.begin(), portDescrPorts.end(), configPort) ==
          portDescrPorts.end()) {
        otherPorts.emplace_back(configPort);
      }
    }
    return otherPorts;
  }

 private:
  std::vector<PortID> allConfigPorts(
      const AgentEnsemble& ensemble,
      const SwitchID& switchId) const {
    auto masterLogicalPorts = ensemble.masterLogicalPortIds({switchId});
    // The test (notably the kIsTrunk path, which indexes ports [2] and [3])
    // requires 4 ports on the switch under test; fail loudly rather than
    // truncate and index out of bounds downstream.
    CHECK_GE(masterLogicalPorts.size(), 4u)
        << "Switch " << switchId << " has fewer than 4 master logical ports";
    return std::vector<PortID>(
        masterLogicalPorts.begin(), masterLogicalPorts.begin() + 4);
  }

  void triggerMacLearning(PortDescriptor port) {
    auto phyPort = *physicalPortsFor(port).begin();
    auto vlanID =
        getProgrammedState()->getPorts()->getNodeIf(phyPort)->getIngressVlan();

    auto txPacket = utility::makeEthTxPacket(
        getSw(),
        vlanID,
        kNeighborMac,
        MacAddress::BROADCAST,
        ETHERTYPE::ETHERTYPE_LLDP);
    getAgentEnsemble()->ensureSendPacketOutOfPort(std::move(txPacket), phyPort);
  }
  void verifySentPacket(const folly::IPAddress& dstIp) {
    auto intfMac = utility::getInterfaceMac(getProgrammedState(), kVlanID);
    auto srcMac = utility::MacAddressGenerator().get(intfMac.u64HBO() + 1);
    auto srcIp =
        dstIp.isV6() ? folly::IPAddress("1::3") : folly::IPAddress("1.1.1.3");
    auto txPacket = utility::makeUDPTxPacket(
        getSw(),
        kVlanID,
        srcMac, // src mac
        intfMac, // dst mac
        srcIp,
        dstIp,
        8000, // l4 src port
        8001 // l4 dst port
    );
    auto switchId = getSwitchIdUnderTest(*getAgentEnsemble());
    EXPECT_TRUE(
        getAgentEnsemble()->ensureSendPacketSwitched(
            std::move(txPacket), switchId));
  }

  void applyNewStateWithProtectionIfSupported(
      StateUpdateFn fn,
      const std::string& name) {
    if (getSw()->getHwSwitchHandler()->transactionsSupported()) {
      applyNewStateTransaction(
          std::move(fn), name + " with hw failure protection");
    } else {
      applyNewState(std::move(fn), name);
    }
  }

  template <typename AddrT>
  void programNeighbor(
      const PortDescriptor& port,
      const AddrT& addr,
      std::optional<cfg::AclLookupClass> lookupClass = std::nullopt) {
    applyNewStateWithProtectionIfSupported(
        [&](const std::shared_ptr<SwitchState>& in) {
          return updateNeighborEntry(in, port, addr, kNeighborMac, lookupClass);
        },
        "program neighbor");
  }

  template <typename AddrT>
  void verifyNeighbor(
      const AddrT& addr,
      std::optional<cfg::AclLookupClass> lookupClass = std::nullopt) {
    using NeighborTableT = typename std::conditional_t<
        std::is_same<AddrT, folly::IPAddressV4>::value,
        ArpTable,
        NdpTable>;
    WITH_RETRIES({
      NeighborTableT* neighborTable;
      auto state = getProgrammedState();
      neighborTable = state->getInterfaces()
                          ->getNode(kIntfID)
                          ->template getNeighborEntryTable<AddrT>()
                          ->modify(kIntfID, &state);
      auto entry = neighborTable->getEntryIf(addr);
      EXPECT_EVENTUALLY_TRUE(entry);
      if (entry) {
        XLOG(DBG2) << "Neighbor entry matched";
        EXPECT_EVENTUALLY_EQ(entry->getClassID(), lookupClass);
      }
    });
  }

  template <typename AddrT>
  void removeNeighbor(const AddrT& ip) {
    using NeighborTableT = typename std::conditional_t<
        std::is_same<AddrT, folly::IPAddressV4>::value,
        ArpTable,
        NdpTable>;

    applyNewStateWithProtectionIfSupported(
        [&](const std::shared_ptr<SwitchState>& in) {
          auto newState = in->clone();
          const auto intf = newState->getInterfaces()->getNode(kIntfID);
          NeighborTableT* neighborTable =
              intf->template getNeighborEntryTable<AddrT>()->modify(
                  kIntfID, &newState);

          // Prune MAC entry accordingly
          auto oldEntry = neighborTable->getEntryIf(ip);
          if (intf->needL2EntryForNeighbor() && oldEntry &&
              oldEntry->isReachable()) {
            newState = utility::NeighborTestUtils::pruneMacEntryForDelNbrEntry(
                newState, intf->getVlanID(), oldEntry);
          }

          neighborTable->removeEntry(ip);
          return newState;
        },
        "remove neighbor");
  }
};

class AgentNeighborResolutionOverFlowTest : public AgentNeighborResolutionTest {
 protected:
  void setCmdLineFlagOverrides() const override {
    AgentHwTest::setCmdLineFlagOverrides();
    // Enable neighbor cache so that class id is set
    FLAGS_disable_neighbor_updates = false;
    // enable neighbor update failure protection
    FLAGS_enable_hw_update_protection = true;
    // set max neighbor resource percentage to 200% to bypass resourceAccountant
    // check
    FLAGS_enforce_resource_hw_limits = false;
    FLAGS_neighbhor_resource_percentage = 200;
    FLAGS_max_ndp_entries = 9000;
  }

  // generate IPv6 addresses, here goal is to generate 8K addresses
  // this is achieved by incrementing the last byte of the address
  std::vector<folly::IPAddressV6> generateIPv6Addresses(
      folly::IPAddressV6 startAddress,
      int numAddresses) {
    std::vector<folly::IPAddressV6> addresses;
    folly::IPAddressV6 currentAddress = startAddress;

    for (int i = 0; i < numAddresses; ++i) {
      addresses.push_back(currentAddress);

      // Get the byte representation of the address
      std::array<uint8_t, 16> bytes = currentAddress.toByteArray();

      // Increment the last byte
      bytes[15]++;
      if (bytes[15] == 0) {
        bytes[15] = 1;
        // Increment the second to last byte
        bytes[14]++;
      }

      // Create a new folly::IPAddressV6 object from the updated byte array
      currentAddress = folly::IPAddressV6(bytes);
    }
    return addresses;
  }

  // program neighbor entries in bulk
  template <typename AddrT>
  void programNeighborsBulk(
      const PortDescriptor& port,
      const std::vector<AddrT>& ipAddresses,
      std::optional<cfg::AclLookupClass> lookupClass = std::nullopt) {
    auto asicNdpScale = getAsicNeighborTableSize();
    auto bulkProgramCount = getBulkProgramCount();
    for (int offset = 0; offset < asicNdpScale / bulkProgramCount; ++offset) {
      auto startIndex = offset * bulkProgramCount;
      applyNewStateTransaction(
          [&](const std::shared_ptr<SwitchState>& in) {
            return updateNeighborEntries(
                in,
                port,
                ipAddresses,
                startIndex,
                bulkProgramCount,
                lookupClass);
          },
          "program bulk neighbor with hw failure protection");
    }
  }

  // verify neighbor entry over flow,
  // 1. check all bulk entries are programmed without any failures from
  // setup()
  // 2. program additional neighbors to trigger neighbor update failure
  // 3. check neighbor update failure
  void verifyNeighborsOverFlow(
      const PortDescriptor& port,
      const std::vector<folly::IPAddressV6>& ipAddressesV6) {
    // verify that bulk neighbor entries are programmed without any failures
    WITH_RETRIES({
      const std::shared_ptr<NdpTable> neighborTable =
          getNeighborTable<NdpTable, folly::IPAddressV6>();

      XLOG(DBG2) << "neighborTable->size() " << neighborTable->size();
      EXPECT_EVENTUALLY_GE(neighborTable->size(), getBulkProgramCount());
      EXPECT_EQ(getSw()->stats()->getNeighborTableUpdateFailure(), 0);
    });

    // program additional neighbors to trigger neighbor update failure
    programNeighborsWithNeighborUpdater(port, ipAddressesV6);

    WITH_RETRIES_N_TIMED(30, std::chrono::milliseconds(1000), {
      const std::shared_ptr<NdpTable> neighborTable =
          getNeighborTable<NdpTable, folly::IPAddressV6>();
      XLOG(DBG2) << "neighborTable->size() " << neighborTable->size();
      XLOG(DBG2) << "getNeighborTableUpdateFailure() = "
                 << getSw()->stats()->getNeighborTableUpdateFailure();
      EXPECT_EVENTUALLY_GT(
          getSw()->stats()->getNeighborTableUpdateFailure(), 0);
    });
  }

  uint32_t getAsicNeighborTableSize() {
    uint32_t ndpTableSize = 0;
    auto hwAsic =
        checkSameAndGetAsicForTesting(getAgentEnsemble()->getL3Asics());
    CHECK(hwAsic->getMaxNdpTableSize().has_value());
    ndpTableSize = hwAsic->getMaxNdpTableSize().value();
    CHECK(ndpTableSize > 0);
    return ndpTableSize;
  }

  uint32_t getBulkProgramCount() {
    return getAsicNeighborTableSize();
  }

  uint32_t getMaxNeighborTableSize() {
    return (getAsicNeighborTableSize() * FLAGS_neighbhor_resource_percentage) /
        kHundredPercentage;
  }

  uint32_t getMaxBulkProgramCount() {
    auto asicNdpScale = getAsicNeighborTableSize();
    auto bulkProgramCount = getBulkProgramCount();
    return (asicNdpScale / bulkProgramCount) * bulkProgramCount;
  }

  folly::MacAddress macForIndex(uint32_t index) {
    // Cisco/Tajo ASICs deduplicate next_hop_host objects by MAC in SDK
    // 26.2+, so unique MACs are needed to actually overflow the NDP table.
    // Broadcom ASICs don't deduplicate but have limited FDB table capacity,
    // so a shared MAC avoids exhausting L2 entries.
    auto hwAsic =
        checkSameAndGetAsicForTesting(getAgentEnsemble()->getL3Asics());
    if (hwAsic->getAsicVendor() == HwAsic::AsicVendor::ASIC_VENDOR_TAJO) {
      uint64_t mac = (uint64_t(0x0200) << 32) | uint64_t(index + 1);
      return folly::MacAddress::fromHBO(mac);
    }
    return kNeighborMac;
  }

 private:
  // program neighbor entries with neighbor updater
  template <typename AddrT>
  void programNeighborsWithNeighborUpdater(
      const PortDescriptor& port,
      const std::vector<AddrT>& ipAddresses) {
    for (int i = getBulkProgramCount(); i < ipAddresses.size(); i++) {
      XLOG(DBG2) << "Programming neighbor " << i << ": "
                 << ipAddresses[i].str();
      getSw()->getNeighborUpdater()->receivedNdpMineForIntf(
          kIntfID,
          ipAddresses[i],
          macForIndex(i),
          port,
          ICMPv6Type::ICMPV6_TYPE_NDP_NEIGHBOR_SOLICITATION,
          0);

      // wait for neighbor update to complete before enqueuing next neighbor
      // update
      waitForStateUpdates(getSw());
      waitForNeighborCacheThread(getSw());

      // check for neighbor update failure, if it is set, break the loop
      // and verify rollback
      if (getSw()->stats()->getNeighborTableUpdateFailure()) {
        XLOG(DBG2) << "Neighbor update failure";
        break;
      }
    }
  }

  // update switch state with bulk neighbor entries
  template <typename AddrT>
  std::shared_ptr<facebook::fboss::SwitchState> updateNeighborEntries(
      const std::shared_ptr<SwitchState>& in,
      const PortDescriptor& port,
      const std::vector<AddrT>& ipAddressesV6,
      const uint32_t startIndex,
      const uint32_t count,
      std::optional<cfg::AclLookupClass> lookupClass = std::nullopt) {
    auto state = in->clone();
    CHECK_LE(startIndex + count, ipAddressesV6.size());
    for (int i = startIndex; i < startIndex + count; i++) {
      state = updateNeighborEntry<AddrT>(
          state, port, ipAddressesV6[i], macForIndex(i), lookupClass);
    }
    return state;
  }
};

// This test is to verify neighbor table over flow with hw update failure
// protection
TEST_F(AgentNeighborResolutionOverFlowTest, neighborResolutionOverFlow) {
  auto ipAddressesV6 = this->generateIPv6Addresses(
      this->template neighborAddr<folly::IPAddressV6>(),
      getMaxNeighborTableSize());
  auto setup = [=, this]() {
    this->programNeighborsBulk(this->portDescriptor(), ipAddressesV6);
  };
  auto verify = [=, this]() {
    this->verifyNeighborsOverFlow(this->portDescriptor(), ipAddressesV6);
  };
  this->verifyAcrossWarmBoots(setup, verify);
}

TYPED_TEST_SUITE(
    AgentMacLearningAndNeighborResolutionTest,
    LearningAndPortTypes);

// Typical scenario where neighbor resolution (ARP, NDP) packet cause MAC
// learning followed by neighbor resolution and programming
TYPED_TEST(
    AgentMacLearningAndNeighborResolutionTest,
    learnMacAndProgramNeighbors) {
  auto setup = [this]() {
    this->learnMacAndProgramNeighbors(this->portDescriptor());
  };
  auto verify = [this]() {
    auto portDescriptor = this->portDescriptor();
    this->bringDownPorts(this->physicalPortsExcluding(portDescriptor));
    this->verifyNeighborsAndMac(
        std::nullopt, this->kLearningMode == cfg::L2LearningMode::SOFTWARE);
    this->verifyForwarding();
  };
  this->verifyAcrossWarmBoots(setup, verify);
}

// Learn MAC, program neighbors and now age MAC.
// Packets should still be able to get through
//  - For BCM we don't need L2 entries for switched/routed packets. So MAC
//  aging should have no influence
//  - For SAI we configure static MAC, so it should never age.
TYPED_TEST(
    AgentMacLearningAndNeighborResolutionTest,
    learnMacProgramNeighborsAndAgeMac) {
  auto setup = [this]() {
    this->learnMacAndProgramNeighbors(this->portDescriptor());
    utility::setMacAgeTimerSeconds(this->getAgentEnsemble(), kMinAgeInSecs);
    std::this_thread::sleep_for(std::chrono::seconds(2 * kMinAgeInSecs));
  };
  auto verify = [this]() {
    auto portDescriptor = this->portDescriptor();
    this->bringDownPorts(this->physicalPortsExcluding(portDescriptor));
    this->verifyNeighborsAndMac(std::nullopt, false);
    this->verifyForwarding();
  };
  this->verifyAcrossWarmBoots(setup, verify);
}

TYPED_TEST(
    AgentMacLearningAndNeighborResolutionTest,
    learnMacProgramNeighborsAndUpdateMac) {
  auto setup = [this]() {
    this->learnMacAndProgramNeighbors(this->portDescriptor());
    // Update neighbor class Id
    this->learnMacAndProgramNeighbors(this->portDescriptor(), kLookupClass);
    // Update MAC class ID
    this->updateMacEntry(kLookupClass);
  };
  auto verify = [this]() {
    auto portDescriptor = this->portDescriptor();
    this->bringDownPorts(this->physicalPortsExcluding(portDescriptor));
    this->verifyNeighborsAndMac(
        kLookupClass, this->kLearningMode == cfg::L2LearningMode::SOFTWARE);
    this->verifyForwarding();
  };
  this->verifyAcrossWarmBoots(setup, verify);
}

TYPED_TEST(AgentMacLearningAndNeighborResolutionTest, flapMacAndNeighbors) {
  auto program = [this] {
    this->learnMacAndProgramNeighbors(this->portDescriptor());
    // Update neighbor class Id
    this->learnMacAndProgramNeighbors(this->portDescriptor(), kLookupClass);
    // Update MAC class ID
    this->updateMacEntry(kLookupClass);
  };
  auto prune = [this] {
    // Remove neighbors and macs
    this->removeNeighbors();
    // Age out Mac
    utility::setMacAgeTimerSeconds(this->getAgentEnsemble(), kMinAgeInSecs);
    std::this_thread::sleep_for(std::chrono::seconds(2 * kMinAgeInSecs));
  };
  auto setup = [program, prune]() {
    program();
    prune();
    program();
  };
  auto verify = [this]() {
    auto portDescriptor = this->portDescriptor();
    this->bringDownPorts(this->physicalPortsExcluding(portDescriptor));
    this->verifyNeighborsAndMac(
        kLookupClass, this->kLearningMode == cfg::L2LearningMode::SOFTWARE);
    this->verifyForwarding();
  };
  this->verifyAcrossWarmBoots(setup, verify);
}

// Typical scenario where neighbor resolution (ARP, NDP) packet cause MAC
// learning followed by neighbor resolution and programming. Post that
// simulate a MAC move
TYPED_TEST(
    AgentMacLearningAndNeighborResolutionTest,
    learnMacProgramNeighborsAndMove) {
  auto program = [this](auto port) {
    this->learnMacAndProgramNeighbors(port);
    // Update neighbor class Id
    this->learnMacAndProgramNeighbors(port, kLookupClass);
    // Update MAC class ID
    this->updateMacEntry(kLookupClass);
  };
  auto setup = [this, program]() {
    program(this->portDescriptor());
    // Now move it to port descriptor 2
    program(this->portDescriptor2());
  };
  auto verify = [this]() {
    auto portDescriptor = this->portDescriptor2();
    this->bringDownPorts(this->physicalPortsExcluding(portDescriptor));
    this->verifyNeighborsAndMac(
        kLookupClass, this->kLearningMode == cfg::L2LearningMode::SOFTWARE);
    this->verifyForwarding();
  };
  this->verifyAcrossWarmBoots(setup, verify);
}

TYPED_TEST(
    AgentMacLearningAndNeighborResolutionTest,
    learnMacLinkDownNeighborResolve) {
  auto program = [this](auto port) {
    this->learnMac(port, true /* wait */);
    this->bringDownPorts(this->physicalPortsFor(port));
    this->bringUpPorts(this->physicalPortsFor(port));
  };

  auto setup = [this, program]() {
    auto port = this->portDescriptor();
    program(port);
    this->programNeighbors(port, kLookupClass);
  };

  auto verify = [this]() {
    auto portDescriptor = this->portDescriptor();
    this->bringDownPorts(this->physicalPortsExcluding(portDescriptor));
    this->verifyForwarding();
  };

  this->verifyAcrossWarmBoots(setup, verify);
}
} // namespace facebook::fboss
