// (c) Meta Platforms, Inc. and affiliates. Confidential and proprietary.

#include <gflags/gflags.h>
#include <gtest/gtest.h>

#include "common/init/light.h"
#include "fboss/agent/AgentFeatures.h"

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  // SwSwitch sends link and run state events to the netsystems_syslog Scribe
  // category unless --log_to_scribe=false. Make that the default for unit
  // tests; binaries that do not link SwSwitch have no such flag, which
  // makes this a no-op.
  gflags::SetCommandLineOptionWithMode(
      "log_to_scribe", "false", gflags::SET_FLAGS_DEFAULT);
  facebook::init::InitFacebookLight init(&argc, &argv);

  FLAGS_enable_nexthop_id_manager = true;
  FLAGS_resolve_nexthops_from_id = true;
  FLAGS_verify_fib_nexthop_id_consistency = true;

  return RUN_ALL_TESTS();
}
