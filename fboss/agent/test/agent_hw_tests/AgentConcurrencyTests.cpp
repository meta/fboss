// Copyright (c) Meta Platforms, Inc. and affiliates.

#include <fb303/ThreadCachedServiceData.h>
#include <fmt/format.h>
#include <folly/ScopeGuard.h>
#include <folly/String.h>
#include <folly/Synchronized.h>
#include <folly/logging/xlog.h>
#include <gflags/gflags.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <functional>
#include <future>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "fboss/agent/AddressUtil.h"
#include "fboss/agent/AgentFeatures.h"
#include "fboss/agent/FbossError.h"
#include "fboss/agent/SwSwitch.h"
#include "fboss/agent/SwitchStats.h"
#include "fboss/agent/ThriftHandler.h"
#include "fboss/agent/TxPacket.h"
#include "fboss/agent/packet/PktFactory.h"
#include "fboss/agent/rib/RoutingInformationBase.h"
#include "fboss/agent/state/RouteNextHop.h"
#include "fboss/agent/state/RouteNextHopEntry.h"
#include "fboss/agent/state/SwitchState.h"
#include "fboss/agent/test/AgentHwTest.h"
#include "fboss/agent/test/EcmpSetupHelper.h"

DEFINE_int32(
    concurrency_test_duration,
    120,
    "Seconds to run concurrency test workers");
DEFINE_string(
    concurrency_workers,
    "",
    "Comma separated concurrency test workers to run, empty runs all");

DECLARE_int32(thread_heartbeat_ms);

namespace facebook::fboss {

namespace {
constexpr int kMaxConsecutiveMisses = 3;
constexpr int kSettleIntervals = 3;
constexpr auto kProbeTimeout = std::chrono::seconds(60);
constexpr auto kStepTimeout = std::chrono::seconds(120);
constexpr int kEcmpWidth = 4;
constexpr int kNumRoutes = 64;
constexpr int kPacketsPerStep = 16;
constexpr auto kPacketStepInterval = std::chrono::milliseconds(10);
constexpr uint64_t kMacBase = 0x020000000000;
// Leaba reports a learn per packet until a MAC is programmed; keep the burst
// well under the update thread's event base queue limit.
constexpr uint64_t kNumMacs = 32;
constexpr int kMacLearnPacketsPerStep = 2;

std::chrono::milliseconds sampleInterval() {
  // Matches the SwSwitch heartbeat watchdog check interval
  return std::chrono::milliseconds(10 * FLAGS_thread_heartbeat_ms);
}
} // namespace

struct ConcurrencyWorker {
  std::string name;
  std::function<void()> step;
  std::function<void()> setup{};
  std::function<void()> teardown{};
};

class AgentConcurrencyTest : public AgentHwTest {
 protected:
  std::vector<ProductionFeature> getProductionFeaturesVerified()
      const override {
    return {ProductionFeature::L3_FORWARDING};
  }

  std::vector<ConcurrencyWorker> makeWorkers() {
    std::vector<ConcurrencyWorker> workers;
    workers.push_back(makeConfigReloadWorker());
    workers.push_back(makeRouteWorker());
    workers.push_back(makeThriftReadWorker());
    workers.push_back(makeLinkFlapWorker());
    auto macPort = nonEcmpPort(0);
    if (macPort && !getSw()->getSwitchInfoTable().haveVoqSwitches()) {
      workers.push_back(makeMacLearningWorker(*macPort));
    }
    if (auto puntPort = nonEcmpPort(1)) {
      workers.push_back(makePacketPuntWorker(*puntPort));
    }
    auto drainPort = nonEcmpPort(2);
    if (drainPort &&
        !isSupportedOnAllAsics(HwAsic::Feature::PORT_FABRIC_ISOLATE) &&
        getProgrammedState()
                ->getPorts()
                ->getNodeIf(*drainPort)
                ->getPortType() == cfg::PortType::INTERFACE_PORT) {
      workers.push_back(makeDrainWorker(*drainPort));
    }
    if (auto prbsPort = nonEcmpPort(3)) {
      // TH6 (SDK 6.5.37) rejects polynomials below 31 on PAM4 ports. Leaba is
      // verified with PRBS9 in PHY loopback.
      const auto polynomial = isLeabaKodiak() ? prbs::PrbsPolynomial::PRBS9
                                              : prbs::PrbsPolynomial::PRBS31;
      auto supported = getSw()->getPortPrbsPolynomials(*prbsPort);
      if (std::find(supported.begin(), supported.end(), polynomial) !=
          supported.end()) {
        workers.push_back(makePrbsWorker(*prbsPort, polynomial));
      }
    }
    return workers;
  }

