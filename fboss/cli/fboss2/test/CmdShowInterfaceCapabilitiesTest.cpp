// Copyright (c) Meta Platforms, Inc. and affiliates.

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include "fboss/cli/fboss2/commands/show/interface/capabilities/CmdShowInterfaceCapabilities.h"
#include "fboss/cli/fboss2/test/CmdHandlerTestBase.h"

using namespace ::testing;

namespace facebook::fboss {

class CmdShowInterfaceCapabilitiesTestFixture : public CmdHandlerTestBase {};

TEST_F(CmdShowInterfaceCapabilitiesTestFixture, wikiDocHooks) {
  EXPECT_FALSE(CmdShowInterfaceCapabilitiesTraits::description().empty());
  auto model = CmdShowInterfaceCapabilities::sampleModel();
  EXPECT_FALSE(model.portProfiles()->empty());
  std::stringstream ss;
  CmdShowInterfaceCapabilities().printOutput(model, ss);
  const std::string output = ss.str();

  EXPECT_THAT(output, HasSubstr("eth1/1/1"));
  EXPECT_THAT(output, HasSubstr("PROFILE_400G_4_PAM4_RS544X2N_OPTICAL"));
}

} // namespace facebook::fboss
