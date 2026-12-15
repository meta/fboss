// Copyright (c) Meta Platforms, Inc. and affiliates.
//
// This source code is licensed under the BSD-style license found in the
// LICENSE file in the root directory of this source tree.

/*
 * Standalone agent binary using FakeSai as the SAI backend.
 *
 * This binary bypasses hardware detection and always creates a
 * SaiFakePlatform with the forwarding pipeline enabled. It can run
 * on any devserver without real switch hardware.
 *
 * Usage:
 *   fake_sai_agent --config /path/to/agent.conf
 *
 * The forwarding pipeline is enabled by default. To disable it:
 *   fake_sai_agent --config /path/to/agent.conf --enable_fake_pipeline=false
 */

#include "fboss/agent/Main.h"

#include "fboss/agent/AgentConfig.h"
#include "fboss/agent/HwSwitch.h"
#include "fboss/agent/Platform.h"
#include "fboss/agent/platforms/sai/SaiFakePlatform.h"
#include "fboss/agent/single/MonolithicAgentInitializer.h"
#include "fboss/lib/platforms/PlatformProductInfo.h"

#include <gflags/gflags.h>
#include <memory>

DECLARE_bool(enable_fake_pipeline);

using namespace facebook::fboss;

namespace {

/*
 * Platform init function that always creates SaiFakePlatform. Set
 * mode=fake_sai in the agent config's defaultCommandLineArgs so the platform
 * type resolves to PLATFORM_FAKE_SAI without a fruid.json.
 */
std::unique_ptr<Platform> initFakeSaiPlatform(
    std::unique_ptr<AgentConfig> config,
    uint32_t hwFeaturesDesired,
    int16_t switchIndex) {
  auto productInfo =
      std::make_unique<PlatformProductInfo>(FLAGS_fruid_filepath);
  productInfo->initialize();
  auto platform = std::make_unique<SaiFakePlatform>(std::move(productInfo));
  platform->init(std::move(config), hwFeaturesDesired, switchIndex);
  return platform;
}

} // namespace

int main(int argc, char* argv[]) {
  setVersionInfo();

  // Enable the forwarding pipeline by default for this binary
  FLAGS_enable_fake_pipeline = true;

  auto config = fbossCommonInit(argc, argv);
  auto fbossInitializer = std::make_unique<MonolithicAgentInitializer>(
      std::move(config),
      (HwSwitch::FeaturesDesired::PACKET_RX_DESIRED |
       HwSwitch::FeaturesDesired::LINKSCAN_DESIRED),
      initFakeSaiPlatform);
  return facebook::fboss::fbossMain(argc, argv, std::move(fbossInitializer));
}
