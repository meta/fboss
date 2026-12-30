// Copyright (c) Meta Platforms, Inc. and affiliates.

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <folly/MacAddress.h>
#include <folly/json/dynamic.h>
#include <folly/json/json.h>
#include <thrift/lib/cpp2/protocol/Serializer.h>
#include <thrift/lib/cpp2/reflection/testing.h>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#include "fboss/agent/gen-cpp2/switch_config_types.h"
#include "fboss/agent/gen-cpp2/switch_state_types.h"
#include "fboss/cli/fboss2/commands/show/interface/ipv6/ndp/CmdShowInterfaceIpv6Ndp.h"
#include "fboss/cli/fboss2/test/CmdHandlerTestBase.h"

using namespace ::testing;

namespace facebook::fboss {

namespace {

// The agent stores an interface MAC as MacAddress::u64NBO(). The link-local
// address of 02:00:00:00:00:01 is fe80::ff:fe00:1.
int64_t interfaceMac() {
  return static_cast<int64_t>(folly::MacAddress("02:00:00:00:00:01").u64NBO());
}

// Interface 2001 has its own RA settings. Two addresses share one /64, one is
// in a /56, and its /128 and IPv4 addresses are not advertised.
state::InterfaceFields makeHostInterface() {
  state::InterfaceFields intf;
  intf.interfaceId() = 2001;
  intf.vlanId() = 2001;
  intf.name() = "fboss2001";
  intf.mac() = interfaceMac();
  intf.addresses() = std::map<std::string, int16_t>{
      {"10.0.0.1", 24},
      {"2001:db8:a::1", 64},
      {"2001:db8:a::2", 64},
      {"2001:db8:100::1", 56},
      {"2001:db8:ffff::1", 128},
      {"fe80::ff:fe00:1", 64},
  };
  cfg::NdpConfig ndp;
  ndp.routerAdvertisementSeconds() = 4;
  ndp.curHopLimit() = 64;
  ndp.routerLifetime() = 900;
  ndp.prefixValidLifetimeSeconds() = 86400;
  ndp.prefixPreferredLifetimeSeconds() = 43200;
  ndp.routerAdvertisementManagedBit() = true;
  intf.ndpConfig() = ndp;
  return intf;
}

// Interface 2002 has no NDP settings apart from a router address.
state::InterfaceFields makeUplinkInterface() {
  state::InterfaceFields intf;
  intf.interfaceId() = 2002;
  intf.name() = "fboss2002";
  intf.mac() = interfaceMac();
  intf.addresses() = std::map<std::string, int16_t>{
      {"2001:db8:d::1", 64},
      {"fe80::ff:fe00:1", 64},
  };
  cfg::NdpConfig ndp;
  ndp.routerAddress() = "2001:db8:d::1";
  intf.ndpConfig() = ndp;
  return intf;
}

// The agent's getCurrentStateJSON("interfaceMaps") encoding: SimpleJSON of
// map<SwitchIdList, map<interfaceId, InterfaceFields>>.
std::string makeInterfaceMapsJson() {
  auto toDynamic = [](const state::InterfaceFields& intf) {
    return folly::parseJson(
        apache::thrift::SimpleJSONSerializer::serialize<std::string>(intf));
  };
  folly::dynamic interfaces = folly::dynamic::object;
  interfaces["2002"] = toDynamic(makeUplinkInterface());
  interfaces["2001"] = toDynamic(makeHostInterface());
  folly::dynamic interfaceMaps = folly::dynamic::object;
  interfaceMaps["id=0"] = std::move(interfaces);
  return folly::toJson(interfaceMaps);
}

std::map<int32_t, InterfaceDetail> makeInterfaceDetails() {
  InterfaceDetail host;
  host.interfaceName() = "fboss2001";
  host.interfaceId() = 2001;
  host.mac() = "02:00:00:00:00:01";
  host.portNames() = std::vector<std::string>{"eth1/1/1", "eth1/2/1"};
  InterfaceDetail uplink;
  uplink.interfaceName() = "fboss2002";
  uplink.interfaceId() = 2002;
  uplink.portNames() = std::vector<std::string>{"eth1/3/1"};
  return {{2001, host}, {2002, uplink}};
}

// Every prefix is advertised on-link and autonomous (0xc0).
cli::Ipv6NdpPrefixEntry
makePrefix(const std::string& prefix, int32_t valid, int32_t preferred) {
  cli::Ipv6NdpPrefixEntry entry;
  entry.prefix() = prefix;
  entry.advertise() = true;
  entry.onLink() = true;
  entry.autonomous() = true;
  entry.validLifetimeSeconds() = valid;
  entry.preferredLifetimeSeconds() = preferred;
  return entry;
}

cli::InterfaceIpv6NdpEntry makeExpectedHost() {
  cli::InterfaceIpv6NdpEntry intf;
  intf.name() = "fboss2001";
  intf.interfaceId() = 2001;
  intf.vlanId() = 2001;
  intf.routerAdvertisementSeconds() = 4;
  intf.curHopLimit() = 64;
  intf.routerLifetime() = 900;
  intf.prefixValidLifetimeSeconds() = 86400;
  intf.prefixPreferredLifetimeSeconds() = 43200;
  intf.routerAdvertisementManagedBit() = true;
  intf.routerAdvertisementOtherBit() = false;
  intf.routerAddress() = "fe80::ff:fe00:1";
  intf.routerAddressConfigured() = false;
  intf.prefixes() = std::vector<cli::Ipv6NdpPrefixEntry>{
      makePrefix("2001:db8:a::/64", 86400, 43200),
      makePrefix("2001:db8:100::/56", 86400, 43200),
      makePrefix("fe80::/64", 86400, 43200),
  };
  return intf;
}

cli::InterfaceIpv6NdpEntry makeExpectedUplink() {
  cli::InterfaceIpv6NdpEntry intf;
  intf.name() = "fboss2002";
  intf.interfaceId() = 2002;
  intf.routerAdvertisementSeconds() = 0;
  intf.curHopLimit() = 255;
  intf.routerLifetime() = 1800;
  intf.prefixValidLifetimeSeconds() = 2592000;
  intf.prefixPreferredLifetimeSeconds() = 604800;
  intf.routerAdvertisementManagedBit() = false;
  intf.routerAdvertisementOtherBit() = false;
  intf.routerAddress() = "2001:db8:d::1";
  intf.routerAddressConfigured() = true;
  intf.prefixes() = std::vector<cli::Ipv6NdpPrefixEntry>{
      makePrefix("2001:db8:d::/64", 2592000, 604800),
      makePrefix("fe80::/64", 2592000, 604800),
  };
  return intf;
}

cli::ShowInterfaceIpv6NdpModel makeModel(
    std::vector<cli::InterfaceIpv6NdpEntry> interfaces) {
  cli::ShowInterfaceIpv6NdpModel model;
  model.interfaces() = std::move(interfaces);
  return model;
}

} // namespace

class CmdShowInterfaceIpv6NdpTestFixture : public CmdHandlerTestBase {};

TEST_F(CmdShowInterfaceIpv6NdpTestFixture, queryClientReadsSwitchState) {
  setupMockedAgentServer();
  EXPECT_CALL(
      getMockAgent(), getCurrentStateJSON(_, Pointee(Eq("interfaceMaps"))))
      .WillOnce([](std::string& ret, std::unique_ptr<std::string>) {
        ret = makeInterfaceMapsJson();
      });
  EXPECT_CALL(getMockAgent(), getAllInterfaces(_)).WillOnce([](auto& details) {
    details = makeInterfaceDetails();
  });

  auto model = CmdShowInterfaceIpv6Ndp().queryClient(localhost(), {});

  EXPECT_THRIFT_EQ(
      model, makeModel({makeExpectedHost(), makeExpectedUplink()}));
}

TEST_F(CmdShowInterfaceIpv6NdpTestFixture, selectsByNameIdOrMemberPort) {
  const auto json = makeInterfaceMapsJson();
  const auto details = makeInterfaceDetails();
  const auto host = makeModel({makeExpectedHost()});
  const auto uplink = makeModel({makeExpectedUplink()});

  EXPECT_THRIFT_EQ(
      CmdShowInterfaceIpv6Ndp::createModel(json, details, {"fboss2001"}), host);
  EXPECT_THRIFT_EQ(
      CmdShowInterfaceIpv6Ndp::createModel(json, details, {"2002"}), uplink);
  EXPECT_THRIFT_EQ(
      CmdShowInterfaceIpv6Ndp::createModel(json, details, {"eth1/2/1"}), host);
}

// Without a getAllInterfaces() entry, the RA source address comes from the
// MAC in the switch state.
TEST_F(CmdShowInterfaceIpv6NdpTestFixture, routerAddressFromStateMac) {
  auto model = CmdShowInterfaceIpv6Ndp::createModel(
      makeInterfaceMapsJson(), {}, {"fboss2001"});

  EXPECT_THRIFT_EQ(model, makeModel({makeExpectedHost()}));
}

TEST_F(CmdShowInterfaceIpv6NdpTestFixture, unknownNameThrows) {
  try {
    CmdShowInterfaceIpv6Ndp::createModel(
        makeInterfaceMapsJson(),
        makeInterfaceDetails(),
        {"eth1/1/1", "eth9/9/9"});
    FAIL() << "Expected std::invalid_argument";
  } catch (const std::invalid_argument& e) {
    EXPECT_THAT(e.what(), HasSubstr("eth9/9/9"));
    EXPECT_THAT(e.what(), Not(HasSubstr("eth1/1/1")));
  }
}

TEST_F(CmdShowInterfaceIpv6NdpTestFixture, printOutput) {
  std::stringstream ss;
  CmdShowInterfaceIpv6Ndp().printOutput(
      makeModel({makeExpectedHost(), makeExpectedUplink()}), ss);

  const std::string expected =
      " Interface  ID    RA Interval  Hop Limit  RA Lifetime  Prefix Valid  Prefix Preferred  M    O    RA Address      \n"
      "----------------------------------------------------------------------------------------------------------------------------\n"
      " fboss2001  2001  4            64         900          86400         43200             on   off  fe80::ff:fe00:1 \n"
      " fboss2002  2002  0            255        1800         2592000       604800            off  off  2001:db8:d::1   \n"
      "\n"
      " Interface  Prefix             Advertise  On-Link  Autonomous  Valid    Preferred \n"
      "------------------------------------------------------------------------------------------\n"
      " fboss2001  2001:db8:a::/64    on         on       on          86400    43200     \n"
      " fboss2001  2001:db8:100::/56  on         on       on          86400    43200     \n"
      " fboss2001  fe80::/64          on         on       on          86400    43200     \n"
      " fboss2002  2001:db8:d::/64    on         on       on          2592000  604800    \n"
      " fboss2002  fe80::/64          on         on       on          2592000  604800    \n"
      "\n";
  EXPECT_EQ(ss.str(), expected);
}

// --fmt json uses the NdpConfig field names and leaves an unset VLAN out.
TEST_F(CmdShowInterfaceIpv6NdpTestFixture, jsonUsesNdpConfigFieldNames) {
  auto json = folly::parseJson(
      apache::thrift::SimpleJSONSerializer::serialize<std::string>(
          CmdShowInterfaceIpv6Ndp::createModel(
              makeInterfaceMapsJson(), makeInterfaceDetails(), {"fboss2002"})));

  const auto& intf = json["interfaces"][0];
  EXPECT_EQ(intf.count("vlanId"), 0);
  EXPECT_EQ(intf["routerLifetime"].asInt(), 1800);
  EXPECT_EQ(intf["routerAddress"].asString(), "2001:db8:d::1");
  EXPECT_TRUE(intf["routerAddressConfigured"].asBool());
  EXPECT_EQ(
      intf["prefixes"][0],
      folly::parseJson(
          R"({"prefix": "2001:db8:d::/64", "advertise": true, "onLink": true,
              "autonomous": true, "validLifetimeSeconds": 2592000,
              "preferredLifetimeSeconds": 604800})"));
}

// CLI reference wiki hooks: the description names the prefixes RAs leave out,
// and the rendered sample shows both tables.
TEST_F(CmdShowInterfaceIpv6NdpTestFixture, wikiDocHooks) {
  EXPECT_THAT(
      std::string(CmdShowInterfaceIpv6NdpTraits::description()),
      HasSubstr("except /128s"));
  std::stringstream ss;
  CmdShowInterfaceIpv6Ndp().printOutput(
      CmdShowInterfaceIpv6Ndp::sampleModel(), ss);
  EXPECT_THAT(ss.str(), HasSubstr("RA Address"));
  EXPECT_THAT(ss.str(), HasSubstr(" fe80::/64 "));
}

} // namespace facebook::fboss
