// Copyright (c) Meta Platforms, Inc. and affiliates.
//
// This source code is licensed under the BSD-style license found in the
// LICENSE file in the root directory of this source tree.

#include <folly/Benchmark.h>
#include <folly/IPAddress.h>
#include <folly/MacAddress.h>
#include <folly/init/Init.h>
#include <folly/io/IOBuf.h>

#include "fboss/agent/hw/sai/fake/FakeSai.h"
#include "fboss/agent/hw/sai/fake/FakeSaiParser.h"
#include "fboss/agent/hw/sai/fake/FakeSaiPipeline.h"

#include <arpa/inet.h>
#include <fmt/format.h>

using namespace facebook::fboss;

namespace {

const folly::MacAddress kRouterMac{"02:00:00:00:00:01"};
const folly::MacAddress kHostMac{"00:11:22:33:44:55"};
const folly::MacAddress kNbrMac{"00:aa:bb:cc:dd:ee"};
constexpr sai_object_id_t kSwitchId = 0;
constexpr sai_object_id_t kVr = 0;

std::unique_ptr<folly::IOBuf> makePacket(
    const folly::MacAddress& dstMac,
    uint32_t dstIp,
    uint16_t srcPort = 12345) {
  constexpr size_t kLen = 64;
  auto buf = folly::IOBuf::create(kLen);
  buf->append(kLen);
  auto* d = buf->writableData();
  memset(d, 0, kLen);
  memcpy(d, dstMac.bytes(), 6);
  memcpy(d + 6, kHostMac.bytes(), 6);
  d[12] = 0x08;
  d[14] = 0x45;
  d[16] = 0;
  d[17] = kLen - 14;
  d[22] = 64;
  d[23] = 17;
  uint32_t src = htonl(0x0a000101);
  uint32_t dst = htonl(dstIp);
  memcpy(d + 26, &src, 4);
  memcpy(d + 30, &dst, 4);
  uint16_t sp = htons(srcPort);
  uint16_t dp = htons(80);
  memcpy(d + 34, &sp, 2);
  memcpy(d + 36, &dp, 2);
  recalcIPv4Checksum(*buf, 14);
  return buf;
}

// A FakeSai with the dataplane enabled, torn down on destruction.
class Topology {
 public:
  Topology() {
    sai_service_method_table_t smt;
    sai_api_initialize(0, &smt);
    fs_ = FakeSai::getInstance();
    fs_->initDataplane();
    in_ = addPort();
    fs_->routeInterfaceManager.create(kVr, in_, SAI_ROUTER_INTERFACE_TYPE_PORT);
    fs_->routeInterfaceManager.get(in_rif()).setSrcMac(kRouterMac);
  }

  ~Topology() {
    fs_->shutdownDataplane();
    FakeSai::clear();
    fs_->initialized = false;
  }

  sai_object_id_t addPort() {
    auto port = fs_->portManager.create(
        std::vector<uint32_t>{lane_++}, uint32_t{100000});
    fs_->portManager.get(port).adminState = true;
    fs_->markForwardingDbDirty();
    return port;
  }

  // Routed egress port with one resolved next hop
  sai_object_id_t addNextHop() {
    auto port = addPort();
    auto rif = fs_->routeInterfaceManager.create(
        kVr, port, SAI_ROUTER_INTERFACE_TYPE_PORT);
    fs_->routeInterfaceManager.get(rif).setSrcMac(kRouterMac);
    auto ip = folly::IPAddress(
        fmt::format("172.16.{}.{}", lane_ / 250, lane_ % 250 + 1));
    fs_->neighborManager.create(
        FakeNeighborEntry{kSwitchId, rif, ip}, kNbrMac, 0u, 0u, true, true);
    fs_->markForwardingDbDirty();
    return fs_->nextHopManager.create(
        SAI_NEXT_HOP_TYPE_IP, ip, rif, std::vector<sai_uint32_t>{}, false);
  }

  void addRoutes(int count, sai_object_id_t nextHop) {
    for (int i = 0; i < count; ++i) {
      FakeRouteEntry key{
          kSwitchId,
          kVr,
          folly::CIDRNetwork(
              folly::IPAddressV4::fromLongHBO(0x0b000000 + (i << 8)), 24)};
      fs_->routeManager.create(key);
      auto& route = fs_->routeManager.get(key);
      route.nextHopId = nextHop;
      route.packetAction = SAI_PACKET_ACTION_FORWARD;
    }
    fs_->markForwardingDbDirty();
  }