  bool isLeabaKodiak() const {
    const auto asicType =
        hwAsicForSwitch(getCurrentSwitchIdForTesting())->getAsicType();
    return asicType == cfg::AsicType::ASIC_TYPE_YUBA ||
        asicType == cfg::AsicType::ASIC_TYPE_G202X;
  }

  ConcurrencyWorker makePrbsWorker(
      PortID portId,
      prbs::PrbsPolynomial polynomial) {
    auto apply = [this, portId, polynomial](bool enable) {
      ThriftHandler(getSw()).setPortPrbs(
          portId,
          phy::PortComponent::ASIC,
          enable,
          static_cast<int32_t>(polynomial));
    };
    // Leaba Yuba/G202x reject PRBS config unless the port is in PHY loopback.
    if (!isLeabaKodiak()) {
      return makeToggleWorker("prbs", apply);
    }
    auto originalLoopback = std::make_shared<cfg::PortLoopbackMode>();
    auto setup = [this, portId, originalLoopback]() {
      editPortConfig(portId, [&](cfg::Port& port) {
        *originalLoopback = *port.loopbackMode();
        port.loopbackMode() = cfg::PortLoopbackMode::PHY;
      });
    };
    auto teardown = [this, portId, originalLoopback]() {
      editPortConfig(portId, [&](cfg::Port& port) {
        port.loopbackMode() = *originalLoopback;
      });
    };
    return makeToggleWorker("prbs", apply, setup, teardown);
  }

  ConcurrencyWorker makeDrainWorker(PortID portId) {
    auto apply = [this, portId](bool drain) {
      editPortConfig(portId, [&](cfg::Port& port) {
        port.drainState() = drain ? cfg::PortDrainState::DRAINED
                                  : cfg::PortDrainState::UNDRAINED;
      });
    };
    return makeToggleWorker("drain", apply);
  }

  ConcurrencyWorker makePacketPuntWorker(PortID portId) {
    auto step = [this, portId]() {
      for (int i = 0; i < kPacketsPerStep; ++i) {
        auto pkt = utility::makeEthTxPacket(
            getSw(),
            getVlanIDForTx(),
            folly::MacAddress::fromHBO(kMacBase + kNumMacs),
            folly::MacAddress("01:80:c2:00:00:0e"),
            ETHERTYPE::ETHERTYPE_LLDP);
        getSw()->sendPacketOutOfPortAsync(std::move(pkt), portId);
      }
      std::this_thread::sleep_for(kPacketStepInterval);
    };
    return ConcurrencyWorker{"packet_punt", step};
  }

  std::optional<PortID> nonEcmpPort(size_t index) {
    auto ecmp = ecmpPorts();
    std::vector<PortID> others;
    for (const auto& port : masterLogicalInterfaceOrHyperPortIds()) {
      if (std::find(ecmp.begin(), ecmp.end(), port) == ecmp.end()) {
        others.push_back(port);
      }
    }
    if (index >= others.size()) {
      XLOG(WARN) << "Concurrency test: no spare port " << index;
      return std::nullopt;
    }
    return others[index];
  }

