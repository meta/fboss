/*
 *  Copyright (c) 2004-present, Facebook, Inc.
 *  All rights reserved.
 *
 *  This source code is licensed under the BSD-style license found in the
 *  LICENSE file in the root directory of this source tree. An additional grant
 *  of patent rights can be found in the PATENTS file in the same directory.
 *
 */

#pragma once

#include "fboss/agent/AgentFeatures.h"

#include "fboss/agent/AsicUtils.h"
#include "fboss/agent/SwAgentInitializer.h"
#include "fboss/agent/hw/test/ConfigFactory.h"
#include "fboss/agent/test/AgentEnsemble.h"
#include "fboss/agent/test/TestUtils.h"
#include "fboss/agent/test/utils/CoppTestUtils.h"
#include "fboss/agent/test/utils/DsfConfigUtils.h"
#include "fboss/agent/test/utils/LoadBalancerTestUtils.h"
#include "fboss/agent/test/utils/NetworkAITestUtils.h"
#include "fboss/agent/test/utils/VoqTestUtils.h"

#include <fmt/core.h>
#include <folly/Benchmark.h>
#include <folly/IPAddress.h>

namespace facebook::fboss {

// Shared port selection for the stats-collection benchmarks
// (HwStatsCollection, HwVoqStatsCollection, HwFlowletStatsCollectionAtScale),
// so all of them pick ports the same way on every switch type. Callers
// already need hasFabric/hasVoq for their own config decisions, so they're
// taken as parameters here instead of being looked up again:
// - Fabric and VOQ switches: every master port, uncapped, same as today.
//   onePortPerInterfaceConfig() only enables and configures (VOQ config
//   included) the ports it's given, so narrowing this list would leave
//   fabric/recycle/management/CPU ports disabled and their stats
//   uncollected by HwStatsCollection/HwVoqStatsCollection on these switch
//   types. HwFlowletStatsCollectionAtScale's ECMP/ARS setup isn't run here
//   anyway -- ARS is a Tomahawk-family (XGS) feature, and VOQ/fabric are
//   Jericho-family (DNX) switch types, so platforms that are VOQ or fabric
//   are already on the ARS known-bad list in sai_bench.materialized_JSON.
// - Plain NPU switches (not VOQ, not fabric): filter to INTERFACE_PORT/
//   HYPER_PORT and cap to maxPorts, so results are comparable across
//   platforms with different port counts. This is also where management/
//   recycle ports would otherwise sort ahead of the cutoff on some
//   platforms (e.g. WEDGE800BACT) if left unfiltered, and where
//   HwFlowletStatsCollectionAtScale actually builds ECMP/ARS groups from
//   the result, so it needs every port to be L3-capable.
inline std::vector<PortID> portsForStatsCollectionBenchmark(
    const AgentEnsemble& ensemble,
    int maxPorts,
    bool hasFabric,
    bool hasVoq) {
  if (hasFabric || hasVoq) {
    return ensemble.masterLogicalPortIds();
  }
  auto ports = ensemble.masterLogicalInterfaceOrHyperPortIds();
  ports.resize(std::min(static_cast<int>(ports.size()), maxPorts));
  return ports;
}

// How many collections the stats benchmarks run. Shared so that a benchmark
// measuring a delta against HwStatsCollection uses the same count on every
// platform, otherwise the two runs are not comparable.
inline int statsCollectionBenchmarkIterations(const AgentEnsemble* ensemble) {
  if (ensemble->getSw()->getSwitchInfoTable().haveVoqSwitches()) {
    // For VOQ switches we have 2K - 4K remote system ports (each with 4-8
    // VOQs). This is >10x of local ports on NPU platforms. Therefore, only run
    // 100 iterations.
    return 100;
  }
  if (ensemble->getSw()->getSwitchInfoTable().haveL3Switches() &&
      checkSameAndGetAsicForTesting(
          ensemble->getSw()->getHwAsicTable()->getL3Asics())
              ->getAsicVendor() == HwAsic::AsicVendor::ASIC_VENDOR_CHENAB) {
    // TODO(Chenab): 10'000 iterations take 30 minutes on Chenab. Debug this
    // slowness
    return 1000;
  }
  return 10'000;
}

// Route counters the stats benchmarks program, with the per ASIC caps applied.
// Shared for the same reason as the iteration count.
inline void programStatsCollectionRouteCounters(
    AgentEnsemble* ensemble,
    int numRouteCounters) {
  // Todo: route_counter is only enabled for ASIC_TYPE_YUBA RB role in
  // ASIC config. This is a temporary fix to make the test
  //  pass until we have a final decision on the route_counter feature
  // for general ASIC_TYPE_YUBA use case.
  const bool routeCountersSupported =
      ensemble->getSw()->getHwAsicTable()->isFeatureSupportedOnAnyAsic(
          HwAsic::Feature::ROUTE_COUNTERS) &&
      checkSameAndGetAsicForTesting(
          ensemble->getSw()->getHwAsicTable()->getL3Asics())
              ->getAsicType() != cfg::AsicType::ASIC_TYPE_YUBA;
  if (!routeCountersSupported) {
    return;
  }
  int maxRouteCounters = numRouteCounters;
  if (ensemble->getSw()->getSwitchInfoTable().haveL3Switches()) {
    auto l3AsicType = checkSameAndGetAsicForTesting(
                          ensemble->getSw()->getHwAsicTable()->getL3Asics())
                          ->getAsicType();
    if (l3AsicType == cfg::AsicType::ASIC_TYPE_EBRO ||
        l3AsicType == cfg::AsicType::ASIC_TYPE_P200) {
      // MT-762: counter Id 254 is preserved internally in SDK
      // >= 24.8.3001 for EBRO
      maxRouteCounters = 254;
    }
  }
  auto updater = ensemble->getSw()->getRouteUpdater();
  for (auto i = 0; i < maxRouteCounters; i++) {
    folly::CIDRNetwork nw{
        folly::IPAddress(fmt::format("2401:db00:0021:{:x}::", i)), 64};
    std::optional<RouteCounterID> counterID(std::to_string(i));
    UnicastRoute route = util::toUnicastRoute(
        nw,
        RouteNextHopEntry(
            makeNextHops({"1::"}), AdminDistance::EBGP, counterID));
    updater.addRoute(RouterID(0), ClientID::BGPD, route);
  }
  updater.program();
}

/*
 * Collect stats statsCollectionBenchmarkIterations() times and benchmark that.
 * Using a fixed number rather than letting framework
 * pick a N for internal iteration, since
 * - We want a large enough number to notice any memory bloat
 *   in this code path. Relying on the framework to pick a large
 *   enough iteration for us is dicey
 * - Comparing 10K iterations of 2 versions of code seems sufficient
 *   for us. Having the framework be aware that we are doing internal
 *   iteration (by letting it pick number of iterations), and calculating
 *   cost of a single iterations does not seem to have more fidelity
 */
inline void runStatsCollectionBenchmark(bool alwaysCollectVoqStats = false) {
  folly::BenchmarkSuspender suspender;
  std::unique_ptr<AgentEnsemble> ensemble{};
  // maximum 48 master logical ports (taken from wedge400) to get
  // consistent performance results across platforms with different
  // number of ports but same ASIC, e.g. wedge400 and minipack
  int numPortsToCollectStats = 48;
  // route counters in hardware is currently limited to 255.
  // this is due to the fact that in some platforms, route class id
  // (8 bits) is overloaded to support counter id.
  int numRouteCounters = 255;

  AgentEnsembleSwitchConfigFn initialConfigFn =
      [numPortsToCollectStats,
       alwaysCollectVoqStats](const AgentEnsemble& ensemble) {
        // Disable stats collection thread.
        FLAGS_enable_stats_update_thread = false;
        if (alwaysCollectVoqStats) {
          // Always collect VOQ stats for VOQ switches
          FLAGS_update_voq_stats_interval_s = 0;
        }
        // Disable DSF subscription on single-box test
        FLAGS_dsf_subscribe = false;
        // Enable fabric ports
        FLAGS_hide_fabric_ports = false;
        // Don't disable looped fabric ports
        FLAGS_disable_looped_fabric_ports = false;

        bool hasFabric =
            ensemble.getSw()->getSwitchInfoTable().haveFabricSwitches();
        bool hasVoq = ensemble.getSw()->getSwitchInfoTable().haveVoqSwitches();

        auto portsNew = portsForStatsCollectionBenchmark(
            ensemble, numPortsToCollectStats, hasFabric, hasVoq);

        auto config = utility::onePortPerInterfaceConfig(
            ensemble.getSw(),
            portsNew,
            !hasFabric /* interfaceHasSubnet */,
            !hasFabric /* setInterfaceMac */,
            utility::kBaseVlanId,
            hasFabric || hasVoq /*enable fabric ports*/);
        if (ensemble.getSw()->getSwitchInfoTable().haveVoqSwitches()) {
          utility::addNetworkAIQosMaps(config, ensemble.getL3Asics());
          utility::setDefaultCpuTrafficPolicyConfig(
              config, ensemble.getL3Asics(), ensemble.isSai());
          utility::addCpuQueueConfig(
              config, ensemble.getL3Asics(), ensemble.isSai());
          config.dsfNodes() =
              *utility::addRemoteIntfNodeCfg(*config.dsfNodes());
          config.loadBalancers()->push_back(
              utility::getEcmpFullHashConfig(ensemble.getL3Asics()));
        }
        return config;
      };

  ensemble =
      createAgentEnsemble(initialConfigFn, false /*disableLinkStateToggler*/);

  // Setup Remote Intf and System Ports
  if (ensemble->getSw()->getSwitchInfoTable().haveVoqSwitches()) {
    utility::setupRemoteIntfAndSysPorts(
        ensemble->getSw(),
        ensemble->getSw()->getHwAsicTable()->isFeatureSupportedOnAllAsic(
            HwAsic::Feature::RESERVED_ENCAP_INDEX_RANGE));
  }
  const int iterations = statsCollectionBenchmarkIterations(ensemble.get());

  programStatsCollectionRouteCounters(ensemble.get(), numRouteCounters);

  suspender.dismiss();
  for (auto i = 0; i < iterations; ++i) {
    ensemble->getSw()->updateStats();
  }
  suspender.rehire();
}

} // namespace facebook::fboss
