/*
 *  Copyright (c) 2004-present, Facebook, Inc.
 *  All rights reserved.
 *
 *  This source code is licensed under the BSD-style license found in the
 *  LICENSE file in the root directory of this source tree. An additional grant
 *  of patent rights can be found in the PATENTS file in the same directory.
 *
 */

#include "fboss/agent/test/RouteScaleGenerators.h"
#include "fboss/agent/hw/mock/MockPlatform.h"
#include "fboss/agent/test/EcmpSetupHelper.h"
#include "fboss/agent/test/HwTestHandle.h"
#include "fboss/agent/test/RouteGeneratorTestUtils.h"
#include "fboss/agent/test/TestUtils.h"

namespace {
auto constexpr kChunkSize = 4000;
} // namespace
namespace facebook::fboss {

TEST(EcmpSetupHelperTest, UsesInterfacePolicyUnlessOverridden) {
  auto cfg = testConfigA(cfg::SwitchType::NPU);
  auto portRifCfg = testConfigAWithPortInterfaces();
  cfg.vlanPorts()->erase(cfg.vlanPorts()->begin() + 4);
  cfg.interfaces()->push_back(portRifCfg.interfaces()[4]);
  auto handle = createTestHandle(&cfg);
  const auto state = handle->getSw()->getState();
  const PortDescriptor vlanPort(PortID(1));
  const PortDescriptor routedPort(PortID(5));
  const boost::container::flat_set<PortDescriptor> ports{vlanPort, routedPort};

  const utility::EcmpSetupAnyNPorts6 helper(state);
  const auto resolved = helper.resolveNextHops(state, ports);
  const auto vlanNeighbor = resolved->getInterfaces()
                                ->getNode(InterfaceID(1))
                                ->getNdpTable()
                                ->getEntryIf(helper.ip(vlanPort));
  const auto portNeighbor = resolved->getInterfaces()
                                ->getNode(InterfaceID(6005))
                                ->getNdpTable()
                                ->getEntryIf(helper.ip(routedPort));
  ASSERT_NE(vlanNeighbor, nullptr);
  ASSERT_NE(portNeighbor, nullptr);
  const auto macFor = [&](const auto& s, const auto& neighbor) {
    return s->getVlans()->getNode(VlanID(1))->getMacTable()->getMacIf(
        neighbor->getMac());
  };
  EXPECT_NE(macFor(resolved, vlanNeighbor), nullptr);
  EXPECT_EQ(macFor(resolved, portNeighbor), nullptr);
  EXPECT_EQ(
      macFor(helper.unresolveNextHops(resolved, ports), vlanNeighbor), nullptr);

  const utility::EcmpSetupAnyNPorts6 legacyFalse(state, false);
  const utility::EcmpSetupAnyNPorts6 legacyTrue(state, true);
  EXPECT_EQ(
      macFor(legacyFalse.resolveNextHops(state, ports), vlanNeighbor), nullptr);
  EXPECT_NE(
      macFor(legacyTrue.resolveNextHops(state, ports), vlanNeighbor), nullptr);
}

TEST(RouteScaleGeneratorsTest, RSWDistribution) {
  auto cfg = getTestConfig();
  auto handle = createTestHandle(&cfg);
  auto routeDistributionGen = utility::RSWRouteScaleGenerator(
      handle->getSw()->getState(),
      handle->getSw()->needL2EntryForNeighbor(),
      kChunkSize,
      2);

  verifyRouteCount(routeDistributionGen, kExtraRoutes, 7947);
  verifyChunking(routeDistributionGen, 7947, kChunkSize);
}

TEST(RouteScaleGeneratorsTest, FSWDistribution) {
  auto cfg = getTestConfig();
  auto handle = createTestHandle(&cfg);
  auto routeDistributionGen = utility::FSWRouteScaleGenerator(
      handle->getSw()->getState(),
      handle->getSw()->needL2EntryForNeighbor(),
      kChunkSize,
      2);

  verifyRouteCount(routeDistributionGen, kExtraRoutes, 16000);
  verifyChunking(routeDistributionGen, 16000, kChunkSize);
}

TEST(RouteScaleGeneratorsTest, THAlpmDistribution) {
  auto cfg = getTestConfig();
  auto handle = createTestHandle(&cfg);
  auto routeDistributionGen = utility::THAlpmRouteScaleGenerator(
      handle->getSw()->getState(),
      handle->getSw()->needL2EntryForNeighbor(),
      kChunkSize,
      2);

  verifyRouteCount(routeDistributionGen, kExtraRoutes, 33400);
  verifyChunking(routeDistributionGen, 33400, kChunkSize);
}

TEST(RouteScaleGeneratorsTest, HgridDuRouteScaleGenerator) {
  auto cfg = getTestConfig();
  auto handle = createTestHandle(&cfg);
  auto routeDistributionGen = utility::HgridDuRouteScaleGenerator(
      handle->getSw()->getState(),
      handle->getSw()->needL2EntryForNeighbor(),
      kChunkSize,
      2);

  verifyRouteCount(routeDistributionGen, kExtraRoutes, 37249);
  verifyChunking(routeDistributionGen, 37249, kChunkSize);
}

TEST(RouteScaleGeneratorsTest, HgridUuRouteScaleGenerator) {
  auto cfg = getTestConfig();
  auto handle = createTestHandle(&cfg);
  auto routeDistributionGen = utility::HgridUuRouteScaleGenerator(
      handle->getSw()->getState(),
      handle->getSw()->needL2EntryForNeighbor(),
      kChunkSize,
      2);

  verifyRouteCount(routeDistributionGen, kExtraRoutes, 48350);
  verifyChunking(routeDistributionGen, 48350, kChunkSize);
}

TEST(RouteScaleGeneratorsTest, ETSWRouteScaleGenerator) {
  auto cfg = getTestConfig();
  auto handle = createTestHandle(&cfg);
  auto routeDistributionGen = utility::ETSWRouteScaleGenerator(
      handle->getSw()->getState(),
      handle->getSw()->needL2EntryForNeighbor(),
      kChunkSize,
      2);

  verifyRouteCount(routeDistributionGen, kExtraRoutes, 125000);
  verifyChunking(routeDistributionGen, 125000, kChunkSize);
}

TEST(RouteScaleGeneratorsTest, TurboFSWRouteScaleGenerator) {
  auto cfg = getTestConfig();
  auto handle = createTestHandle(&cfg);
  auto routeDistributionGen = utility::TurboFSWRouteScaleGenerator(
      handle->getSw()->getState(),
      handle->getSw()->needL2EntryForNeighbor(),
      kChunkSize,
      64);
  verifyRouteCount(routeDistributionGen, kExtraRoutes, 7803);
  // Chunking in TurboFSWRouteScaleGenerator is dictated by label distribution
  // which is bespoke to TurboFSWRouteScaleGenerator, so skip verifyChunking for
  // this generator
}

} // namespace facebook::fboss
