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

int main(int argc, char** argv) {
  folly::Init init(&argc, &argv);
  folly::runBenchmarks();
  return 0;
}
