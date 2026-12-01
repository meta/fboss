// Copyright (c) Meta Platforms, Inc. and affiliates.

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include "fboss/cli/fboss2/commands/show/vrf/CmdShowVrf.h"
#include "fboss/cli/fboss2/test/CmdHandlerTestBase.h"

using namespace ::testing;

namespace facebook::fboss {

namespace {

std::vector<VrfInfo> createVrfs() {
  VrfInfo tenant;
  tenant.vrfId() = 24042;
  tenant.vni() = 24042;
  tenant.ports() = {"eth1/10/5"};

  VrfInfo empty;
  empty.vrfId() = 1;
  empty.name() = "blue";

  VrfInfo defaultVrf;
  defaultVrf.vrfId() = 0;
  defaultVrf.vni() = 16777215;
  for (int port = 10; port >= 1; --port) {
    defaultVrf.ports()->push_back(fmt::format("eth1/{}/1", port));
  }

  return {tenant, empty, defaultVrf};
}

} // namespace

class CmdShowVrfTestFixture : public CmdHandlerTestBase {};

TEST_F(CmdShowVrfTestFixture, queryClient) {
  setupMockedAgentServer();
  EXPECT_CALL(getMockAgent(), getVrfs(_)).WillOnce(Invoke([](auto& vrfs) {
    vrfs = createVrfs();
  }));

  auto model = CmdShowVrf().queryClient(localhost());

  ASSERT_EQ(model.vrfs()->size(), 3);
  const auto& defaultVrf = model.vrfs()->at(0);
  EXPECT_EQ(*defaultVrf.vrfId(), 0);
  EXPECT_FALSE(defaultVrf.name().has_value());
  EXPECT_EQ(*defaultVrf.vni(), 16777215);
  EXPECT_THAT(
      *defaultVrf.ports(),
      ElementsAre(
          "eth1/1/1",
          "eth1/2/1",
          "eth1/3/1",
          "eth1/4/1",
          "eth1/5/1",
          "eth1/6/1",
          "eth1/7/1",
          "eth1/8/1",
          "eth1/9/1",
          "eth1/10/1"));

  const auto& empty = model.vrfs()->at(1);
  EXPECT_EQ(*empty.vrfId(), 1);
  EXPECT_EQ(*empty.name(), "blue");
  EXPECT_FALSE(empty.vni().has_value());
  EXPECT_TRUE(empty.ports()->empty());

  const auto& tenant = model.vrfs()->at(2);
  EXPECT_EQ(*tenant.vrfId(), 24042);
  EXPECT_EQ(*tenant.vni(), 24042);
  EXPECT_THAT(*tenant.ports(), ElementsAre("eth1/10/5"));
}

TEST_F(CmdShowVrfTestFixture, printOutput) {
  auto cmd = CmdShowVrf();
  auto model = cmd.createModel(createVrfs());
  std::stringstream ss;
  cmd.printOutput(model, ss);

  std::string expected =
      " VRF    Name  VNI       Ports                                                                   \n"
      "-----------------------------------------------------------------------------------------------------\n"
      " 0      --    16777215  eth1/1/1 eth1/2/1 eth1/3/1 eth1/4/1 eth1/5/1 eth1/6/1 eth1/7/1 eth1/8/1 \n"
      "                        eth1/9/1 eth1/10/1                                                      \n"
      " 1      blue  --        --                                                                      \n"
      " 24042  --    24042     eth1/10/5                                                               \n"
      "\n";
  EXPECT_EQ(ss.str(), expected);
}

TEST_F(CmdShowVrfTestFixture, wikiDocHooks) {
  EXPECT_FALSE(CmdShowVrfTraits::description().empty());
  EXPECT_FALSE(CmdShowVrf::sampleModel().vrfs()->empty());
}

} // namespace facebook::fboss