  sai_object_id_t in_rif() const {
    return fs_->routeInterfaceManager.map().begin()->first;
  }

  FakeSai& fs() {
    return *fs_;
  }

  FakeSaiPipeline& pipeline() {
    return *fs_->pipeline;
  }

  sai_object_id_t in() const {
    return in_;
  }

 private:
  std::shared_ptr<FakeSai> fs_;
  sai_object_id_t in_{};
  uint32_t lane_{1};
};

void runL3(size_t iters, int routes, int ecmpWidth) {
  folly::BenchmarkSuspender setup;
  Topology topo;
  sai_object_id_t target;
  if (ecmpWidth <= 1) {
    target = topo.addNextHop();
  } else {
    auto& fs = topo.fs();
    target = fs.nextHopGroupManager.create(SAI_NEXT_HOP_GROUP_TYPE_ECMP);
    for (int i = 0; i < ecmpWidth; ++i) {
      fs.nextHopGroupManager.createMember(
          target, target, topo.addNextHop(), std::optional<sai_uint32_t>{});
    }
  }
  topo.addRoutes(routes, target);
  topo.pipeline().forwardingDb();
  auto pkt = makePacket(kRouterMac, 0x0b000005);
  setup.dismiss();
  for (size_t i = 0; i < iters; ++i) {
    auto result = topo.pipeline().processPacket(topo.in(), pkt->clone());
    folly::doNotOptimizeAway(result);
  }
  setup.rehire();
}

void runAcl(size_t iters, int rules) {
  folly::BenchmarkSuspender setup;
  Topology topo;
  topo.addRoutes(1, topo.addNextHop());
  auto& fs = topo.fs();
  auto table = fs.aclTableManager.create(
      SAI_ACL_STAGE_INGRESS,
      std::vector<sai_int32_t>{},
      std::vector<sai_int32_t>{},
      false,
      false,
      false,
      false,
      false,
      false,
      true,
      false,
      false,
      false,
      false,
      false,
      false,
      false,
      false,
      false,
      false,
      false,
      false,
      false,
      false,
      false,
      false,
      false,
      false,
      false,
      false,
      false,
      false,
      false,
      false,
      std::vector<sai_int32_t>{},
      false,
      false,
      sai_object_id_t{0},
      sai_object_id_t{0},
      sai_object_id_t{0},
      sai_object_id_t{0},
      sai_object_id_t{0});
  fs.switchManager.get(kSwitchId).setIngressAcl(table);
  for (int i = 0; i < rules; ++i) {
    auto& entry = fs.aclEntryManager.get(fs.aclEntryManager.create(table));
    entry.priority = rules - i;
    entry.fieldSrcIpV4Enable = true;
    entry.fieldSrcIpV4Data = folly::IPAddressV4::fromLongHBO(0xc0a80000 + i);
    entry.fieldSrcIpV4Mask = folly::IPAddressV4("255.255.255.255");
    entry.actionPacketActionEnable = true;
    entry.actionPacketActionData = SAI_PACKET_ACTION_DROP;
  }
  fs.markForwardingDbDirty();
  topo.pipeline().forwardingDb();
  auto pkt = makePacket(kRouterMac, 0x0b000005);
  setup.dismiss();
  for (size_t i = 0; i < iters; ++i) {
    auto result = topo.pipeline().processPacket(topo.in(), pkt->clone());
    folly::doNotOptimizeAway(result);
  }
  setup.rehire();
}

} // namespace

BENCHMARK(PacketParse, iters) {
  folly::BenchmarkSuspender setup;
  auto pkt = makePacket(kRouterMac, 0x0b000005);
  setup.dismiss();
  for (size_t i = 0; i < iters; ++i) {
    folly::doNotOptimizeAway(parsePacket(*pkt));
  }
  setup.rehire();
}

BENCHMARK(L3Forward_1Route, iters) {
  runL3(iters, 1, 1);
}

BENCHMARK(L3Forward_1kRoutes, iters) {
  runL3(iters, 1000, 1);
}

BENCHMARK(L3Forward_100kRoutes, iters) {
  runL3(iters, 100000, 1);
}

BENCHMARK(Ecmp_4way, iters) {
  runL3(iters, 1, 4);
}

BENCHMARK(Ecmp_64way, iters) {
  runL3(iters, 1, 64);
}

