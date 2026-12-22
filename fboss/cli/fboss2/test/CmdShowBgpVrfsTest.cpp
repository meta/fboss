/*
 *  Copyright (c) Meta Platforms, Inc. and affiliates.
 *  All rights reserved.
 *
 *  This source code is licensed under the BSD-style license found in the
 *  LICENSE file in the root directory of this source tree. An additional grant
 *  of patent rights can be found in the PATENTS file in the same directory.
 *
 */

#include <sstream>

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include "fboss/cli/fboss2/commands/show/bgp/vrfs/CmdShowBgpVrfs.h"
#include "fboss/cli/fboss2/commands/show/bgp/vrfs/CmdShowBgpVrfsSummary.h"

using ::testing::HasSubstr;

namespace facebook::fboss {

TEST(CmdShowBgpVrfsTest, PrintsPeersUpdateGroupsAndRibVersionPerVrf) {
  auto model = CmdShowBgpVrfs::sampleModel();
  std::stringstream out;
  CmdShowBgpVrfs().printOutput(model, out);
  const auto output = out.str();

  EXPECT_THAT(output, HasSubstr("VRF 0"));
  EXPECT_THAT(output, HasSubstr("RIB version: 52817"));
  EXPECT_THAT(output, HasSubstr("Prefixes: IPv4 1200, IPv6 3400"));
  EXPECT_THAT(output, HasSubstr("Update groups: 1, 2"));
  EXPECT_THAT(output, HasSubstr("2001:db8:e11e:1062::4e"));
  EXPECT_THAT(output, HasSubstr("VRF 11"));
  EXPECT_THAT(output, HasSubstr("RIB: no routing table"));
}

TEST(CmdShowBgpVrfsTest, SummaryPrintsOneRowPerVrf) {
  auto model = CmdShowBgpVrfsSummary::sampleModel();
  std::stringstream out;
  CmdShowBgpVrfsSummary().printOutput(model, out);
  const auto output = out.str();

  EXPECT_THAT(output, HasSubstr("Established Peers"));
  EXPECT_THAT(output, HasSubstr("52817"));
  EXPECT_THAT(output, HasSubstr("--"));
}

TEST(CmdShowBgpVrfsTest, PrintsNoVrfs) {
  CmdShowBgpVrfs::RetType model;
  std::stringstream out;
  CmdShowBgpVrfs().printOutput(model, out);
  EXPECT_EQ("No VRFs.\n", out.str());
}

} // namespace facebook::fboss