  ConcurrencyWorker makeMacLearningWorker(PortID portId) {
    auto originalMode = std::make_shared<cfg::L2LearningMode>();
    auto next = std::make_shared<uint64_t>(0);
    auto setup = [this, originalMode]() {
      reloadSharedConfig([&](cfg::SwitchConfig& config) {
        *originalMode = *config.switchSettings()->l2LearningMode();
        config.switchSettings()->l2LearningMode() =
            cfg::L2LearningMode::SOFTWARE;
      });
    };
    auto step = [this, portId, next]() {
      for (int i = 0; i < kMacLearnPacketsPerStep; ++i) {
        auto srcMac =
            folly::MacAddress::fromHBO(kMacBase + (*next)++ % kNumMacs);
        auto pkt = utility::makeEthTxPacket(
            getSw(),
            getVlanIDForTx(),
            srcMac,
            folly::MacAddress::BROADCAST,
            ETHERTYPE::ETHERTYPE_LLDP);
        getSw()->sendPacketOutOfPortAsync(std::move(pkt), portId);
      }
      std::this_thread::sleep_for(kPacketStepInterval);
    };
    auto teardown = [this, originalMode]() {
      reloadSharedConfig([&](cfg::SwitchConfig& config) {
        config.switchSettings()->l2LearningMode() = *originalMode;
      });
    };
    return ConcurrencyWorker{"mac_learning", step, setup, teardown};
  }

  std::vector<PortID> ecmpPorts() {
    std::vector<PortID> ports;
    ports.reserve(kEcmpWidth);
    for (int i = 0; i < kEcmpWidth; ++i) {
      ports.push_back(ecmpHelper().ecmpPortDescriptorAt(i).phyPortID());
    }
    return ports;
  }

  // Through the shared config, so config_reload does not revert it.
  void setLoopbackMode(PortID portId, cfg::PortLoopbackMode mode) {
    editPortConfig(
        portId, [mode](cfg::Port& port) { port.loopbackMode() = mode; });
  }

  ConcurrencyWorker makeLinkFlapWorker() {
    auto ports = ecmpPorts();
    auto upModes = std::make_shared<std::map<PortID, cfg::PortLoopbackMode>>();
    auto down = std::make_shared<std::set<PortID>>();
    auto next = std::make_shared<size_t>(0);
    auto setup = [this, ports, upModes]() {
      auto asic = hwAsicForSwitch(getCurrentSwitchIdForTesting());
      for (const auto& portId : ports) {
        auto port = getProgrammedState()->getPorts()->getNodeIf(portId);
        auto mode = port->getLoopbackMode();
        if (mode == cfg::PortLoopbackMode::NONE) {
          mode = asic->getDesiredLoopbackMode(port->getPortType());
        }
        (*upModes)[portId] = mode;
      }
    };
    auto step = [this, ports, upModes, down, next]() {
      const auto& portId = ports[(*next)++ % ports.size()];
      if (down->erase(portId)) {
        setLoopbackMode(portId, upModes->at(portId));
      } else {
        down->insert(portId);
        setLoopbackMode(portId, cfg::PortLoopbackMode::NONE);
      }
    };
    auto teardown = [this, upModes, down]() {
      for (const auto& portId : *down) {
        setLoopbackMode(portId, upModes->at(portId));
      }
      down->clear();
    };
    return ConcurrencyWorker{"link_flap", step, setup, teardown};
  }

  ConcurrencyWorker makeThriftReadWorker() {
    auto step = [this]() {
      ThriftHandler handler(getSw());
      std::map<int32_t, PortInfoThrift> portInfo;
      handler.getAllPortInfo(portInfo);
      std::vector<UnicastRoute> routeTable;
      handler.getRouteTable(routeTable);
      std::string runningConfig;
      handler.getRunningConfig(runningConfig);
      std::map<int32_t, InterfaceDetail> interfaces;
      handler.getAllInterfaces(interfaces);
      std::vector<ArpEntryThrift> arpTable;
      handler.getArpTable(arpTable);
      std::vector<NdpEntryThrift> ndpTable;
      handler.getNdpTable(ndpTable);
      if (!getSw()->getSwitchInfoTable().haveVoqSwitches()) {
        std::vector<L2EntryThrift> l2Table;
        handler.getL2Table(l2Table);
      }
      std::vector<AclEntryThrift> aclTable;
      handler.getAclTable(aclTable);
      std::map<std::string, HwPortStats> hwPortStats;
      handler.getHwPortStats(hwPortStats);
    };
    return ConcurrencyWorker{"thrift_reads", step};
  }