BENCHMARK(L2Forward_10kFdbEntries, iters) {
  folly::BenchmarkSuspender setup;
  Topology topo;
  auto& fs = topo.fs();
  auto vlan = fs.vlanManager.create(uint16_t{10});
  std::array<sai_object_id_t, 2> bps{};
  std::array<sai_object_id_t, 2> ports{};
  for (int i = 0; i < 2; ++i) {
    ports[i] = topo.addPort();
    fs.portManager.get(ports[i]).vlanId = 10;
    bps[i] = fs.bridgeManager.createMember(
        0,
        SAI_BRIDGE_PORT_TYPE_PORT,
        ports[i],
        true,
        SAI_BRIDGE_PORT_FDB_LEARNING_MODE_DISABLE);
    auto member = fs.vlanManager.createMember(vlan, vlan);
    fs.vlanManager.getMember(member).bridgePortId = bps[i];
  }
  for (uint64_t i = 0; i < 10000; ++i) {
    fs.fdbManager.create(
        FakeFdbEntry{
            kSwitchId, vlan, folly::MacAddress::fromHBO(0x020000000000 + i)},
        bps[1],
        SAI_FDB_ENTRY_TYPE_STATIC,
        0u);
  }
  fs.markForwardingDbDirty();
  topo.pipeline().forwardingDb();
  auto pkt = makePacket(folly::MacAddress::fromHBO(0x020000000000 + 9999), 0);
  setup.dismiss();
  for (size_t i = 0; i < iters; ++i) {
    auto result = topo.pipeline().processPacket(ports[0], pkt->clone());
    folly::doNotOptimizeAway(result);
  }
  setup.rehire();
}

BENCHMARK(Acl_10Rules, iters) {
  runAcl(iters, 10);
}

BENCHMARK(Acl_100Rules, iters) {
  runAcl(iters, 100);
}

BENCHMARK_DRAW_LINE();

BENCHMARK(ForwardingDbBuild_1kRoutes, iters) {
  folly::BenchmarkSuspender setup;
  Topology topo;
  topo.addRoutes(1000, topo.addNextHop());
  setup.dismiss();
  for (size_t i = 0; i < iters; ++i) {
    folly::doNotOptimizeAway(ForwardingDbManager::build(topo.fs()));
  }
  setup.rehire();
}

BENCHMARK(ForwardingDbBuild_100kRoutes, iters) {
  folly::BenchmarkSuspender setup;
  Topology topo;
  topo.addRoutes(100000, topo.addNextHop());
  setup.dismiss();
  for (size_t i = 0; i < iters; ++i) {
    folly::doNotOptimizeAway(ForwardingDbManager::build(topo.fs()));
  }
  setup.rehire();
}

// Programs routes through the SAI route API, then forwards one packet. With
// a rebuild per SAI call this was quadratic in the route count.
BENCHMARK(ProgramRoutesViaSaiThenForward_10k, iters) {
  for (size_t it = 0; it < iters; ++it) {
    folly::BenchmarkSuspender setup;
    Topology topo;
    auto nextHop = topo.addNextHop();
    sai_route_api_t* routeApi = nullptr;
    sai_api_query(SAI_API_ROUTE, reinterpret_cast<void**>(&routeApi));
    auto pkt = makePacket(kRouterMac, 0x0b000005);
    topo.pipeline().forwardingDb();
    setup.dismiss();

    for (uint32_t i = 0; i < 10000; ++i) {
      sai_route_entry_t entry{};
      entry.switch_id = kSwitchId;
      entry.vr_id = kVr;
      entry.destination.addr_family = SAI_IP_ADDR_FAMILY_IPV4;
      entry.destination.addr.ip4 = htonl(0x0b000000 + (i << 8));
      entry.destination.mask.ip4 = htonl(0xffffff00);
      std::array<sai_attribute_t, 2> attrs{};
      attrs[0].id = SAI_ROUTE_ENTRY_ATTR_PACKET_ACTION;
      attrs[0].value.s32 = SAI_PACKET_ACTION_FORWARD;
      attrs[1].id = SAI_ROUTE_ENTRY_ATTR_NEXT_HOP_ID;
      attrs[1].value.oid = nextHop;
      routeApi->create_route_entry(&entry, attrs.size(), attrs.data());
    }
    auto result = topo.pipeline().processPacket(topo.in(), pkt->clone());
    folly::doNotOptimizeAway(result);
    setup.rehire();
  }
}

int main(int argc, char** argv) {
  folly::Init init(&argc, &argv);
  folly::runBenchmarks();
  return 0;
}
