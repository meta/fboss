// Copyright (c) Meta Platforms, Inc. and affiliates.

#include "fboss/agent/test/AgentHwTest.h"
#include "fboss/agent/test/TestUtils.h"
#include "fboss/agent/test/gen-cpp2/production_features_types.h"

#include <folly/logging/xlog.h>

#include <algorithm>

namespace facebook::fboss {

namespace {
constexpr uint32_t kBatchSize{512};
} // namespace

class AgentVrfScaleTest : public AgentHwTest {
 public:
  std::vector<ProductionFeature> getProductionFeaturesVerified()
      const override {
    return {ProductionFeature::MULTI_VRF};
  }

 protected:
  // Including the default VRF
  std::optional<uint32_t> maxVrfs() const {
    return checkSameAndGetAsicForTesting(getAgentEnsemble()->getL3Asics())
        ->getMaxVrfs();
  }

  // VRFs 1 to numVrfs, in batches
  void addVrfs(uint32_t numVrfs) {
    for (uint32_t begin = 1; begin <= numVrfs; begin += kBatchSize) {
      const auto end = std::min(numVrfs + 1, begin + kBatchSize);
      std::vector<VrfEntry> vrfs;
      for (auto id = begin; id < end; ++id) {
        vrfs.emplace_back().vrfId() = static_cast<int32_t>(id);
      }
      getSw()->addVrfs(vrfs);
      XLOG(INFO) << "Added " << end - 1 << " of " << numVrfs << " VRFs";
    }
  }

  uint32_t numVrfsInState(uint32_t numVrfs) const {
    const auto state = getProgrammedState();
    uint32_t count = 0;
    for (uint32_t id = 1; id <= numVrfs; ++id) {
      if (state->getVrfs()->getNodeIf(RouterID(id))) {
        ++count;
      }
    }
    return count;
  }
};

// The ASIC's maximum number of VRFs, the default VRF included
TEST_F(AgentVrfScaleTest, MaxVrfs) {
  const auto max = maxVrfs();
  ASSERT_TRUE(max.has_value()) << "No VRF limit for an ASIC with MULTI_VRF";
  const uint32_t numVrfs = *max - 1;
  auto setup = [&]() { addVrfs(numVrfs); };
  auto verify = [&]() { EXPECT_EQ(numVrfsInState(numVrfs), numVrfs); };
  verifyAcrossWarmBoots(setup, verify);
}

} // namespace facebook::fboss