  utility::EcmpSetupAnyNPorts6& ecmpHelper() {
    if (!ecmpHelper_) {
      ecmpHelper_ =
          std::make_unique<utility::EcmpSetupAnyNPorts6>(getProgrammedState());
    }
    return *ecmpHelper_;
  }

  ConcurrencyWorker makeRouteWorker() {
    std::vector<NextHop> hops;
    hops.reserve(kEcmpWidth);
    for (int i = 0; i < kEcmpWidth; ++i) {
      hops.emplace_back(UnresolvedNextHop(
          folly::IPAddress(ecmpHelper().nhop(i).ip), ECMP_WEIGHT));
    }
    const RouteNextHopSet nhops(hops.begin(), hops.end());
    auto routes = std::make_shared<std::vector<UnicastRoute>>();
    auto prefixes = std::make_shared<std::vector<IpPrefix>>();
    for (int i = 0; i < kNumRoutes; ++i) {
      IpPrefix prefix;
      prefix.ip() = facebook::network::toBinaryAddress(
          folly::IPAddressV6(fmt::format("2401:db00:e112:{:x}::", i)));
      prefix.prefixLength() = 64;
      UnicastRoute route;
      route.dest() = prefix;
      route.nextHops() = util::fromRouteNextHopSet(nhops);
      routes->push_back(std::move(route));
      prefixes->push_back(std::move(prefix));
    }
    auto apply = [this, routes, prefixes](bool add) {
      ThriftHandler handler(getSw());
      if (add) {
        handler.addUnicastRoutes(
            static_cast<int16_t>(ClientID::BGPD),
            std::make_unique<std::vector<UnicastRoute>>(*routes));
      } else {
        handler.deleteUnicastRoutes(
            static_cast<int16_t>(ClientID::BGPD),
            std::make_unique<std::vector<IpPrefix>>(*prefixes));
      }
    };
    auto setup = [this]() {
      applyNewState(
          [this](const std::shared_ptr<SwitchState>& in) {
            return ecmpHelper().resolveNextHops(in, kEcmpWidth);
          },
          "concurrency test resolve next hops");
    };
    return makeToggleWorker("routes", apply, setup);
  }

  ConcurrencyWorker makeToggleWorker(
      std::string name,
      std::function<void(bool)> apply,
      std::function<void()> setup = {},
      std::function<void()> teardown = {}) {
    auto on = std::make_shared<bool>(false);
    auto step = [apply, on]() {
      *on = !*on;
      apply(*on);
    };
    auto toggleTeardown =
        [apply = std::move(apply), on, teardown = std::move(teardown)]() {
          if (*on) {
            apply(false);
            *on = false;
          }
          if (teardown) {
            teardown();
          }
        };
    return ConcurrencyWorker{
        std::move(name),
        std::move(step),
        std::move(setup),
        std::move(toggleTeardown)};
  }

  void editPortConfig(
      PortID portId,
      const std::function<void(cfg::Port&)>& edit) {
    reloadSharedConfig([&](cfg::SwitchConfig& config) {
      for (auto& port : *config.ports()) {
        if (PortID(*port.logicalID()) == portId) {
          edit(port);
        }
      }
    });
  }

  void reloadSharedConfig(const std::function<void(cfg::SwitchConfig&)>& edit) {
    // FIFO turns so a config writer looping back to back cannot starve others
    std::unique_lock<std::mutex> turn(configTurnMutex_);
    auto ticket = nextConfigTicket_++;
    configTurnCv_.wait(turn, [&]() { return servedConfigTicket_ == ticket; });
    turn.unlock();
    SCOPE_EXIT {
      {
        std::lock_guard<std::mutex> g(configTurnMutex_);
        ++servedConfigTicket_;
      }
      configTurnCv_.notify_all();
    };
    auto config = sharedConfig_.lock();
    edit(*config);
    getAgentEnsemble()->applyNewConfig(*config, false);
    ThriftHandler(getSw()).reloadConfig();
  }

  ConcurrencyWorker makeConfigReloadWorker() {
    auto portId = masterLogicalInterfaceOrHyperPortIds()[0];
    auto original = std::make_shared<std::optional<std::string>>();
    auto setup = [this, portId, original]() {
      auto config = sharedConfig_.lock();
      for (const auto& port : *config->ports()) {
        if (PortID(*port.logicalID()) == portId) {
          *original = port.description().to_optional();
        }
      }
    };
    auto apply = [this, portId, original](bool on) {
      editPortConfig(portId, [&](cfg::Port& port) {
        if (on) {
          port.description() = "concurrency_test";
        } else if (*original) {
          port.description() = **original;
        } else {
          port.description().reset();
        }
      });
    };
    return makeToggleWorker("config_reload", apply, setup);
  }

  std::vector<ConcurrencyWorker> selectedWorkers() {
    auto all = makeWorkers();
    if (FLAGS_concurrency_workers.empty()) {
      return all;
    }
    std::vector<std::string_view> names;
    folly::split(',', FLAGS_concurrency_workers, names, true);
    std::vector<ConcurrencyWorker> selected;
    for (const auto& name : names) {
      auto it = std::find_if(all.begin(), all.end(), [&](const auto& w) {
        return w.name == name;
      });
      if (it == all.end()) {
        throw FbossError("Unknown concurrency worker: ", name);
      }
      selected.push_back(*it);
    }
    return selected;
  }

  void runConcurrencyTest(std::vector<ConcurrencyWorker> workers) {
    XLOG(INFO) << "Concurrency test running " << workers.size()
               << " workers for " << FLAGS_concurrency_test_duration << "s";
    *sharedConfig_.lock() = getAgentEnsemble()->getCurrentConfig();
    for (auto& worker : workers) {
      XLOG(INFO) << "Concurrency worker: " << worker.name;
      if (worker.setup) {
        worker.setup();
      }
    }

    std::vector<WorkerProgress> progress(workers.size());
    startMonitor(workers, progress);
    SCOPE_EXIT {
      stopMonitor();
    };

    std::atomic<bool> stopWorkers{false};
    std::mutex errorMutex;
    std::optional<std::string> error;
    auto deadline = std::chrono::steady_clock::now() +
        std::chrono::seconds(FLAGS_concurrency_test_duration);
    std::vector<std::thread> threads;
    threads.reserve(workers.size());
    for (size_t i = 0; i < workers.size(); ++i) {
      threads.emplace_back([&, i]() {
        auto& worker = workers[i];
        while (!stopWorkers && std::chrono::steady_clock::now() < deadline) {
          progress[i].stepStart = std::chrono::steady_clock::now();
          try {
            worker.step();
          } catch (const std::exception& ex) {
            std::lock_guard<std::mutex> g(errorMutex);
            if (!error) {
              error = worker.name + ": " + ex.what();
            }
            stopWorkers = true;
          }
          progress[i].stepStart = std::chrono::steady_clock::time_point::max();
          ++progress[i].steps;
        }
      });
    }
    if (workers.empty()) {
      std::this_thread::sleep_until(deadline);
    }
    for (auto& thread : threads) {
      thread.join();
    }
    for (size_t i = 0; i < workers.size(); ++i) {
      XLOG(INFO) << "Concurrency worker " << workers[i].name << " ran "
                 << progress[i].steps << " steps";
    }

    std::this_thread::sleep_for(kSettleIntervals * sampleInterval());
    runProbe("switch state update", [this]() {
      getSw()->updateStateBlocking(
          "concurrency test probe", [](const std::shared_ptr<SwitchState>&) {
            return std::shared_ptr<SwitchState>();
          });
    });
    runProbe(
        "rib update", [this]() { getSw()->getRib()->waitForRibUpdates(); });
    stopMonitor();

    for (auto& worker : workers) {
      if (worker.teardown) {
        worker.teardown();
      }
    }
    if (error) {
      FAIL() << "Concurrency worker failed: " << *error;
    }
  }

 private:
  struct WorkerProgress {
    std::atomic<std::chrono::steady_clock::time_point> stepStart{
        std::chrono::steady_clock::time_point::max()};
    std::atomic<uint64_t> steps{0};
  };

  int64_t heartbeatMissCount() {
    fb303::ThreadCachedServiceData::get()->publishStats();
    AgentStats stats;
    getSw()->stats()->fillAgentStats(stats);
    return *stats.threadHeartBeatMiss();
  }

  void startMonitor(
      const std::vector<ConcurrencyWorker>& workers,
      const std::vector<WorkerProgress>& progress) {
    stopMonitor_ = false;
    monitor_ = std::thread([this, &workers, &progress]() {
      auto lastCount = heartbeatMissCount();
      int consecutive = 0;
      std::unique_lock<std::mutex> lock(monitorMutex_);
      while (!monitorCv_.wait_for(
          lock, sampleInterval(), [this]() { return stopMonitor_; })) {
        auto count = heartbeatMissCount();
        consecutive = count > lastCount ? consecutive + 1 : 0;
        if (consecutive > 0) {
          XLOG(WARN) << "Thread heartbeat miss count " << count << ", "
                     << consecutive << " consecutive intervals";
        }
        if (consecutive >= kMaxConsecutiveMisses) {
          XLOG(FATAL) << "Concurrency test: continuous thread heartbeat misses"
                      << " for " << consecutive << " intervals";
        }
        lastCount = count;
        auto now = std::chrono::steady_clock::now();
        for (size_t i = 0; i < workers.size(); ++i) {
          auto start = progress[i].stepStart.load();
          if (start != std::chrono::steady_clock::time_point::max() &&
              now - start > kStepTimeout) {
            XLOG(FATAL) << "Concurrency test: worker " << workers[i].name
                        << " step did not complete within "
                        << kStepTimeout.count() << "s";
          }
        }
      }
    });
  }

  void stopMonitor() {
    if (!monitor_.joinable()) {
      return;
    }
    {
      std::lock_guard<std::mutex> g(monitorMutex_);
      stopMonitor_ = true;
    }
    monitorCv_.notify_all();
    monitor_.join();
  }

  template <typename Fn>
  void runProbe(const std::string& name, Fn fn) {
    auto future = std::async(std::launch::async, fn);
    if (future.wait_for(kProbeTimeout) != std::future_status::ready) {
      XLOG(FATAL) << "Concurrency test: " << name << " probe did not complete"
                  << " within " << kProbeTimeout.count() << "s";
    }
    future.get();
  }

  std::thread monitor_;
  std::mutex monitorMutex_;
  std::condition_variable monitorCv_;
  bool stopMonitor_{false};
  folly::Synchronized<cfg::SwitchConfig, std::mutex> sharedConfig_;
  std::mutex configTurnMutex_;
  std::condition_variable configTurnCv_;
  uint64_t nextConfigTicket_{0};
  uint64_t servedConfigTicket_{0};
  std::unique_ptr<utility::EcmpSetupAnyNPorts6> ecmpHelper_;
};

class AgentConcurrencyErmTest : public AgentConcurrencyTest {
 protected:
  void setCmdLineFlagOverrides() const override {
    AgentConcurrencyTest::setCmdLineFlagOverrides();
    FLAGS_enable_ecmp_resource_manager = true;
  }
};

TEST_F(AgentConcurrencyTest, idle) {
  verifyAcrossWarmBoots([]() {}, [this]() { runConcurrencyTest({}); });
}

TEST_F(AgentConcurrencyTest, allWorkers) {
  verifyAcrossWarmBoots(
      []() {}, [this]() { runConcurrencyTest(selectedWorkers()); });
}

TEST_F(AgentConcurrencyErmTest, allWorkers) {
  verifyAcrossWarmBoots(
      []() {}, [this]() { runConcurrencyTest(selectedWorkers()); });
}

} // namespace facebook::fboss
