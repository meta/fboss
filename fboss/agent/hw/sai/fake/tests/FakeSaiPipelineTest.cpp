// Copyright (c) Meta Platforms, Inc. and affiliates.
//
// This source code is licensed under the BSD-style license found in the
// LICENSE file in the root directory of this source tree.

#include <gtest/gtest.h>

#include "fboss/agent/hw/sai/fake/FakeSai.h"
#include "fboss/agent/hw/sai/fake/FakeSaiParser.h"
#include "fboss/agent/hw/sai/fake/FakeSaiPipeline.h"

#include <folly/IPAddress.h>
#include <folly/MacAddress.h>
#include <folly/io/IOBuf.h>

#include <fmt/format.h>

#include <chrono>
#include <condition_variable>
#include <mutex>
#include <optional>
#include <set>

using namespace facebook::fboss;

namespace {

const folly::MacAddress kRouterMac{"02:00:00:00:00:01"};
const folly::MacAddress kHostMac{"00:11:22:33:44:55"};
const folly::MacAddress kHostMac2{"00:11:22:33:44:66"};
const folly::MacAddress kNbrMac{"00:aa:bb:cc:dd:ee"};
constexpr sai_object_id_t kSwitchId = 0;
constexpr sai_object_id_t kVr = 0;
constexpr sai_object_id_t kDefaultBridge = 0;

struct Pkt {
  folly::MacAddress dstMac{kRouterMac};
  folly::MacAddress srcMac{kHostMac};
  std::optional<uint16_t> vlan;
  uint16_t etherType{0x0800};
  folly::IPAddress srcIp{"10.0.1.1"};
  folly::IPAddress dstIp{"10.0.2.1"};
  uint8_t ttl{64};
  uint8_t proto{17};
  uint16_t srcPort{12345};
  uint16_t dstPort{80};
  uint8_t dscp{0};
  uint16_t arpOp{0};
  uint8_t icmpType{0};
  size_t payload{20};

  std::unique_ptr<folly::IOBuf> build() const {
    std::vector<uint8_t> b;
    auto put16 = [&](uint16_t v) {
      b.push_back(v >> 8);
      b.push_back(v & 0xFF);
    };
    b.insert(b.end(), dstMac.bytes(), dstMac.bytes() + 6);
    b.insert(b.end(), srcMac.bytes(), srcMac.bytes() + 6);
    if (vlan) {
      put16(0x8100);
      put16(*vlan);
    }
    bool ipv6 = etherType == 0x86DD;
    put16(etherType);
    size_t l3Start = b.size();
    if (etherType == 0x0806) {
      put16(1);
      put16(0x0800);
      b.push_back(6);
      b.push_back(4);
      put16(arpOp);
      b.resize(b.size() + 20, 0);
    } else if (etherType == 0x0800 || ipv6) {
      size_t l4Len = 8 + payload;
      if (!ipv6) {
        b.push_back(0x45);
        b.push_back(dscp << 2);
        put16(20 + l4Len);
        put16(0);
        put16(0);
        b.push_back(ttl);
        b.push_back(proto);
        put16(0);
      } else {
        b.push_back(0x60 | (dscp >> 2));
        b.push_back((dscp & 0x03) << 6);
        put16(0);
        put16(l4Len);
        b.push_back(proto);
        b.push_back(ttl);
      }
      auto src = srcIp.bytes();
      auto dst = dstIp.bytes();
      b.insert(b.end(), src, src + srcIp.byteCount());
      b.insert(b.end(), dst, dst + dstIp.byteCount());
      if (proto == 1 || proto == 58) {
        b.push_back(icmpType);
        b.push_back(0);
        put16(0);
        put16(0);
        put16(0);
      } else {
        put16(srcPort);
        put16(dstPort);
        put16(l4Len);
        put16(0);
      }
      b.resize(b.size() + payload, 0xAB);
    } else {
      b.resize(b.size() + 46, 0);
    }
    auto buf = folly::IOBuf::copyBuffer(b.data(), b.size());
    if (etherType == 0x0800) {
      recalcIPv4Checksum(*buf, l3Start);
    }
    return buf;
  }
};

bool ipv4ChecksumValid(const folly::IOBuf& pkt, size_t l3Offset) {
  auto copy = pkt.clone();
  copy->coalesce();
  const uint8_t* p = copy->data() + l3Offset;
  uint32_t sum = 0;
  for (int i = 0; i < 20; i += 2) {
    sum += (p[i] << 8) | p[i + 1];
  }
  while (sum >> 16) {
    sum = (sum & 0xFFFF) + (sum >> 16);
  }
  return sum == 0xFFFF;
}

} // namespace

class FakeSaiPipelineTest : public ::testing::Test {
 protected:
  void SetUp() override {
    sai_service_method_table_t smt;
    sai_api_initialize(0, &smt);
    fs_ = FakeSai::getInstance();
    fs_->initDataplane();
  }

  void TearDown() override {
    fs_->shutdownDataplane();
    FakeSai::clear();
    fs_->initialized = false;
  }

  FakeSaiPipeline& pipeline() {
    return *fs_->pipeline;
  }

  uint64_t stat(sai_object_id_t oid, sai_stat_id_t id) const {
    return fs_->stats.get(oid, id);
  }

  // A stat of the port's egress queue with this index
  uint64_t queueStat(sai_object_id_t port, uint8_t index, sai_stat_id_t id) {
    for (const auto& [queueId, queue] : fs_->queueManager.map()) {
      bool egressQueue = queue.type == SAI_QUEUE_TYPE_UNICAST ||
          queue.type == SAI_QUEUE_TYPE_MULTICAST;
      if (egressQueue && queue.port == port && queue.index == index) {
        return stat(queueId, id);
      }
    }
    return 0;
  }

  PipelineResult rx(sai_object_id_t port, const Pkt& pkt) {
    return pipeline().processPacket(port, pkt.build());
  }

  sai_object_id_t addPort() {
    auto port = fs_->portManager.create(
        std::vector<uint32_t>{nextLane_++}, uint32_t{100000});
    fs_->portManager.get(port).adminState = true;
    for (uint8_t index = 0; index < 8; ++index) {
      fs_->queueManager.create(SAI_QUEUE_TYPE_UNICAST, port, index, port);
    }
    fs_->markForwardingDbDirty();
    return port;
  }

  sai_object_id_t addPortRif(
      sai_object_id_t portOrLag,
      sai_object_id_t vr = kVr,
      folly::MacAddress mac = kRouterMac) {
    auto rif = fs_->routeInterfaceManager.create(
        vr, portOrLag, SAI_ROUTER_INTERFACE_TYPE_PORT);
    fs_->routeInterfaceManager.get(rif).setSrcMac(mac);
    fs_->markForwardingDbDirty();
    return rif;
  }

  void addNeighbor(
      sai_object_id_t rif,
      const std::string& ip,
      folly::MacAddress mac = kNbrMac,
      sai_uint32_t encapIndex = 0,
      bool isLocal = true,
      bool noHostRoute = true,
      sai_uint32_t metadata = 0) {
    fs_->neighborManager.create(
        FakeNeighborEntry{kSwitchId, rif, folly::IPAddress(ip)},
        mac,
        metadata,
        encapIndex,
        isLocal,
        noHostRoute);
    fs_->markForwardingDbDirty();
  }

  sai_object_id_t addNextHop(
      sai_object_id_t rif,
      const std::string& ip,
      bool disableTtlDecrement = false) {
    auto nh = fs_->nextHopManager.create(
        SAI_NEXT_HOP_TYPE_IP,
        folly::IPAddress(ip),
        rif,
        std::vector<sai_uint32_t>{},
        disableTtlDecrement);
    fs_->markForwardingDbDirty();
    return nh;
  }

  void addRoute(
      const std::string& prefix,
      sai_object_id_t nextHop,
      sai_int32_t action = SAI_PACKET_ACTION_FORWARD,
      sai_object_id_t vr = kVr,
      sai_uint32_t metadata = 0) {
    FakeRouteEntry key{kSwitchId, vr, folly::IPAddress::createNetwork(prefix)};
    fs_->routeManager.create(key);
    auto& route = fs_->routeManager.get(key);
    route.nextHopId = nextHop;
    route.packetAction = action;
    route.metadata = metadata;
    fs_->markForwardingDbDirty();
  }

  sai_object_id_t addTrap(
      sai_hostif_trap_type_t type,
      sai_packet_action_t action = SAI_PACKET_ACTION_TRAP) {
    auto trap =
        fs_->hostIfTrapManager.create(type, action, 1u, sai_object_id_t{0});
    fs_->markForwardingDbDirty();
    return trap;
  }

  sai_object_id_t addBridgePort(
      sai_object_id_t portOrLag,
      sai_int32_t learningMode = SAI_BRIDGE_PORT_FDB_LEARNING_MODE_DISABLE) {
    auto bp = fs_->bridgeManager.createMember(
        kDefaultBridge,
        SAI_BRIDGE_PORT_TYPE_PORT,
        portOrLag,
        true,
        learningMode);
    fs_->markForwardingDbDirty();
    return bp;
  }

  sai_object_id_t addVlan(uint16_t vid) {
    auto vlan = fs_->vlanManager.create(vid);
    fs_->markForwardingDbDirty();
    return vlan;
  }

  void addVlanMember(sai_object_id_t vlan, sai_object_id_t bp, bool tagged) {
    auto member = fs_->vlanManager.createMember(vlan, vlan);
    auto& m = fs_->vlanManager.getMember(member);
    m.bridgePortId = bp;
    m.vlanTaggingMode =
        tagged ? SAI_VLAN_TAGGING_MODE_TAGGED : SAI_VLAN_TAGGING_MODE_UNTAGGED;
    fs_->markForwardingDbDirty();
  }

  void setPvid(sai_object_id_t port, uint16_t vid) {
    fs_->portManager.get(port).vlanId = vid;
    fs_->markForwardingDbDirty();
  }

  void addFdb(sai_object_id_t vlan, folly::MacAddress mac, sai_object_id_t bp) {
    fs_->fdbManager.create(
        FakeFdbEntry{kSwitchId, vlan, mac}, bp, SAI_FDB_ENTRY_TYPE_STATIC, 0u);
    fs_->markForwardingDbDirty();
  }

  sai_object_id_t addAclTable(sai_int32_t stage = SAI_ACL_STAGE_INGRESS) {
    auto table = fs_->aclTableManager.create(
        stage,
        std::vector<sai_int32_t>{},
        std::vector<sai_int32_t>{},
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
    if (stage == SAI_ACL_STAGE_INGRESS) {
      fs_->switchManager.get(kSwitchId).setIngressAcl(table);
    }
    fs_->markForwardingDbDirty();
    return table;
  }

  FakeAclEntry& addAclEntry(sai_object_id_t table, sai_uint32_t priority) {
    auto entryId = fs_->aclEntryManager.create(table);
    auto& entry = fs_->aclEntryManager.get(entryId);
    entry.priority = priority;
    fs_->markForwardingDbDirty();
    return entry;
  }

  // Two routed ports: traffic enters on in_ and is routed to out_.
  void setupRouted() {
    in_ = addPort();
    out_ = addPort();
    inRif_ = addPortRif(in_);
    outRif_ = addPortRif(out_, kVr, folly::MacAddress("02:00:00:00:00:02"));
    addNeighbor(outRif_, "10.0.2.2");
    nh_ = addNextHop(outRif_, "10.0.2.2");
    addRoute("10.0.2.0/24", nh_);
  }

  std::shared_ptr<FakeSai> fs_;
  uint32_t nextLane_{1};
  sai_object_id_t in_{}, out_{}, inRif_{}, outRif_{}, nh_{};
};

// --- Parser ---

TEST_F(FakeSaiPipelineTest, ParseIPv4Tcp) {
  Pkt p;
  p.proto = 6;
  p.dscp = 10;
  auto meta = parsePacket(*p.build());
  EXPECT_TRUE(meta.valid);
  EXPECT_TRUE(meta.isIPv4);
  EXPECT_EQ(meta.dstMac, kRouterMac);
  EXPECT_EQ(meta.dstIP, folly::IPAddress("10.0.2.1"));
  EXPECT_EQ(meta.ttl, 64);
  EXPECT_EQ(meta.dscp, 10);
  EXPECT_EQ(meta.l4SrcPort, 12345);
  EXPECT_EQ(meta.l4DstPort, 80);
  EXPECT_EQ(meta.l3Offset, 14);
}

TEST_F(FakeSaiPipelineTest, ParseIPv6AndVlan) {
  Pkt p;
  p.vlan = 100;
  p.etherType = 0x86DD;
  p.srcIp = folly::IPAddress("2001:db8::1");
  p.dstIp = folly::IPAddress("2001:db8:1::1");
  p.ttl = 7;
  auto meta = parsePacket(*p.build());
  EXPECT_TRUE(meta.isIPv6);
  EXPECT_TRUE(meta.vlanTagged);
  EXPECT_EQ(meta.vlanId, 100);
  EXPECT_EQ(meta.ttl, 7);
  EXPECT_EQ(meta.l3Offset, 18);
  EXPECT_EQ(meta.dstIP, folly::IPAddress("2001:db8:1::1"));
}

TEST_F(FakeSaiPipelineTest, ParseArpAndRunt) {
  Pkt arp;
  arp.etherType = 0x0806;
  arp.arpOp = 2;
  EXPECT_EQ(parsePacket(*arp.build()).arpOp, 2);
  auto runt = folly::IOBuf::copyBuffer("short", 5);
  EXPECT_FALSE(parsePacket(*runt).valid);
}

TEST_F(FakeSaiPipelineTest, ObjectTypeQuery) {
  auto port = addPort();
  auto rif = addPortRif(port);
  auto nh = addNextHop(rif, "10.0.0.1");
  EXPECT_EQ(sai_object_type_query(port), SAI_OBJECT_TYPE_PORT);
  EXPECT_EQ(sai_object_type_query(rif), SAI_OBJECT_TYPE_ROUTER_INTERFACE);
  EXPECT_EQ(sai_object_type_query(nh), SAI_OBJECT_TYPE_NEXT_HOP);
  EXPECT_EQ(
      sai_object_type_query(fs_->lagManager.create()), SAI_OBJECT_TYPE_LAG);
  EXPECT_NE(port, SAI_NULL_OBJECT_ID);
}

// --- Ingress port flow ---

TEST_F(FakeSaiPipelineTest, AdminDownPortDrops) {
  setupRouted();
  fs_->portManager.get(in_).adminState = false;
  fs_->markForwardingDbDirty();
  auto result = rx(in_, Pkt{});
  EXPECT_TRUE(result.egress.empty());
  EXPECT_EQ(stat(in_, SAI_PORT_STAT_IF_IN_DISCARDS), 1);
}

TEST_F(FakeSaiPipelineTest, NoL2InterfaceDrops) {
  auto port = addPort();
  auto result = rx(port, Pkt{});
  ASSERT_EQ(result.drops.size(), 1);
  EXPECT_EQ(result.drops[0], "no l2 interface");
}

TEST_F(FakeSaiPipelineTest, IngressLagMemberUsesLagRif) {
  auto lag = fs_->lagManager.create();
  auto member = addPort();
  fs_->lagManager.createMember(lag, lag, member, false);
  addPortRif(lag);
  out_ = addPort();
  outRif_ = addPortRif(out_);
  addNeighbor(outRif_, "10.0.2.2");
  addRoute("10.0.2.0/24", addNextHop(outRif_, "10.0.2.2"));
  auto cpuTrap = addTrap(SAI_HOSTIF_TRAP_TYPE_IP2ME);
  addRoute("10.0.9.9/32", fs_->getCpuPort());

  auto result = rx(member, Pkt{});
  ASSERT_EQ(result.egress.size(), 1);
  EXPECT_EQ(result.egress[0].port, out_);

  Pkt toMe;
  toMe.dstIp = folly::IPAddress("10.0.9.9");
  result = rx(member, toMe);
  ASSERT_EQ(result.punts.size(), 1);
  EXPECT_EQ(result.punts[0].trapId, cpuTrap);
  EXPECT_EQ(result.punts[0].ingressPort, member);
  EXPECT_EQ(result.punts[0].ingressLag, lag);
}

// --- .1Q bridge flow ---

class FakeSaiBridgeTest : public FakeSaiPipelineTest {
 protected:
  void SetUp() override {
    FakeSaiPipelineTest::SetUp();
    vlan_ = addVlan(kVid);
    for (int i = 0; i < 3; ++i) {
      ports_[i] = addPort();
      setPvid(ports_[i], kVid);
      bps_[i] = addBridgePort(ports_[i]);
      addVlanMember(vlan_, bps_[i], i == 2 /* tagged */);
    }
  }

  static constexpr uint16_t kVid = 100;
  sai_object_id_t vlan_{};
  std::array<sai_object_id_t, 3> ports_{};
  std::array<sai_object_id_t, 3> bps_{};
};

TEST_F(FakeSaiBridgeTest, FdbHitTagsPerEgressMember) {
  addFdb(vlan_, kHostMac2, bps_[2]);
  Pkt p;
  p.dstMac = kHostMac2;
  auto result = rx(ports_[0], p);
  ASSERT_EQ(result.egress.size(), 1);
  EXPECT_EQ(result.egress[0].port, ports_[2]);
  auto meta = parsePacket(*result.egress[0].packet);
  EXPECT_TRUE(meta.vlanTagged);
  EXPECT_EQ(meta.vlanId, kVid);

  // Tagged ingress to an untagged member is stripped
  addFdb(vlan_, kHostMac, bps_[1]);
  p.dstMac = kHostMac;
  p.srcMac = kHostMac2;
  p.vlan = kVid;
  result = rx(ports_[2], p);
  ASSERT_EQ(result.egress.size(), 1);
  EXPECT_EQ(result.egress[0].port, ports_[1]);
  EXPECT_FALSE(parsePacket(*result.egress[0].packet).vlanTagged);
}

TEST_F(FakeSaiBridgeTest, UnknownUnicastFloodsExceptIngress) {
  Pkt p;
  p.dstMac = folly::MacAddress("00:de:ad:be:ef:00");
  auto result = rx(ports_[0], p);
  std::set<sai_object_id_t> out;
  for (const auto& e : result.egress) {
    out.insert(e.port);
  }
  EXPECT_EQ(out, (std::set<sai_object_id_t>{ports_[1], ports_[2]}));
}

TEST_F(FakeSaiBridgeTest, FdbFlushViaSaiFloodsAgain) {
  addFdb(vlan_, kHostMac2, bps_[2]);
  Pkt p;
  p.dstMac = kHostMac2;
  ASSERT_EQ(rx(ports_[0], p).egress.size(), 1);

  sai_fdb_api_t* fdbApi = nullptr;
  sai_api_query(SAI_API_FDB, reinterpret_cast<void**>(&fdbApi));
  sai_attribute_t attr;
  attr.id = SAI_FDB_FLUSH_ATTR_BRIDGE_PORT_ID;
  attr.value.oid = bps_[2];
  ASSERT_EQ(fdbApi->flush_fdb_entries(kSwitchId, 1, &attr), SAI_STATUS_SUCCESS);
  EXPECT_EQ(rx(ports_[0], p).egress.size(), 2);
}

TEST_F(FakeSaiBridgeTest, SamePortIsFiltered) {
  addFdb(vlan_, kHostMac2, bps_[0]);
  Pkt p;
  p.dstMac = kHostMac2;
  auto result = rx(ports_[0], p);
  EXPECT_TRUE(result.egress.empty());
}

TEST_F(FakeSaiBridgeTest, HardwareLearningNotifiesOnce) {
  fs_->bridgeManager.getMember(bps_[0]).learningMode =
      SAI_BRIDGE_PORT_FDB_LEARNING_MODE_HW;
  fs_->markForwardingDbDirty();
  Pkt p;
  p.dstMac = folly::MacAddress::BROADCAST;
  auto result = rx(ports_[0], p);
  ASSERT_EQ(result.learned.size(), 1);
  EXPECT_EQ(result.learned[0].mac, kHostMac);
  EXPECT_EQ(result.learned[0].bridgePort, bps_[0]);
  EXPECT_EQ(result.learned[0].vlan, vlan_);
  EXPECT_TRUE(rx(ports_[0], p).learned.empty());

  // Learned entry forwards before FBOSS programs it
  Pkt reply;
  reply.dstMac = kHostMac;
  reply.srcMac = kHostMac2;
  result = rx(ports_[1], reply);
  ASSERT_EQ(result.egress.size(), 1);
  EXPECT_EQ(result.egress[0].port, ports_[0]);
}

TEST_F(FakeSaiBridgeTest, MacMoveAgesOldPortThenLearnsNewPort) {
  for (auto bp : {bps_[0], bps_[1]}) {
    fs_->bridgeManager.getMember(bp).learningMode =
        SAI_BRIDGE_PORT_FDB_LEARNING_MODE_HW;
  }
  fs_->markForwardingDbDirty();
  Pkt p;
  p.dstMac = folly::MacAddress::BROADCAST;
  ASSERT_EQ(rx(ports_[0], p).learned.size(), 1);

  auto result = rx(ports_[1], p);
  ASSERT_EQ(result.learned.size(), 2);
  EXPECT_EQ(result.learned[0].event, SAI_FDB_EVENT_AGED);
  EXPECT_EQ(result.learned[0].bridgePort, bps_[0]);
  EXPECT_EQ(result.learned[1].event, SAI_FDB_EVENT_LEARNED);
  EXPECT_EQ(result.learned[1].bridgePort, bps_[1]);
}

TEST_F(FakeSaiBridgeTest, SecondMoveAgesLastNotifiedPort) {
  for (auto bp : bps_) {
    fs_->bridgeManager.getMember(bp).learningMode =
        SAI_BRIDGE_PORT_FDB_LEARNING_MODE_HW;
  }
  fs_->fdbManager.create(
      FakeFdbEntry{kSwitchId, vlan_, kHostMac},
      bps_[0],
      SAI_FDB_ENTRY_TYPE_DYNAMIC,
      0u);
  fs_->markForwardingDbDirty();
  Pkt p;
  p.srcMac = kHostMac;
  p.dstMac = folly::MacAddress::BROADCAST;
  ASSERT_EQ(rx(ports_[1], p).learned.size(), 2);

  // FBOSS has not reprogrammed the entry yet, so it last heard about port 1
  auto result = rx(ports_[2], p);
  ASSERT_EQ(result.learned.size(), 2);
  EXPECT_EQ(result.learned[0].event, SAI_FDB_EVENT_AGED);
  EXPECT_EQ(result.learned[0].bridgePort, bps_[1]);
  EXPECT_EQ(result.learned[1].bridgePort, bps_[2]);
}

TEST_F(FakeSaiBridgeTest, StaticEntryDoesNotMove) {
  fs_->bridgeManager.getMember(bps_[1]).learningMode =
      SAI_BRIDGE_PORT_FDB_LEARNING_MODE_HW;
  addFdb(vlan_, kHostMac, bps_[0]);
  Pkt p;
  p.dstMac = folly::MacAddress::BROADCAST;
  EXPECT_TRUE(rx(ports_[1], p).learned.empty());
}

TEST_F(FakeSaiBridgeTest, LearningDisabledDoesNotNotify) {
  Pkt p;
  p.dstMac = folly::MacAddress::BROADCAST;
  EXPECT_TRUE(rx(ports_[0], p).learned.empty());
}

TEST_F(FakeSaiBridgeTest, VlanRifRoutesRouterMac) {
  auto vlanRif = fs_->routeInterfaceManager.create(
      kVr, vlan_, SAI_ROUTER_INTERFACE_TYPE_VLAN);
  fs_->routeInterfaceManager.get(vlanRif).setSrcMac(kRouterMac);
  addNeighbor(vlanRif, "10.0.2.2", kHostMac2);
  addFdb(vlan_, kHostMac2, bps_[2]);
  addRoute("10.0.2.0/24", addNextHop(vlanRif, "10.0.2.2"));

  auto result = rx(ports_[0], Pkt{});
  ASSERT_EQ(result.egress.size(), 1);
  EXPECT_EQ(result.egress[0].port, ports_[2]);
  auto meta = parsePacket(*result.egress[0].packet);
  EXPECT_EQ(meta.dstMac, kHostMac2);
  EXPECT_EQ(meta.srcMac, kRouterMac);
  EXPECT_EQ(meta.vlanId, kVid);
  EXPECT_EQ(meta.ttl, 63);
}

TEST_F(FakeSaiBridgeTest, MyMacEntryRoutes) {
  auto vlanRif = fs_->routeInterfaceManager.create(
      kVr, vlan_, SAI_ROUTER_INTERFACE_TYPE_VLAN);
  folly::MacAddress myMac("02:00:00:00:99:99");
  fs_->myMacManager.create(myMac, folly::MacAddress::BROADCAST, kVid);
  addNeighbor(vlanRif, "10.0.2.2", kHostMac2);
  addFdb(vlan_, kHostMac2, bps_[1]);
  addRoute("10.0.2.0/24", addNextHop(vlanRif, "10.0.2.2"));
  Pkt p;
  p.dstMac = myMac;
  auto result = rx(ports_[0], p);
  ASSERT_EQ(result.egress.size(), 1);
  EXPECT_EQ(result.egress[0].port, ports_[1]);
}

// --- Router flow ---

TEST_F(FakeSaiPipelineTest, RoutedPacketIsRewritten) {
  setupRouted();
  auto result = rx(in_, Pkt{});
  ASSERT_EQ(result.egress.size(), 1);
  EXPECT_EQ(result.egress[0].port, out_);
  auto meta = parsePacket(*result.egress[0].packet);
  EXPECT_EQ(meta.dstMac, kNbrMac);
  EXPECT_EQ(meta.srcMac, folly::MacAddress("02:00:00:00:00:02"));
  EXPECT_EQ(meta.ttl, 63);
  EXPECT_TRUE(ipv4ChecksumValid(*result.egress[0].packet, meta.l3Offset));
  EXPECT_EQ(stat(in_, SAI_PORT_STAT_IF_IN_UCAST_PKTS), 1);
  EXPECT_EQ(stat(out_, SAI_PORT_STAT_IF_OUT_UCAST_PKTS), 1);
}

TEST_F(FakeSaiPipelineTest, IPv6Routed) {
  setupRouted();
  addNeighbor(outRif_, "2001:db8::2");
  addRoute("2001:db8:1::/64", addNextHop(outRif_, "2001:db8::2"));
  Pkt p;
  p.etherType = 0x86DD;
  p.srcIp = folly::IPAddress("2001:db8::9");
  p.dstIp = folly::IPAddress("2001:db8:1::1");
  auto result = rx(in_, p);
  ASSERT_EQ(result.egress.size(), 1);
  EXPECT_EQ(parsePacket(*result.egress[0].packet).ttl, 63);
}

TEST_F(FakeSaiPipelineTest, NotRouterMacOnPortRifDrops) {
  setupRouted();
  Pkt p;
  p.dstMac = kHostMac2;
  EXPECT_TRUE(rx(in_, p).egress.empty());
}

TEST_F(FakeSaiPipelineTest, LongestPrefixWins) {
  setupRouted();
  auto other = addPort();
  auto otherRif = addPortRif(other);
  addNeighbor(otherRif, "10.0.3.2");
  addRoute("10.0.2.128/25", addNextHop(otherRif, "10.0.3.2"));
  Pkt p;
  p.dstIp = folly::IPAddress("10.0.2.200");
  EXPECT_EQ(rx(in_, p).egress.at(0).port, other);
  p.dstIp = folly::IPAddress("10.0.2.5");
  EXPECT_EQ(rx(in_, p).egress.at(0).port, out_);
}

TEST_F(FakeSaiPipelineTest, VrfIsolation) {
  setupRouted();
  auto vr2 = fs_->virtualRouteManager.create();
  auto port2 = addPort();
  addPortRif(port2, vr2);
  auto result = rx(port2, Pkt{});
  EXPECT_TRUE(result.egress.empty());
  ASSERT_EQ(result.drops.size(), 1);
  EXPECT_EQ(result.drops[0], "no route");
}

TEST_F(FakeSaiPipelineTest, RouteActionsAndCpuNextHop) {
  setupRouted();
  auto ip2me = addTrap(SAI_HOSTIF_TRAP_TYPE_IP2ME);
  auto bgp = addTrap(SAI_HOSTIF_TRAP_TYPE_BGP);
  addRoute("10.0.3.0/24", SAI_NULL_OBJECT_ID, SAI_PACKET_ACTION_DROP);
  addRoute("10.0.4.0/24", SAI_NULL_OBJECT_ID, SAI_PACKET_ACTION_TRAP);
  addRoute("10.0.0.1/32", fs_->getCpuPort());

  Pkt p;
  p.dstIp = folly::IPAddress("10.0.3.1");
  EXPECT_TRUE(rx(in_, p).egress.empty());

  p.dstIp = folly::IPAddress("10.0.4.1");
  auto result = rx(in_, p);
  ASSERT_EQ(result.punts.size(), 1);
  EXPECT_EQ(result.punts[0].trapId, ip2me);

  p.dstIp = folly::IPAddress("10.0.0.1");
  p.proto = 6;
  p.dstPort = 179;
  result = rx(in_, p);
  ASSERT_EQ(result.punts.size(), 1);
  EXPECT_EQ(result.punts[0].trapId, bgp);
  EXPECT_EQ(result.punts[0].ingressPort, in_);
}

TEST_F(FakeSaiPipelineTest, ConnectedSubnetAndHostRoutes) {
  setupRouted();
  auto neighborMiss = addTrap(SAI_HOSTIF_TRAP_TYPE_NEIGHBOR_MISS);
  addRoute("10.0.5.0/24", outRif_);
  addNeighbor(outRif_, "10.0.5.7", kHostMac2);
  Pkt p;
  p.dstIp = folly::IPAddress("10.0.5.7");
  auto result = rx(in_, p);
  ASSERT_EQ(result.egress.size(), 1);
  EXPECT_EQ(parsePacket(*result.egress[0].packet).dstMac, kHostMac2);

  p.dstIp = folly::IPAddress("10.0.5.8");
  result = rx(in_, p);
  ASSERT_EQ(result.punts.size(), 1);
  EXPECT_EQ(result.punts[0].trapId, neighborMiss);

  // Neighbor without NO_HOST_ROUTE installs a host route
  addNeighbor(outRif_, "10.0.7.7", kHostMac2, 0, true, false);
  p.dstIp = folly::IPAddress("10.0.7.7");
  EXPECT_EQ(rx(in_, p).egress.size(), 1);
}

TEST_F(FakeSaiPipelineTest, EcmpSpreadsAndIsStable) {
  setupRouted();
  auto nhg = fs_->nextHopGroupManager.create(SAI_NEXT_HOP_GROUP_TYPE_ECMP);
  std::set<sai_object_id_t> ports;
  for (int i = 0; i < 4; ++i) {
    auto port = addPort();
    auto rif = addPortRif(port);
    auto ip = fmt::format("10.1.{}.2", i);
    addNeighbor(rif, ip);
    fs_->nextHopGroupManager.createMember(
        nhg, nhg, addNextHop(rif, ip), std::optional<sai_uint32_t>{});
    ports.insert(port);
  }
  fs_->markForwardingDbDirty();
  addRoute("10.9.0.0/16", nhg);

  std::set<sai_object_id_t> hit;
  for (uint16_t sport = 1000; sport < 1200; ++sport) {
    Pkt p;
    p.dstIp = folly::IPAddress("10.9.0.1");
    p.srcPort = sport;
    auto first = rx(in_, p).egress.at(0).port;
    EXPECT_EQ(rx(in_, p).egress.at(0).port, first);
    hit.insert(first);
  }
  EXPECT_EQ(hit, ports);
}

TEST_F(FakeSaiPipelineTest, EcmpBalancesStructuredFlows) {
  setupRouted();
  auto nhg = fs_->nextHopGroupManager.create(SAI_NEXT_HOP_GROUP_TYPE_ECMP);
  for (int i = 0; i < 4; ++i) {
    auto rif = addPortRif(addPort());
    auto ip = fmt::format("10.1.{}.2", i);
    addNeighbor(rif, ip);
    fs_->nextHopGroupManager.createMember(
        nhg, nhg, addNextHop(rif, ip), std::optional<sai_uint32_t>{});
  }
  fs_->markForwardingDbDirty();
  addRoute("10.9.0.0/16", nhg);

  addRoute("2800::/16", nhg);
  // The flows of the agent load balancing tests: source and destination
  // addresses and ports swept together, each member allowed 25% deviation
  // from an even share
  std::map<sai_object_id_t, int> perPort;
  for (int i = 0; i < 100; ++i) {
    for (int j = 0; j < 100; ++j) {
      Pkt p;
      p.etherType = 0x86DD;
      p.srcIp = folly::IPAddress(fmt::format("1001::1:{}", i + 1));
      p.dstIp = folly::IPAddress(fmt::format("2800:2::{}", j + 1));
      p.srcPort = 10000 + i;
      p.dstPort = 20000 + j;
      ++perPort[rx(in_, p).egress.at(0).port];
    }
  }
  ASSERT_EQ(perPort.size(), 4);
  for (const auto& [port, count] : perPort) {
    EXPECT_NEAR(count, 2500, 2500 * 0.25) << "port " << port;
  }
}

TEST_F(FakeSaiPipelineTest, WeightedEcmpHonorsWeights) {
  setupRouted();
  auto nhg = fs_->nextHopGroupManager.create(SAI_NEXT_HOP_GROUP_TYPE_ECMP);
  std::array<sai_object_id_t, 2> ports{};
  for (int i = 0; i < 2; ++i) {
    ports[i] = addPort();
    auto rif = addPortRif(ports[i]);
    auto ip = fmt::format("10.1.{}.2", i);
    addNeighbor(rif, ip);
    fs_->nextHopGroupManager.createMember(
        nhg, nhg, addNextHop(rif, ip), std::optional<sai_uint32_t>(i ? 3 : 1));
  }
  fs_->markForwardingDbDirty();
  addRoute("10.9.0.0/16", nhg);
  int heavy = 0;
  constexpr int kFlows = 2000;
  for (uint16_t sport = 0; sport < kFlows; ++sport) {
    Pkt p;
    p.dstIp = folly::IPAddress("10.9.0.1");
    p.srcPort = sport;
    heavy += rx(in_, p).egress.at(0).port == ports[1];
  }
  EXPECT_GT(heavy, kFlows * 0.65);
  EXPECT_LT(heavy, kFlows * 0.85);
}

TEST_F(FakeSaiPipelineTest, NeighborEncapIndexAndRemoteNeighbor) {
  in_ = addPort();
  out_ = addPort();
  inRif_ = addPortRif(in_);
  outRif_ = addPortRif(out_);
  folly::MacAddress encapMac("00:00:00:00:e0:01");
  addNeighbor(outRif_, "10.0.2.2", encapMac, 7);
  addRoute("10.0.2.0/24", addNextHop(outRif_, "10.0.2.2"));
  auto result = rx(in_, Pkt{});
  ASSERT_EQ(result.egress.size(), 1);
  EXPECT_EQ(parsePacket(*result.egress[0].packet).dstMac, encapMac);

  addNeighbor(outRif_, "10.0.3.2", kNbrMac, 0, false /* isLocal */);
  addRoute("10.0.3.0/24", addNextHop(outRif_, "10.0.3.2"));
  Pkt remote;
  remote.dstIp = folly::IPAddress("10.0.3.1");
  EXPECT_TRUE(rx(in_, remote).egress.empty());
}

// --- ERIF check ---

TEST_F(FakeSaiPipelineTest, TtlErrorTrapsOrDrops) {
  setupRouted();
  Pkt p;
  p.ttl = 1;
  auto result = rx(in_, p);
  EXPECT_TRUE(result.egress.empty());
  EXPECT_TRUE(result.punts.empty());

  auto ttlTrap = addTrap(SAI_HOSTIF_TRAP_TYPE_TTL_ERROR);
  result = rx(in_, p);
  ASSERT_EQ(result.punts.size(), 1);
  EXPECT_EQ(result.punts[0].trapId, ttlTrap);
}

TEST_F(FakeSaiPipelineTest, DisableTtlDecrementForwardsTtlOne) {
  setupRouted();
  addRoute("10.0.6.0/24", addNextHop(outRif_, "10.0.2.2", true));
  Pkt p;
  p.ttl = 1;
  p.dstIp = folly::IPAddress("10.0.6.1");
  auto result = rx(in_, p);
  ASSERT_EQ(result.egress.size(), 1);
  EXPECT_EQ(parsePacket(*result.egress[0].packet).ttl, 1);
}

TEST_F(FakeSaiPipelineTest, MtuErrorTraps) {
  setupRouted();
  fs_->routeInterfaceManager.get(outRif_).mtu = 100;
  auto mtuTrap = addTrap(SAI_HOSTIF_TRAP_TYPE_L3_MTU_ERROR);
  Pkt p;
  p.payload = 200;
  auto result = rx(in_, p);
  EXPECT_TRUE(result.egress.empty());
  ASSERT_EQ(result.punts.size(), 1);
  EXPECT_EQ(result.punts[0].trapId, mtuTrap);
}

// --- ACLs ---

TEST_F(FakeSaiPipelineTest, IngressAclDropCountsAndPriority) {
  setupRouted();
  auto table = addAclTable();
  auto counter = fs_->aclCounterManager.create(table);
  auto& permit = addAclEntry(table, 200);
  permit.fieldL4DstPortEnable = true;
  permit.fieldL4DstPortData = 443;
  permit.fieldL4DstPortMask = 0xFFFF;
  permit.actionPacketActionEnable = true;
  permit.actionPacketActionData = SAI_PACKET_ACTION_FORWARD;
  auto& deny = addAclEntry(table, 100);
  deny.fieldDstIpV4Enable = true;
  deny.fieldDstIpV4Data = folly::IPAddressV4("10.0.2.0");
  deny.fieldDstIpV4Mask = folly::IPAddressV4("255.255.255.0");
  deny.actionPacketActionEnable = true;
  deny.actionPacketActionData = SAI_PACKET_ACTION_DROP;
  deny.actionCounterEnable = true;
  deny.actionCounterData = counter;

  auto frameLen = Pkt{}.build()->computeChainDataLength();
  EXPECT_TRUE(rx(in_, Pkt{}).egress.empty());
  EXPECT_EQ(stat(counter, SAI_ACL_COUNTER_ATTR_PACKETS), 1);
  EXPECT_EQ(stat(counter, SAI_ACL_COUNTER_ATTR_BYTES), frameLen + 4);
  Pkt https;
  https.dstPort = 443;
  EXPECT_EQ(rx(in_, https).egress.size(), 1);
}

TEST_F(FakeSaiPipelineTest, AclMatchesEtherType) {
  setupRouted();
  auto table = addAclTable();
  auto& deny = addAclEntry(table, 100);
  deny.fieldEtherTypeEnable = true;
  deny.fieldEtherTypeData = 0x86DD;
  deny.fieldEtherTypeMask = 0xFFFF;
  deny.actionPacketActionEnable = true;
  deny.actionPacketActionData = SAI_PACKET_ACTION_DROP;

  EXPECT_EQ(rx(in_, Pkt{}).egress.size(), 1);
  Pkt v6;
  v6.etherType = 0x86DD;
  v6.srcIp = folly::IPAddress("2001:db8::1");
  v6.dstIp = folly::IPAddress("2001:db8:2::1");
  EXPECT_TRUE(rx(in_, v6).egress.empty());
}

TEST_F(FakeSaiPipelineTest, AclIpProtocolMatchesIPv6NextHeader) {
  setupRouted();
  addNeighbor(outRif_, "2001:db8::2");
  addRoute("2001:db8:1::/64", addNextHop(outRif_, "2001:db8::2"));
  auto table = addAclTable();
  auto& deny = addAclEntry(table, 100);
  deny.fieldIpProtocolEnable = true;
  deny.fieldIpProtocolData = 6;
  deny.fieldIpProtocolMask = 0xFF;
  deny.actionPacketActionEnable = true;
  deny.actionPacketActionData = SAI_PACKET_ACTION_DROP;

  Pkt v6;
  v6.etherType = 0x86DD;
  v6.srcIp = folly::IPAddress("2001:db8::9");
  v6.dstIp = folly::IPAddress("2001:db8:1::1");
  EXPECT_EQ(rx(in_, v6).egress.size(), 1);
  v6.proto = 6;
  EXPECT_TRUE(rx(in_, v6).egress.empty());
}

TEST_F(FakeSaiPipelineTest, AclTrapUsesUserTrapAndCopyForwards) {
  setupRouted();
  auto table = addAclTable();
  auto userTrap = fs_->hostIfUserDefinedTrapManager.create(
      SAI_HOSTIF_USER_DEFINED_TRAP_TYPE_ACL, 1u, sai_object_id_t{0});
  auto& trap = addAclEntry(table, 100);
  trap.fieldIpProtocolEnable = true;
  trap.fieldIpProtocolData = 6;
  trap.fieldIpProtocolMask = 0xFF;
  trap.actionPacketActionEnable = true;
  trap.actionPacketActionData = SAI_PACKET_ACTION_TRAP;
  trap.actionSetUserTrapEnable = true;
  trap.actionSetUserTrapData = userTrap;
  auto& copy = addAclEntry(table, 50);
  copy.fieldIpProtocolEnable = true;
  copy.fieldIpProtocolData = 17;
  copy.fieldIpProtocolMask = 0xFF;
  copy.actionPacketActionEnable = true;
  copy.actionPacketActionData = SAI_PACKET_ACTION_COPY;

  Pkt tcp;
  tcp.proto = 6;
  auto result = rx(in_, tcp);
  EXPECT_TRUE(result.egress.empty());
  ASSERT_EQ(result.punts.size(), 1);
  EXPECT_EQ(result.punts[0].trapId, userTrap);

  result = rx(in_, Pkt{});
  EXPECT_EQ(result.egress.size(), 1);
  EXPECT_EQ(result.punts.size(), 1);
}

TEST_F(FakeSaiPipelineTest, AclSetDscpAndTcSelectQueue) {
  setupRouted();
  auto table = addAclTable();
  auto& entry = addAclEntry(table, 100);
  entry.fieldIpTypeEnable = true;
  entry.fieldIpTypeData = SAI_ACL_IP_TYPE_IPV4ANY;
  entry.actionSetDSCPEnable = true;
  entry.actionSetDSCPData = 46;
  entry.actionSetTCEnable = true;
  entry.actionSetTCData = 5;
  auto qosMap = fs_->qosMapManager.create(
      SAI_QOS_MAP_TYPE_TC_TO_QUEUE, std::vector<sai_qos_map_t>{});
  sai_qos_map_t m{};
  m.key.tc = 5;
  m.value.queue_index = 7;
  fs_->qosMapManager.get(qosMap).mapToValueList.push_back(m);
  fs_->portManager.get(out_).qosTcToQueueMap = qosMap;
  fs_->markForwardingDbDirty();

  auto result = rx(in_, Pkt{});
  ASSERT_EQ(result.egress.size(), 1);
  auto meta = parsePacket(*result.egress[0].packet);
  EXPECT_EQ(meta.dscp, 46);
  EXPECT_TRUE(ipv4ChecksumValid(*result.egress[0].packet, meta.l3Offset));
  EXPECT_EQ(queueStat(out_, 7, SAI_QUEUE_STAT_PACKETS), 1);
}

TEST_F(FakeSaiPipelineTest, AclTableGroupAndRouteUserMeta) {
  setupRouted();
  addRoute("10.0.8.0/24", nh_, SAI_PACKET_ACTION_FORWARD, kVr, 42);
  auto table = addAclTable();
  auto group = fs_->aclTableGroupManager.create(
      SAI_ACL_STAGE_INGRESS,
      std::vector<sai_int32_t>{SAI_ACL_BIND_POINT_TYPE_SWITCH},
      SAI_ACL_TABLE_GROUP_TYPE_PARALLEL);
  fs_->aclTableGroupManager.createMember(group, group, table, 1u);
  fs_->switchManager.get(kSwitchId).setIngressAcl(group);
  auto& entry = addAclEntry(table, 100);
  entry.fieldRouteDstUserMetaEnable = true;
  entry.fieldRouteDstUserMetaData = 42;
  entry.fieldRouteDstUserMetaMask = 0xFF;
  entry.actionPacketActionEnable = true;
  entry.actionPacketActionData = SAI_PACKET_ACTION_DROP;

  Pkt p;
  p.dstIp = folly::IPAddress("10.0.8.1");
  EXPECT_TRUE(rx(in_, p).egress.empty());
  EXPECT_EQ(rx(in_, Pkt{}).egress.size(), 1);
}

TEST_F(FakeSaiPipelineTest, EgressAclMatchesOutPort) {
  setupRouted();
  auto table = addAclTable(SAI_ACL_STAGE_EGRESS);
  auto& entry = addAclEntry(table, 100);
  entry.fieldOutPortEnable = true;
  entry.fieldOutPortData = out_;
  entry.actionPacketActionEnable = true;
  entry.actionPacketActionData = SAI_PACKET_ACTION_DROP;
  EXPECT_TRUE(rx(in_, Pkt{}).egress.empty());
  EXPECT_EQ(stat(out_, SAI_PORT_STAT_IF_OUT_DISCARDS), 1);
}

// --- Egress LAG ---

TEST_F(FakeSaiPipelineTest, EgressLagUsesEnabledMembers) {
  in_ = addPort();
  addPortRif(in_);
  auto lag = fs_->lagManager.create();
  auto m1 = addPort();
  auto m2 = addPort();
  fs_->lagManager.createMember(lag, lag, m1, false);
  fs_->lagManager.createMember(lag, lag, m2, true /* egress disabled */);
  auto lagRif = addPortRif(lag);
  addNeighbor(lagRif, "10.0.2.2");
  addRoute("10.0.2.0/24", addNextHop(lagRif, "10.0.2.2"));
  for (uint16_t sport = 0; sport < 50; ++sport) {
    Pkt p;
    p.srcPort = sport;
    EXPECT_EQ(rx(in_, p).egress.at(0).port, m1);
  }
}

// --- Control plane traps ---

TEST_F(FakeSaiBridgeTest, ArpRequestCopiedAndFlooded) {
  auto arpTrap =
      addTrap(SAI_HOSTIF_TRAP_TYPE_ARP_REQUEST, SAI_PACKET_ACTION_COPY);
  Pkt arp;
  arp.dstMac = folly::MacAddress::BROADCAST;
  arp.etherType = 0x0806;
  arp.arpOp = 1;
  auto result = rx(ports_[0], arp);
  ASSERT_EQ(result.punts.size(), 1);
  EXPECT_EQ(result.punts[0].trapId, arpTrap);
  EXPECT_EQ(result.egress.size(), 2);
  EXPECT_EQ(stat(ports_[0], SAI_PORT_STAT_IF_IN_BROADCAST_PKTS), 1);
}

TEST_F(FakeSaiBridgeTest, LacpTrappedNotForwarded) {
  auto lacpTrap = addTrap(SAI_HOSTIF_TRAP_TYPE_LACP);
  Pkt lacp;
  lacp.dstMac = folly::MacAddress("01:80:c2:00:00:02");
  lacp.etherType = 0x8809;
  auto result = rx(ports_[0], lacp);
  ASSERT_EQ(result.punts.size(), 1);
  EXPECT_EQ(result.punts[0].trapId, lacpTrap);
  EXPECT_TRUE(result.egress.empty());
}

TEST_F(FakeSaiPipelineTest, NdpPuntedOnce) {
  setupRouted();
  auto ndp = addTrap(
      SAI_HOSTIF_TRAP_TYPE_IPV6_NEIGHBOR_DISCOVERY, SAI_PACKET_ACTION_COPY);
  addTrap(SAI_HOSTIF_TRAP_TYPE_IP2ME);
  addRoute("2001:db8::1/128", fs_->getCpuPort());
  Pkt ns;
  ns.etherType = 0x86DD;
  ns.srcIp = folly::IPAddress("2001:db8::2");
  ns.dstIp = folly::IPAddress("2001:db8::1");
  ns.proto = 58;
  ns.icmpType = 135;
  ns.ttl = 255;
  auto result = rx(in_, ns);
  ASSERT_EQ(result.punts.size(), 1);
  EXPECT_EQ(result.punts[0].trapId, ndp);
}

// --- Loopback, bypass and CPU injection ---

TEST_F(FakeSaiPipelineTest, InternalLoopbackReinjects) {
  setupRouted();
  auto ip2me = addTrap(SAI_HOSTIF_TRAP_TYPE_IP2ME);
  addRoute("10.0.0.1/32", fs_->getCpuPort());
  fs_->portManager.get(out_).internalLoopbackMode =
      SAI_PORT_INTERNAL_LOOPBACK_MODE_MAC;
  fs_->markForwardingDbDirty();
  Pkt p;
  p.dstMac = folly::MacAddress("02:00:00:00:00:02");
  p.dstIp = folly::IPAddress("10.0.0.1");
  auto result = pipeline().sendBypass(out_, p.build());
  ASSERT_EQ(result.punts.size(), 1);
  EXPECT_EQ(result.punts[0].trapId, ip2me);
  EXPECT_EQ(result.punts[0].ingressPort, out_);
}

TEST_F(FakeSaiPipelineTest, LoopbackDepthIsBounded) {
  auto port = addPort();
  auto vlan = addVlan(10);
  setPvid(port, 10);
  addVlanMember(vlan, addBridgePort(port), false);
  auto peer = addPort();
  setPvid(peer, 10);
  addVlanMember(vlan, addBridgePort(peer), false);
  for (auto p : {port, peer}) {
    fs_->portManager.get(p).internalLoopbackMode =
        SAI_PORT_INTERNAL_LOOPBACK_MODE_MAC;
  }
  fs_->markForwardingDbDirty();
  Pkt bcast;
  bcast.dstMac = folly::MacAddress::BROADCAST;
  auto result = rx(port, bcast);
  ASSERT_FALSE(result.drops.empty());
  EXPECT_EQ(result.drops.back(), "loopback depth exceeded");
}

TEST_F(FakeSaiPipelineTest, RoutedLoopRunsUntilTtlExpires) {
  in_ = addPort();
  out_ = addPort();
  inRif_ = addPortRif(in_);
  auto outRifMac = folly::MacAddress("02:00:00:00:00:02");
  outRif_ = addPortRif(out_, kVr, outRifMac);
  // The neighbor MAC is our own, so each looped copy is routed again
  addNeighbor(outRif_, "10.0.2.2", outRifMac);
  addRoute("10.0.2.0/24", addNextHop(outRif_, "10.0.2.2"));
  fs_->portManager.get(out_).internalLoopbackMode =
      SAI_PORT_INTERNAL_LOOPBACK_MODE_MAC;
  fs_->markForwardingDbDirty();

  Pkt p;
  p.ttl = 255;
  auto result = rx(in_, p);
  EXPECT_EQ(stat(out_, SAI_PORT_STAT_IF_OUT_UCAST_PKTS), 254);
  ASSERT_FALSE(result.drops.empty());
  EXPECT_EQ(result.drops.back(), "TTL expired");
}

TEST_F(FakeSaiPipelineTest, BypassToLagPicksMember) {
  auto lag = fs_->lagManager.create();
  auto m1 = addPort();
  fs_->lagManager.createMember(lag, lag, m1, false);
  fs_->markForwardingDbDirty();
  auto result = pipeline().sendBypass(lag, Pkt{}.build());
  ASSERT_EQ(result.egress.size(), 1);
  EXPECT_EQ(result.egress[0].port, m1);
}

TEST_F(FakeSaiPipelineTest, CpuInjectedPacketIsRouted) {
  setupRouted();
  auto result = pipeline().injectFromCpu(Pkt{}.build());
  ASSERT_EQ(result.egress.size(), 1);
  EXPECT_EQ(result.egress[0].port, out_);
}

// --- Lazy ForwardingDb rebuild ---

TEST_F(FakeSaiPipelineTest, RebuildsOnlyAfterChanges) {
  setupRouted();
  const auto* before = &pipeline().forwardingDb();
  EXPECT_EQ(before, &pipeline().forwardingDb());
  Pkt p;
  p.dstIp = folly::IPAddress("10.0.9.1");
  EXPECT_TRUE(rx(in_, p).egress.empty());
  addRoute("10.0.9.0/24", nh_);
  EXPECT_EQ(rx(in_, p).egress.size(), 1);
}

// --- SAI API integration ---

namespace {
struct RxCapture {
  std::mutex mutex;
  std::condition_variable cv;
  std::vector<std::pair<sai_object_id_t, sai_object_id_t>> punts;
  std::vector<std::pair<folly::MacAddress, sai_object_id_t>> learned;
  std::vector<std::pair<sai_object_id_t, int32_t>> linkEvents;
};
// NOLINTNEXTLINE(facebook-avoid-non-const-global-variables)
RxCapture* gCapture = nullptr;

void onPortStateChange(
    uint32_t count,
    const sai_port_oper_status_notification_t* data) {
  std::lock_guard<std::mutex> g(gCapture->mutex);
  for (uint32_t i = 0; i < count; ++i) {
    gCapture->linkEvents.emplace_back(data[i].port_id, data[i].port_state);
  }
  gCapture->cv.notify_all();
}

void onPacketRx(
    sai_object_id_t /* switch_id */,
    sai_size_t /* buffer_size */,
    const void* /* buffer */,
    uint32_t attr_count,
    const sai_attribute_t* attr_list) {
  sai_object_id_t trap = SAI_NULL_OBJECT_ID;
  sai_object_id_t port = SAI_NULL_OBJECT_ID;
  for (uint32_t i = 0; i < attr_count; ++i) {
    if (attr_list[i].id == SAI_HOSTIF_PACKET_ATTR_HOSTIF_TRAP_ID) {
      trap = attr_list[i].value.oid;
    } else if (attr_list[i].id == SAI_HOSTIF_PACKET_ATTR_INGRESS_PORT) {
      port = attr_list[i].value.oid;
    }
  }
  std::lock_guard<std::mutex> g(gCapture->mutex);
  gCapture->punts.emplace_back(trap, port);
  gCapture->cv.notify_all();
}

void onFdbEvent(uint32_t count, const sai_fdb_event_notification_data_t* data) {
  std::lock_guard<std::mutex> g(gCapture->mutex);
  for (uint32_t i = 0; i < count; ++i) {
    sai_object_id_t bp = SAI_NULL_OBJECT_ID;
    for (uint32_t a = 0; a < data[i].attr_count; ++a) {
      if (data[i].attr[a].id == SAI_FDB_ENTRY_ATTR_BRIDGE_PORT_ID) {
        bp = data[i].attr[a].value.oid;
      }
    }
    gCapture->learned.emplace_back(
        folly::MacAddress::fromBinary(
            folly::ByteRange(data[i].fdb_entry.mac_address, 6)),
        bp);
  }
  gCapture->cv.notify_all();
}

template <typename Pred>
bool waitFor(RxCapture& capture, Pred pred) {
  std::unique_lock<std::mutex> lock(capture.mutex);
  return capture.cv.wait_for(lock, std::chrono::seconds(5), pred);
}
} // namespace

class FakeSaiApiIntegrationTest : public FakeSaiPipelineTest {
 protected:
  void SetUp() override {
    FakeSaiPipelineTest::SetUp();
    gCapture = &capture_;
    sai_api_query(SAI_API_SWITCH, reinterpret_cast<void**>(&switchApi_));
    sai_attribute_t attr;
    attr.id = SAI_SWITCH_ATTR_PACKET_EVENT_NOTIFY;
    attr.value.ptr = reinterpret_cast<void*>(&onPacketRx);
    switchApi_->set_switch_attribute(kSwitchId, &attr);
    attr.id = SAI_SWITCH_ATTR_FDB_EVENT_NOTIFY;
    attr.value.ptr = reinterpret_cast<void*>(&onFdbEvent);
    switchApi_->set_switch_attribute(kSwitchId, &attr);
    attr.id = SAI_SWITCH_ATTR_PORT_STATE_CHANGE_NOTIFY;
    attr.value.ptr = reinterpret_cast<void*>(&onPortStateChange);
    switchApi_->set_switch_attribute(kSwitchId, &attr);
  }

  void TearDown() override {
    FakeSaiPipelineTest::TearDown();
    gCapture = nullptr;
  }

  sai_switch_api_t* switchApi_{nullptr};
  RxCapture capture_;
};

TEST_F(FakeSaiApiIntegrationTest, RouteProgrammedViaSaiIsForwarded) {
  setupRouted();
  sai_route_api_t* routeApi = nullptr;
  sai_api_query(SAI_API_ROUTE, reinterpret_cast<void**>(&routeApi));
  sai_route_entry_t entry{};
  entry.switch_id = kSwitchId;
  entry.vr_id = kVr;
  entry.destination.addr_family = SAI_IP_ADDR_FAMILY_IPV4;
  entry.destination.addr.ip4 = folly::IPAddressV4("10.0.9.0").toLong();
  entry.destination.mask.ip4 = folly::IPAddressV4("255.255.255.0").toLong();
  std::array<sai_attribute_t, 2> attrs{};
  attrs[0].id = SAI_ROUTE_ENTRY_ATTR_PACKET_ACTION;
  attrs[0].value.s32 = SAI_PACKET_ACTION_FORWARD;
  attrs[1].id = SAI_ROUTE_ENTRY_ATTR_NEXT_HOP_ID;
  attrs[1].value.oid = nh_;
  ASSERT_EQ(
      routeApi->create_route_entry(&entry, attrs.size(), attrs.data()),
      SAI_STATUS_SUCCESS);
  Pkt p;
  p.dstIp = folly::IPAddress("10.0.9.1");
  EXPECT_EQ(rx(in_, p).egress.size(), 1);
}

TEST_F(FakeSaiApiIntegrationTest, HostifTxPuntsViaCallback) {
  setupRouted();
  auto ip2me = addTrap(SAI_HOSTIF_TRAP_TYPE_IP2ME);
  addRoute("10.0.0.1/32", fs_->getCpuPort());
  fs_->portManager.get(out_).internalLoopbackMode =
      SAI_PORT_INTERNAL_LOOPBACK_MODE_MAC;
  fs_->markForwardingDbDirty();

  sai_hostif_api_t* hostifApi = nullptr;
  sai_api_query(SAI_API_HOSTIF, reinterpret_cast<void**>(&hostifApi));
  Pkt p;
  p.dstMac = folly::MacAddress("02:00:00:00:00:02");
  p.dstIp = folly::IPAddress("10.0.0.1");
  auto buf = p.build();
  std::array<sai_attribute_t, 2> attrs{};
  attrs[0].id = SAI_HOSTIF_PACKET_ATTR_HOSTIF_TX_TYPE;
  attrs[0].value.s32 = SAI_HOSTIF_TX_TYPE_PIPELINE_BYPASS;
  attrs[1].id = SAI_HOSTIF_PACKET_ATTR_EGRESS_PORT_OR_LAG;
  attrs[1].value.oid = out_;
  ASSERT_EQ(
      hostifApi->send_hostif_packet(
          kSwitchId, buf->length(), buf->data(), attrs.size(), attrs.data()),
      SAI_STATUS_SUCCESS);
  ASSERT_TRUE(waitFor(capture_, [&] { return !capture_.punts.empty(); }));
  EXPECT_EQ(capture_.punts[0].first, ip2me);
  EXPECT_EQ(capture_.punts[0].second, out_);
}

TEST_F(FakeSaiApiIntegrationTest, PortStatsReadAndClear) {
  setupRouted();
  rx(in_, Pkt{});
  sai_port_api_t* portApi = nullptr;
  sai_api_query(SAI_API_PORT, reinterpret_cast<void**>(&portApi));
  std::array<sai_stat_id_t, 2> ids{
      SAI_PORT_STAT_IF_OUT_UCAST_PKTS, SAI_PORT_STAT_IF_OUT_OCTETS};
  std::array<uint64_t, 2> values{};
  portApi->get_port_stats_ext(
      out_,
      ids.size(),
      ids.data(),
      SAI_STATS_MODE_READ_AND_CLEAR,
      values.data());
  EXPECT_EQ(values[0], 1);
  // Octet counters include the 4 byte FCS
  EXPECT_EQ(values[1], Pkt{}.build()->computeChainDataLength() + 4);
  portApi->get_port_stats(out_, ids.size(), ids.data(), values.data());
  EXPECT_EQ(values[0], 0);
}

TEST_F(FakeSaiApiIntegrationTest, EtherStatsCountUnicast) {
  setupRouted();
  rx(in_, Pkt{});
  sai_port_api_t* portApi = nullptr;
  sai_api_query(SAI_API_PORT, reinterpret_cast<void**>(&portApi));
  auto read = [&](sai_object_id_t port, sai_stat_id_t id) {
    uint64_t value = 0;
    portApi->get_port_stats(port, 1, &id, &value);
    return value;
  };
  EXPECT_EQ(read(in_, SAI_PORT_STAT_ETHER_STATS_RX_NO_ERRORS), 1);
  EXPECT_EQ(read(out_, SAI_PORT_STAT_ETHER_STATS_TX_NO_ERRORS), 1);
}

TEST_F(FakeSaiApiIntegrationTest, LinkFollowsLoopbackMode) {
  auto port = addPort();
  sai_port_api_t* portApi = nullptr;
  sai_api_query(SAI_API_PORT, reinterpret_cast<void**>(&portApi));
  auto operStatus = [&] {
    sai_attribute_t attr;
    attr.id = SAI_PORT_ATTR_OPER_STATUS;
    portApi->get_port_attribute(port, 1, &attr);
    return attr.value.s32;
  };
  auto setLoopback = [&](sai_port_loopback_mode_t mode) {
    sai_attribute_t attr;
    attr.id = SAI_PORT_ATTR_LOOPBACK_MODE;
    attr.value.s32 = mode;
    portApi->set_port_attribute(port, &attr);
  };
  EXPECT_EQ(operStatus(), SAI_PORT_OPER_STATUS_DOWN);

  setLoopback(SAI_PORT_LOOPBACK_MODE_PHY);
  EXPECT_EQ(operStatus(), SAI_PORT_OPER_STATUS_UP);
  setLoopback(SAI_PORT_LOOPBACK_MODE_NONE);
  EXPECT_EQ(operStatus(), SAI_PORT_OPER_STATUS_DOWN);

  const std::vector<std::pair<sai_object_id_t, int32_t>> expected{
      {port, SAI_PORT_OPER_STATUS_UP}, {port, SAI_PORT_OPER_STATUS_DOWN}};
  ASSERT_TRUE(
      waitFor(capture_, [&] { return capture_.linkEvents.size() == 2; }));
  EXPECT_EQ(capture_.linkEvents, expected);
}

TEST_F(FakeSaiApiIntegrationTest, NullRouteDropCountsOnDebugCounter) {
  setupRouted();
  FakeRouteEntry key{
      kSwitchId, kVr, folly::IPAddress::createNetwork("10.0.2.0/24")};
  fs_->routeManager.get(key).packetAction = SAI_PACKET_ACTION_DROP;
  sai_debug_counter_api_t* debugCounterApi = nullptr;
  sai_api_query(
      SAI_API_DEBUG_COUNTER, reinterpret_cast<void**>(&debugCounterApi));
  int32_t reason = SAI_IN_DROP_REASON_FDB_AND_BLACKHOLE_DISCARDS;
  std::array<sai_attribute_t, 2> attrs{};
  attrs[0].id = SAI_DEBUG_COUNTER_ATTR_TYPE;
  attrs[0].value.s32 = SAI_DEBUG_COUNTER_TYPE_PORT_IN_DROP_REASONS;
  attrs[1].id = SAI_DEBUG_COUNTER_ATTR_IN_DROP_REASON_LIST;
  attrs[1].value.s32list.count = 1;
  attrs[1].value.s32list.list = &reason;
  sai_object_id_t counter{};
  ASSERT_EQ(
      debugCounterApi->create_debug_counter(
          &counter, kSwitchId, attrs.size(), attrs.data()),
      SAI_STATUS_SUCCESS);
  sai_attribute_t index{};
  index.id = SAI_DEBUG_COUNTER_ATTR_INDEX;
  debugCounterApi->get_debug_counter_attribute(counter, 1, &index);

  EXPECT_TRUE(rx(in_, Pkt{}).egress.empty());
  EXPECT_EQ(
      stat(in_, SAI_PORT_STAT_IN_DROP_REASON_RANGE_BASE + index.value.u32), 1);
  EXPECT_EQ(
      stat(
          kSwitchId,
          SAI_SWITCH_STAT_IN_DROP_REASON_RANGE_BASE + index.value.u32),
      1);
}

TEST_F(FakeSaiApiIntegrationTest, FdbLearnDeliveredViaCallback) {
  auto vlan = addVlan(10);
  auto port = addPort();
  setPvid(port, 10);
  auto bp = addBridgePort(port, SAI_BRIDGE_PORT_FDB_LEARNING_MODE_HW);
  addVlanMember(vlan, bp, false);
  auto peer = addPort();
  setPvid(peer, 10);
  addVlanMember(vlan, addBridgePort(peer), false);

  fs_->portManager.get(port).internalLoopbackMode =
      SAI_PORT_INTERNAL_LOOPBACK_MODE_MAC;
  fs_->markForwardingDbDirty();
  sai_hostif_api_t* hostifApi = nullptr;
  sai_api_query(SAI_API_HOSTIF, reinterpret_cast<void**>(&hostifApi));
  Pkt p;
  p.dstMac = folly::MacAddress::BROADCAST;
  auto buf = p.build();
  std::array<sai_attribute_t, 2> attrs{};
  attrs[0].id = SAI_HOSTIF_PACKET_ATTR_HOSTIF_TX_TYPE;
  attrs[0].value.s32 = SAI_HOSTIF_TX_TYPE_PIPELINE_BYPASS;
  attrs[1].id = SAI_HOSTIF_PACKET_ATTR_EGRESS_PORT_OR_LAG;
  attrs[1].value.oid = port;
  ASSERT_EQ(
      hostifApi->send_hostif_packet(
          kSwitchId, buf->length(), buf->data(), attrs.size(), attrs.data()),
      SAI_STATUS_SUCCESS);
  ASSERT_TRUE(waitFor(capture_, [&] { return !capture_.learned.empty(); }));
  EXPECT_EQ(capture_.learned[0].first, kHostMac);
  EXPECT_EQ(capture_.learned[0].second, bp);
}

// --- Mirroring and sFlow ---

namespace {

const folly::MacAddress kMirrorSrcMac{"02:00:00:00:00:aa"};
const folly::MacAddress kMirrorDstMac{"00:00:00:00:00:bb"};
constexpr uint8_t kMirrorTos = 0x80;
constexpr uint8_t kMirrorTtl = 255;
constexpr sai_uint16_t kGreProtocol = 0x88BE;
constexpr sai_uint16_t kSflowSrcPort = 6545;
constexpr sai_uint16_t kSflowDstPort = 6343;

std::vector<uint8_t> bytesOf(const folly::IOBuf& buf) {
  auto copy = buf.clone();
  copy->coalesce();
  return {copy->data(), copy->data() + copy->length()};
}

std::vector<const EgressPacket*> egressOn(
    const PipelineResult& result,
    sai_object_id_t port) {
  std::vector<const EgressPacket*> out;
  for (const auto& e : result.egress) {
    if (e.port == port) {
      out.push_back(&e);
    }
  }
  return out;
}

bool udpChecksumValid(const std::vector<uint8_t>& b, size_t l3Offset, bool v6) {
  size_t udpOffset = l3Offset + (v6 ? 40 : 20);
  size_t udpLen = b.size() - udpOffset;
  auto sum = static_cast<uint32_t>(17 + udpLen);
  auto add = [&](size_t offset, size_t len) {
    for (size_t i = 0; i < len; i += 2) {
      sum += (b[offset + i] << 8) | (i + 1 < len ? b[offset + i + 1] : 0);
    }
  };
  add(l3Offset + (v6 ? 8 : 12), v6 ? 32 : 8);
  add(udpOffset, udpLen);
  while (sum >> 16) {
    sum = (sum & 0xFFFF) + (sum >> 16);
  }
  return sum == 0xFFFF;
}

} // namespace

class FakeSaiMirrorTest : public FakeSaiPipelineTest {
 protected:
  void SetUp() override {
    FakeSaiPipelineTest::SetUp();
    setupRouted();
    monitor_ = addPort();
  }

  sai_object_id_t addSpan() {
    auto session =
        fs_->mirrorManager.create(SAI_MIRROR_SESSION_TYPE_LOCAL, monitor_);
    fs_->markForwardingDbDirty();
    return session;
  }

  sai_object_id_t addErspan(
      sai_uint16_t truncateSize = 0,
      sai_uint32_t sampleRate = 0) {
    folly::IPAddress src("10.9.0.1");
    folly::IPAddress dst("10.9.0.2");
    auto session = fs_->mirrorManager.create(
        SAI_MIRROR_SESSION_TYPE_ENHANCED_REMOTE,
        monitor_,
        SAI_ERSPAN_ENCAPSULATION_TYPE_MIRROR_L3_GRE_TUNNEL,
        kMirrorTos,
        src,
        dst,
        kMirrorSrcMac,
        kMirrorDstMac,
        uint8_t{4},
        kGreProtocol,
        kMirrorTtl,
        truncateSize,
        sampleRate);
    fs_->markForwardingDbDirty();
    return session;
  }

  sai_object_id_t addSflowMirror() {
    folly::IPAddress src("2401:db00::1");
    folly::IPAddress dst("2401:db00::2");
    auto session = fs_->mirrorManager.create(
        SAI_MIRROR_SESSION_TYPE_SFLOW,
        monitor_,
        sai_uint16_t{kMirrorTos},
        src,
        dst,
        kMirrorSrcMac,
        kMirrorDstMac,
        sai_uint8_t{6},
        kSflowSrcPort,
        kSflowDstPort,
        kMirrorTtl,
        sai_uint16_t{0},
        sai_uint32_t{0});
    fs_->markForwardingDbDirty();
    return session;
  }

  sai_object_id_t addSamplePacket(
      sai_uint32_t rate,
      sai_samplepacket_type_t type) {
    auto sp = fs_->samplePacketManager.create(
        rate, type, SAI_SAMPLEPACKET_MODE_EXCLUSIVE);
    fs_->markForwardingDbDirty();
    return sp;
  }

  FakePort& port(sai_object_id_t id) {
    fs_->markForwardingDbDirty();
    return fs_->portManager.get(id);
  }

  sai_object_id_t monitor_{};
};

TEST_F(FakeSaiMirrorTest, IngressSpanCopiesPacketAsReceived) {
  port(in_).ingressMirrorList = {addSpan()};
  auto result = rx(in_, Pkt{});
  ASSERT_EQ(egressOn(result, out_).size(), 1);
  auto copies = egressOn(result, monitor_);
  ASSERT_EQ(copies.size(), 1);
  EXPECT_EQ(bytesOf(*copies[0]->packet), bytesOf(*Pkt{}.build()));
  EXPECT_EQ(stat(monitor_, SAI_PORT_STAT_IF_OUT_UCAST_PKTS), 1);
}

TEST_F(FakeSaiMirrorTest, EgressSpanCopiesRewrittenPacket) {
  port(out_).egressMirrorList = {addSpan()};
  auto result = rx(in_, Pkt{});
  auto forwarded = egressOn(result, out_);
  auto copies = egressOn(result, monitor_);
  ASSERT_EQ(forwarded.size(), 1);
  ASSERT_EQ(copies.size(), 1);
  EXPECT_EQ(bytesOf(*copies[0]->packet), bytesOf(*forwarded[0]->packet));
  EXPECT_EQ(parsePacket(*copies[0]->packet).ttl, 63);
}

TEST_F(FakeSaiMirrorTest, ErspanEncapsulatesInGre) {
  port(in_).ingressMirrorList = {addErspan()};
  auto original = bytesOf(*Pkt{}.build());
  auto result = rx(in_, Pkt{});
  auto copies = egressOn(result, monitor_);
  ASSERT_EQ(copies.size(), 1);
  auto meta = parsePacket(*copies[0]->packet);
  EXPECT_EQ(meta.dstMac, kMirrorDstMac);
  EXPECT_EQ(meta.srcMac, kMirrorSrcMac);
  EXPECT_TRUE(meta.isIPv4);
  EXPECT_EQ(meta.srcIP, folly::IPAddress("10.9.0.1"));
  EXPECT_EQ(meta.dstIP, folly::IPAddress("10.9.0.2"));
  EXPECT_EQ(meta.ipProto, 47);
  EXPECT_EQ(meta.ttl, kMirrorTtl);
  EXPECT_EQ(meta.dscp, kMirrorTos >> 2);
  EXPECT_TRUE(ipv4ChecksumValid(*copies[0]->packet, meta.l3Offset));

  auto b = bytesOf(*copies[0]->packet);
  constexpr size_t kGreOffset = 14 + 20;
  ASSERT_EQ(b.size(), kGreOffset + 4 + original.size());
  EXPECT_EQ(size_t((b[16] << 8) | b[17]), 20 + 4 + original.size());
  EXPECT_EQ((b[kGreOffset] << 8) | b[kGreOffset + 1], 0);
  EXPECT_EQ((b[kGreOffset + 2] << 8) | b[kGreOffset + 3], kGreProtocol);
  EXPECT_EQ(
      std::vector<uint8_t>(b.begin() + kGreOffset + 4, b.end()), original);
}

TEST_F(FakeSaiMirrorTest, SflowSamplesEveryNthPacketToCpu) {
  auto trap = addTrap(SAI_HOSTIF_TRAP_TYPE_SAMPLEPACKET);
  port(in_).ingressSamplePacket =
      addSamplePacket(4, SAI_SAMPLEPACKET_TYPE_SLOW_PATH);
  std::vector<int> sampled;
  for (int i = 0; i < 12; ++i) {
    auto result = rx(in_, Pkt{});
    EXPECT_EQ(egressOn(result, out_).size(), 1);
    if (!result.punts.empty()) {
      ASSERT_EQ(result.punts.size(), 1);
      EXPECT_EQ(result.punts[0].trapId, trap);
      EXPECT_EQ(result.punts[0].ingressPort, in_);
      sampled.push_back(i);
    }
  }
  EXPECT_EQ(sampled, (std::vector<int>{3, 7, 11}));
}

TEST_F(FakeSaiMirrorTest, SflowSamplesToMirrorSession) {
  addTrap(SAI_HOSTIF_TRAP_TYPE_SAMPLEPACKET);
  auto session = addSflowMirror();
  auto sp = addSamplePacket(1, SAI_SAMPLEPACKET_TYPE_MIRROR_SESSION);
  port(in_).ingressSamplePacket = sp;
  port(in_).ingressSampleMirrorList = {session};
  auto original = bytesOf(*Pkt{}.build());
  auto result = rx(in_, Pkt{});
  EXPECT_TRUE(result.punts.empty());
  EXPECT_EQ(egressOn(result, out_).size(), 1);
  auto copies = egressOn(result, monitor_);
  ASSERT_EQ(copies.size(), 1);
  auto meta = parsePacket(*copies[0]->packet);
  EXPECT_TRUE(meta.isIPv6);
  EXPECT_EQ(meta.dstIP, folly::IPAddress("2401:db00::2"));
  EXPECT_EQ(meta.ipProto, 17);
  EXPECT_EQ(meta.ttl, kMirrorTtl);
  EXPECT_EQ(meta.l4SrcPort, kSflowSrcPort);
  EXPECT_EQ(meta.l4DstPort, kSflowDstPort);

  auto b = bytesOf(*copies[0]->packet);
  constexpr size_t kUdpOffset = 14 + 40;
  ASSERT_EQ(b.size(), kUdpOffset + 8 + original.size());
  EXPECT_EQ(
      size_t((b[kUdpOffset + 4] << 8) | b[kUdpOffset + 5]),
      8 + original.size());
  EXPECT_TRUE(udpChecksumValid(b, 14, true));
  EXPECT_EQ(
      std::vector<uint8_t>(b.begin() + kUdpOffset + 8, b.end()), original);
}

TEST_F(FakeSaiMirrorTest, AclIngressMirrorCopiesEvenWhenDropping) {
  auto session = addSpan();
  auto table = addAclTable();
  auto& entry = addAclEntry(table, 100);
  entry.fieldL4DstPortEnable = true;
  entry.fieldL4DstPortData = 443;
  entry.fieldL4DstPortMask = 0xFFFF;
  entry.actionMirrorIngressEnable = true;
  entry.actionMirrorIngressData = {session};

  Pkt https;
  https.dstPort = 443;
  auto result = rx(in_, https);
  EXPECT_EQ(egressOn(result, out_).size(), 1);
  auto copies = egressOn(result, monitor_);
  ASSERT_EQ(copies.size(), 1);
  EXPECT_EQ(bytesOf(*copies[0]->packet), bytesOf(*https.build()));
  EXPECT_TRUE(egressOn(rx(in_, Pkt{}), monitor_).empty());

  entry.actionPacketActionEnable = true;
  entry.actionPacketActionData = SAI_PACKET_ACTION_DROP;
  fs_->markForwardingDbDirty();
  result = rx(in_, https);
  EXPECT_TRUE(egressOn(result, out_).empty());
  EXPECT_EQ(egressOn(result, monitor_).size(), 1);
}

TEST_F(FakeSaiMirrorTest, AclEgressMirrorCopiesRewrittenPacket) {
  auto session = addSpan();
  auto table = addAclTable();
  auto& entry = addAclEntry(table, 100);
  entry.fieldIpTypeEnable = true;
  entry.fieldIpTypeData = SAI_ACL_IP_TYPE_IPV4ANY;
  entry.actionMirrorEgressEnable = true;
  entry.actionMirrorEgressData = {session};
  auto result = rx(in_, Pkt{});
  auto forwarded = egressOn(result, out_);
  auto copies = egressOn(result, monitor_);
  ASSERT_EQ(forwarded.size(), 1);
  ASSERT_EQ(copies.size(), 1);
  EXPECT_EQ(bytesOf(*copies[0]->packet), bytesOf(*forwarded[0]->packet));
}

TEST_F(FakeSaiMirrorTest, TruncationLimitsMirroredBytes) {
  port(in_).ingressMirrorList = {addErspan(64)};
  Pkt big;
  big.payload = 200;
  auto original = bytesOf(*big.build());
  auto result = rx(in_, big);
  auto copies = egressOn(result, monitor_);
  ASSERT_EQ(copies.size(), 1);
  auto b = bytesOf(*copies[0]->packet);
  constexpr size_t kInnerOffset = 14 + 20 + 4;
  ASSERT_EQ(b.size(), kInnerOffset + 64);
  EXPECT_EQ((b[16] << 8) | b[17], 20 + 4 + 64);
  EXPECT_EQ(
      std::vector<uint8_t>(b.begin() + kInnerOffset, b.end()),
      std::vector<uint8_t>(original.begin(), original.begin() + 64));
  EXPECT_TRUE(ipv4ChecksumValid(*copies[0]->packet, 14));
}

TEST_F(FakeSaiMirrorTest, SessionSampleRateThinsPortMirror) {
  port(in_).ingressMirrorList = {addErspan(0, 2)};
  size_t copies = 0;
  for (int i = 0; i < 6; ++i) {
    copies += egressOn(rx(in_, Pkt{}), monitor_).size();
  }
  EXPECT_EQ(copies, 3);
}

TEST_F(FakeSaiMirrorTest, MonitorPortLoopbackReinjectsCopy) {
  port(in_).ingressMirrorList = {addSpan()};
  port(monitor_).internalLoopbackMode = SAI_PORT_INTERNAL_LOOPBACK_MODE_MAC;
  auto result = rx(in_, Pkt{});
  EXPECT_TRUE(egressOn(result, monitor_).empty());
  EXPECT_EQ(stat(monitor_, SAI_PORT_STAT_IF_IN_UCAST_PKTS), 1);
  EXPECT_EQ(egressOn(result, out_).size(), 1);
}

// --- MPLS ---

namespace {

struct WireLabel {
  uint32_t label{0};
  uint8_t exp{0};
  uint8_t ttl{64};
  bool bottomOfStack{false};
  bool operator==(const WireLabel&) const = default;
};

std::ostream& operator<<(std::ostream& os, const WireLabel& l) {
  return os << "{" << l.label << " exp " << int(l.exp) << " ttl " << int(l.ttl)
            << (l.bottomOfStack ? " bos}" : "}");
}

// Top label first; bottom of stack is set on the last label.
std::unique_ptr<folly::IOBuf> mplsPacket(
    const std::vector<WireLabel>& stack,
    const Pkt& payload = Pkt{}) {
  auto ip = payload.build();
  ip->coalesce();
  const uint8_t* data = ip->data();
  std::vector<uint8_t> b(data, data + 12);
  b.push_back(0x88);
  b.push_back(0x47);
  for (size_t i = 0; i < stack.size(); ++i) {
    uint32_t entry = (stack[i].label << 12) | (stack[i].exp << 9) |
        (i + 1 == stack.size() ? 0x100 : 0) | stack[i].ttl;
    for (int shift = 24; shift >= 0; shift -= 8) {
      b.push_back((entry >> shift) & 0xFF);
    }
  }
  b.insert(b.end(), data + 14, data + ip->length());
  return folly::IOBuf::copyBuffer(b.data(), b.size());
}

std::vector<WireLabel> labelsOf(const folly::IOBuf& pkt) {
  auto meta = parsePacket(pkt);
  std::vector<WireLabel> labels;
  if (!meta.isMpls) {
    return labels;
  }
  auto copy = pkt.clone();
  copy->coalesce();
  const uint8_t* p = copy->data() + meta.l3Offset;
  for (size_t i = 0; i < meta.mplsDepth; ++i, p += 4) {
    uint32_t entry = (uint32_t{p[0]} << 24) | (uint32_t{p[1]} << 16) |
        (uint32_t{p[2]} << 8) | uint32_t{p[3]};
    labels.push_back(
        {entry >> 12,
         static_cast<uint8_t>((entry >> 9) & 0x07),
         static_cast<uint8_t>(entry & 0xFF),
         (entry & 0x100) != 0});
  }
  return labels;
}

} // namespace

class FakeSaiMplsTest : public FakeSaiPipelineTest {
 protected:
  sai_object_id_t addMplsNextHop(
      sai_object_id_t rif,
      const std::string& ip,
      std::vector<sai_uint32_t> labels) {
    auto nh = fs_->nextHopManager.create(
        SAI_NEXT_HOP_TYPE_MPLS,
        folly::IPAddress(ip),
        rif,
        std::move(labels),
        false);
    fs_->markForwardingDbDirty();
    return nh;
  }

  sai_object_id_t addMplsRouterRif(sai_object_id_t vr = kVr) {
    auto rif = fs_->routeInterfaceManager.create(FakeRouterInterface(vr));
    fs_->markForwardingDbDirty();
    return rif;
  }

  void addInSeg(
      sai_uint32_t label,
      sai_object_id_t nextHop,
      sai_uint8_t numPop = 1) {
    sai_inseg_entry_t entry{};
    entry.switch_id = kSwitchId;
    entry.label = label;
    FakeSaiInSegEntry key(entry);
    fs_->inSegEntryManager.create(key);
    auto& attrs = fs_->inSegEntryManager.get(key);
    attrs.nexthop = nextHop;
    attrs.popcount = numPop;
    fs_->markForwardingDbDirty();
  }

  PipelineResult rxMpls(
      sai_object_id_t port,
      const std::vector<WireLabel>& stack,
      const Pkt& payload = Pkt{}) {
    return pipeline().processPacket(port, mplsPacket(stack, payload));
  }
};

// --- MPLS parser ---

TEST_F(FakeSaiMplsTest, ParseLabelStackAndPayload) {
  Pkt payload;
  payload.ttl = 9;
  auto meta = parsePacket(*mplsPacket({{1101, 5, 64}, {2202, 0, 64}}, payload));
  EXPECT_TRUE(meta.valid);
  EXPECT_TRUE(meta.isMpls);
  EXPECT_FALSE(meta.isIPv4);
  EXPECT_EQ(meta.etherType, 0x8847);
  EXPECT_EQ(meta.mplsLabel, 1101u);
  EXPECT_EQ(meta.mplsExp, 5);
  EXPECT_EQ(meta.mplsTtl, 64);
  EXPECT_EQ(meta.mplsDepth, 2);
  EXPECT_EQ(meta.l3Offset, 14u);
  EXPECT_EQ(meta.mplsPayloadOffset(), 22u);
  EXPECT_EQ(meta.mplsInnerIpVersion, 4);
  EXPECT_EQ(meta.dstIP, folly::IPAddress("10.0.2.1"));
  EXPECT_EQ(meta.ttl, 9);
  EXPECT_EQ(meta.l4DstPort, 80);
}

// --- MPLS label switching ---

TEST_F(FakeSaiMplsTest, SwapReplacesTopLabel) {
  setupRouted();
  addInSeg(1101, addMplsNextHop(outRif_, "10.0.2.2", {11}));
  auto result = rxMpls(in_, {{1101, 5, 64}});
  ASSERT_EQ(result.egress.size(), 1);
  EXPECT_EQ(result.egress[0].port, out_);
  const auto& out = *result.egress[0].packet;
  EXPECT_EQ(labelsOf(out), (std::vector<WireLabel>{{11, 5, 63, true}}));
  auto meta = parsePacket(out);
  EXPECT_EQ(meta.dstMac, kNbrMac);
  EXPECT_EQ(meta.srcMac, folly::MacAddress("02:00:00:00:00:02"));
  EXPECT_EQ(meta.ttl, 64);
}

TEST_F(FakeSaiMplsTest, ExpMapsSelectTcAndRemark) {
  setupRouted();
  auto expToTc = fs_->qosMapManager.create(
      SAI_QOS_MAP_TYPE_MPLS_EXP_TO_TC, std::vector<sai_qos_map_t>{});
  auto tcToExp = fs_->qosMapManager.create(
      SAI_QOS_MAP_TYPE_TC_AND_COLOR_TO_MPLS_EXP, std::vector<sai_qos_map_t>{});
  for (uint8_t v = 0; v < 8; ++v) {
    sai_qos_map_t in{};
    in.key.mpls_exp = v;
    in.value.tc = v;
    fs_->qosMapManager.get(expToTc).mapToValueList.push_back(in);
    sai_qos_map_t out{};
    out.key.tc = v;
    out.key.color = SAI_PACKET_COLOR_GREEN;
    out.value.mpls_exp = 7 - v;
    fs_->qosMapManager.get(tcToExp).mapToValueList.push_back(out);
  }
  auto& sw = fs_->switchManager.get(kSwitchId);
  sw.setExpToTc(expToTc);
  sw.setTcToExp(tcToExp);
  fs_->markForwardingDbDirty();
  addInSeg(1101, addMplsNextHop(outRif_, "10.0.2.2", {11}));

  auto result = rxMpls(in_, {{1101, 5, 64}});
  ASSERT_EQ(result.egress.size(), 1);
  EXPECT_EQ(
      labelsOf(*result.egress[0].packet),
      (std::vector<WireLabel>{{11, 2, 63, true}}));
  EXPECT_EQ(queueStat(out_, 5, SAI_QUEUE_STAT_PACKETS), 1);
}

TEST_F(FakeSaiMplsTest, PhpExposesIpWithUniformTtl) {
  setupRouted();
  addInSeg(1101, nh_);
  auto result = rxMpls(in_, {{1101, 0, 50}});
  ASSERT_EQ(result.egress.size(), 1);
  const auto& out = *result.egress[0].packet;
  auto meta = parsePacket(out);
  EXPECT_FALSE(meta.isMpls);
  EXPECT_TRUE(meta.isIPv4);
  EXPECT_EQ(meta.etherType, 0x0800);
  EXPECT_EQ(meta.ttl, 49);
  EXPECT_EQ(meta.dstMac, kNbrMac);
  EXPECT_TRUE(ipv4ChecksumValid(out, meta.l3Offset));
}

TEST_F(FakeSaiMplsTest, PhpPreservesInnerLabels) {
  setupRouted();
  addInSeg(1101, nh_);
  auto result = rxMpls(in_, {{1101, 0, 128}, {2202, 3, 128}, {2203, 0, 128}});
  ASSERT_EQ(result.egress.size(), 1);
  EXPECT_EQ(
      labelsOf(*result.egress[0].packet),
      (std::vector<WireLabel>{{2202, 3, 127, false}, {2203, 0, 128, true}}));
}

TEST_F(FakeSaiMplsTest, PopAndLookupRoutesPayload) {
  setupRouted();
  auto ip2me = addTrap(SAI_HOSTIF_TRAP_TYPE_IP2ME);
  addRoute("10.0.0.1/32", fs_->getCpuPort());
  addInSeg(1101, addMplsRouterRif());

  auto result = rxMpls(in_, {{1101, 0, 30}});
  ASSERT_EQ(result.egress.size(), 1);
  EXPECT_EQ(result.egress[0].port, out_);
  auto meta = parsePacket(*result.egress[0].packet);
  EXPECT_TRUE(meta.isIPv4);
  EXPECT_EQ(meta.ttl, 29);

  // Popped to the CPU, the punted packet is the IP payload
  Pkt toMe;
  toMe.dstIp = folly::IPAddress("10.0.0.1");
  result = rxMpls(in_, {{1101, 0, 64}}, toMe);
  ASSERT_EQ(result.punts.size(), 1);
  EXPECT_EQ(result.punts[0].trapId, ip2me);
  EXPECT_FALSE(parsePacket(*result.punts[0].packet).isMpls);
}

TEST_F(FakeSaiMplsTest, LabelPushReplacesIngressLabel) {
  setupRouted();
  addInSeg(1101, addMplsNextHop(outRif_, "10.0.2.2", {201, 202}));
  auto result = rxMpls(in_, {{1101, 0, 2}});
  ASSERT_EQ(result.egress.size(), 1);
  EXPECT_EQ(
      labelsOf(*result.egress[0].packet),
      (std::vector<WireLabel>{{202, 0, 1, false}, {201, 0, 1, true}}));
}

// --- MPLS label push from IP routes ---

TEST_F(FakeSaiMplsTest, IpRoutePushesLabels) {
  setupRouted();
  addRoute("10.0.9.0/24", addMplsNextHop(outRif_, "10.0.2.2", {101}));
  auto twoLabels = addMplsNextHop(outRif_, "10.0.2.2", {101, 102});
  addRoute("10.0.10.0/24", twoLabels);
  addRoute("2401::/64", twoLabels);

  Pkt p;
  p.dstIp = folly::IPAddress("10.0.9.1");
  auto result = rx(in_, p);
  ASSERT_EQ(result.egress.size(), 1);
  const auto& single = *result.egress[0].packet;
  EXPECT_EQ(labelsOf(single), (std::vector<WireLabel>{{101, 0, 63, true}}));
  auto meta = parsePacket(single);
  EXPECT_EQ(meta.etherType, 0x8847);
  EXPECT_EQ(meta.mplsInnerIpVersion, 4);
  EXPECT_EQ(meta.ttl, 63);
  EXPECT_EQ(meta.dstMac, kNbrMac);
  EXPECT_TRUE(ipv4ChecksumValid(single, meta.mplsPayloadOffset()));

  // The SAI label stack is bottom first: 102 is outermost on the wire
  p.dstIp = folly::IPAddress("10.0.10.1");
  result = rx(in_, p);
  ASSERT_EQ(result.egress.size(), 1);
  EXPECT_EQ(
      labelsOf(*result.egress[0].packet),
      (std::vector<WireLabel>{{102, 0, 63, false}, {101, 0, 63, true}}));

  Pkt v6;
  v6.etherType = 0x86DD;
  v6.srcIp = folly::IPAddress("2001:db8::9");
  v6.dstIp = folly::IPAddress("2401::1");
  v6.ttl = 255;
  result = rx(in_, v6);
  ASSERT_EQ(result.egress.size(), 1);
  EXPECT_EQ(
      labelsOf(*result.egress[0].packet),
      (std::vector<WireLabel>{{102, 0, 254, false}, {101, 0, 254, true}}));
  EXPECT_EQ(parsePacket(*result.egress[0].packet).mplsInnerIpVersion, 6);

  p.ttl = 1;
  result = rx(in_, p);
  EXPECT_TRUE(result.egress.empty());
  ASSERT_EQ(result.drops.size(), 1);
  EXPECT_EQ(result.drops[0], "TTL expired");
}

// --- MPLS TTL, misses and ECMP ---

TEST_F(FakeSaiMplsTest, MplsTtlExpiryTrapsOrDrops) {
  setupRouted();
  addInSeg(1101, addMplsNextHop(outRif_, "10.0.2.2", {11}));
  auto result = rxMpls(in_, {{1101, 0, 1}});
  EXPECT_TRUE(result.egress.empty());
  EXPECT_TRUE(result.punts.empty());
  ASSERT_EQ(result.drops.size(), 1);
  EXPECT_EQ(result.drops[0], "MPLS TTL expired");

  auto ttlTrap = addTrap(SAI_HOSTIF_TRAP_TYPE_MPLS_TTL_ERROR);
  result = rxMpls(in_, {{1101, 0, 1}});
  EXPECT_TRUE(result.egress.empty());
  ASSERT_EQ(result.punts.size(), 1);
  EXPECT_EQ(result.punts[0].trapId, ttlTrap);
  EXPECT_EQ(
      labelsOf(*result.punts[0].packet),
      (std::vector<WireLabel>{{1101, 0, 1, true}}));
}

TEST_F(FakeSaiMplsTest, LabelMissAndUnresolvedEntryDrop) {
  setupRouted();
  auto result = rxMpls(in_, {{999, 0, 64}});
  EXPECT_TRUE(result.egress.empty());
  ASSERT_EQ(result.drops.size(), 1);
  EXPECT_EQ(result.drops[0], "MPLS label miss");
  EXPECT_EQ(stat(in_, SAI_PORT_STAT_IF_IN_DISCARDS), 1);

  addInSeg(1102, SAI_NULL_OBJECT_ID);
  result = rxMpls(in_, {{1102, 0, 64}});
  ASSERT_EQ(result.drops.size(), 1);
  EXPECT_EQ(result.drops[0], "in-segment entry without next hop");
}

TEST_F(FakeSaiMplsTest, EcmpOverMplsNextHops) {
  setupRouted();
  auto nhg = fs_->nextHopGroupManager.create(SAI_NEXT_HOP_GROUP_TYPE_ECMP);
  folly::F14FastMap<sai_object_id_t, uint32_t> portLabel;
  for (uint32_t i = 0; i < 4; ++i) {
    auto port = addPort();
    auto rif = addPortRif(port);
    auto ip = "10.1." + std::to_string(i) + ".2";
    addNeighbor(rif, ip);
    fs_->nextHopGroupManager.createMember(
        nhg,
        nhg,
        addMplsNextHop(rif, ip, {100 + i}),
        std::optional<sai_uint32_t>{});
    portLabel[port] = 100 + i;
  }
  fs_->markForwardingDbDirty();
  addRoute("10.9.0.0/16", nhg);
  addInSeg(1101, nhg);

  std::set<sai_object_id_t> pushed;
  std::set<sai_object_id_t> swapped;
  for (uint16_t sport = 1000; sport < 1200; ++sport) {
    Pkt p;
    p.dstIp = folly::IPAddress("10.9.0.1");
    p.srcPort = sport;
    auto result = rx(in_, p);
    ASSERT_EQ(result.egress.size(), 1);
    auto port = result.egress[0].port;
    EXPECT_EQ(
        labelsOf(*result.egress[0].packet).at(0).label, portLabel.at(port));
    pushed.insert(port);

    // In-segment ECMP hashes the IP payload under the label
    result = rxMpls(in_, {{1101, 0, 64}}, p);
    ASSERT_EQ(result.egress.size(), 1);
    port = result.egress[0].port;
    EXPECT_EQ(
        labelsOf(*result.egress[0].packet).at(0).label, portLabel.at(port));
    swapped.insert(port);
  }
  EXPECT_EQ(pushed.size(), 4u);
  EXPECT_EQ(swapped.size(), 4u);
}

// --- MPLS ACL ---

TEST_F(FakeSaiMplsTest, MplsLabelTtlAclTrapsBeforeDecrement) {
  setupRouted();
  addInSeg(1101, addMplsNextHop(outRif_, "10.0.2.2", {11}));
  auto table = addAclTable();
  auto& entry = addAclEntry(table, 100);
  entry.fieldMplsLabel0TtlEnable = true;
  entry.fieldMplsLabel0TtlData = 1;
  entry.fieldMplsLabel0TtlMask = 0xFF;
  entry.actionPacketActionEnable = true;
  entry.actionPacketActionData = SAI_PACKET_ACTION_TRAP;

  auto result = rxMpls(in_, {{1101, 0, 1}});
  EXPECT_TRUE(result.egress.empty());
  ASSERT_EQ(result.punts.size(), 1);
  EXPECT_EQ(labelsOf(*result.punts[0].packet).at(0).ttl, 1);
  EXPECT_EQ(rxMpls(in_, {{1101, 0, 64}}).egress.size(), 1);
}

// --- Attributes the FBOSS SAI managers program ---

#if SAI_API_VERSION >= SAI_VERSION(1, 12, 0)
TEST_F(FakeSaiPipelineTest, PortLoopbackModeReinjects) {
  setupRouted();
  auto ip2me = addTrap(SAI_HOSTIF_TRAP_TYPE_IP2ME);
  addRoute("10.0.0.1/32", fs_->getCpuPort());
  fs_->portManager.get(out_).loopbackMode = SAI_PORT_LOOPBACK_MODE_MAC;
  fs_->markForwardingDbDirty();
  Pkt p;
  p.dstMac = folly::MacAddress("02:00:00:00:00:02");
  p.dstIp = folly::IPAddress("10.0.0.1");
  auto result = pipeline().sendBypass(out_, p.build());
  ASSERT_EQ(result.punts.size(), 1);
  EXPECT_EQ(result.punts[0].trapId, ip2me);
  EXPECT_EQ(result.punts[0].ingressPort, out_);
}
#endif

TEST_F(FakeSaiPipelineTest, PuntUsesTrapGroupQueue) {
  setupRouted();
  auto group = fs_->hostifTrapGroupManager.create(7u, sai_object_id_t{0});
  auto ip2me = fs_->hostIfTrapManager.create(
      SAI_HOSTIF_TRAP_TYPE_IP2ME, SAI_PACKET_ACTION_TRAP, 1u, group);
  fs_->markForwardingDbDirty();
  addRoute("10.0.0.1/32", fs_->getCpuPort());
  Pkt p;
  p.dstIp = folly::IPAddress("10.0.0.1");
  auto result = rx(in_, p);
  ASSERT_EQ(result.punts.size(), 1);
  EXPECT_EQ(result.punts[0].trapId, ip2me);
  EXPECT_EQ(result.punts[0].queue, 7);
  EXPECT_EQ(queueStat(fs_->getCpuPort(), 7, SAI_QUEUE_STAT_PACKETS), 1);
}

TEST_F(FakeSaiPipelineTest, PuntCountsCpuQueueZero) {
  setupRouted();
  auto ip2me = fs_->hostIfTrapManager.create(
      SAI_HOSTIF_TRAP_TYPE_IP2ME,
      SAI_PACKET_ACTION_TRAP,
      1u,
      sai_object_id_t{0});
  fs_->markForwardingDbDirty();
  addRoute("10.0.0.1/32", fs_->getCpuPort());
  Pkt p;
  p.dstIp = folly::IPAddress("10.0.0.1");
  auto result = rx(in_, p);
  ASSERT_EQ(result.punts.size(), 1);
  EXPECT_EQ(result.punts[0].trapId, ip2me);
  EXPECT_EQ(queueStat(fs_->getCpuPort(), 0, SAI_QUEUE_STAT_PACKETS), 1);
}

TEST_F(FakeSaiPipelineTest, AclPuntQueueFromSetTcOrUserTrap) {
  setupRouted();
  auto table = addAclTable();
  auto& toCpu = addAclEntry(table, 100);
  toCpu.fieldIpProtocolEnable = true;
  toCpu.fieldIpProtocolData = 6;
  toCpu.fieldIpProtocolMask = 0xFF;
  toCpu.actionPacketActionEnable = true;
  toCpu.actionPacketActionData = SAI_PACKET_ACTION_TRAP;
  toCpu.actionSetTCEnable = true;
  toCpu.actionSetTCData = 5;
  Pkt tcp;
  tcp.proto = 6;
  auto result = rx(in_, tcp);
  ASSERT_EQ(result.punts.size(), 1);
  EXPECT_EQ(result.punts[0].queue, 5);

  auto group = fs_->hostifTrapGroupManager.create(3u, sai_object_id_t{0});
  auto userTrap = fs_->hostIfUserDefinedTrapManager.create(
      SAI_HOSTIF_USER_DEFINED_TRAP_TYPE_ACL, 1u, group);
  toCpu.actionSetTCEnable = false;
  toCpu.actionSetUserTrapEnable = true;
  toCpu.actionSetUserTrapData = userTrap;
  fs_->markForwardingDbDirty();
  result = rx(in_, tcp);
  ASSERT_EQ(result.punts.size(), 1);
  EXPECT_EQ(result.punts[0].trapId, userTrap);
  EXPECT_EQ(result.punts[0].queue, 3);
}

TEST_F(FakeSaiPipelineTest, TtlErrorForwardActionForwardsTtlZero) {
  setupRouted();
  addTrap(SAI_HOSTIF_TRAP_TYPE_TTL_ERROR, SAI_PACKET_ACTION_FORWARD);
  Pkt p;
  p.ttl = 1;
  auto result = rx(in_, p);
  ASSERT_EQ(result.egress.size(), 1);
  EXPECT_EQ(parsePacket(*result.egress[0].packet).ttl, 0);
  p.ttl = 0;
  result = rx(in_, p);
  ASSERT_EQ(result.egress.size(), 1);
  EXPECT_EQ(parsePacket(*result.egress[0].packet).ttl, 0);
}

TEST_F(FakeSaiPipelineTest, AclRedirectOverridesRoute) {
  setupRouted();
  auto other = addPort();
  auto otherRif = addPortRif(other);
  addNeighbor(otherRif, "10.0.3.2");
  auto otherNh = addNextHop(otherRif, "10.0.3.2");
  auto nhg = fs_->nextHopGroupManager.create(SAI_NEXT_HOP_GROUP_TYPE_ECMP);
  fs_->nextHopGroupManager.createMember(
      nhg, nhg, otherNh, std::optional<sai_uint32_t>{});
  auto table = addAclTable();
  auto& pbr = addAclEntry(table, 100);
  pbr.fieldL4DstPortEnable = true;
  pbr.fieldL4DstPortData = 443;
  pbr.fieldL4DstPortMask = 0xFFFF;
  pbr.actionRedirectEnable = true;
  pbr.actionRedirectData = nhg;
  fs_->markForwardingDbDirty();

  Pkt https;
  https.dstPort = 443;
  EXPECT_EQ(rx(in_, https).egress.at(0).port, other);
  EXPECT_EQ(rx(in_, Pkt{}).egress.at(0).port, out_);
}

TEST_F(FakeSaiPipelineTest, AclRouteDestinationMatchesRouteNextHop) {
  setupRouted();
  auto table = addAclTable();
  auto& entry = addAclEntry(table, 100);
  entry.fieldRouteDestinationEnable = true;
  entry.fieldRouteDestinationData = nh_;
  entry.actionPacketActionEnable = true;
  entry.actionPacketActionData = SAI_PACKET_ACTION_DROP;
  fs_->markForwardingDbDirty();
  EXPECT_TRUE(rx(in_, Pkt{}).egress.empty());

  auto other = addPort();
  auto otherRif = addPortRif(other);
  addNeighbor(otherRif, "10.0.3.2");
  addRoute("10.0.3.0/24", addNextHop(otherRif, "10.0.3.2"));
  Pkt p;
  p.dstIp = folly::IPAddress("10.0.3.1");
  EXPECT_EQ(rx(in_, p).egress.size(), 1);
}

TEST_F(FakeSaiPipelineTest, SwitchQosMapsApplyWithoutPortMaps) {
  setupRouted();
  auto dscpToTc = fs_->qosMapManager.create(
      SAI_QOS_MAP_TYPE_DSCP_TO_TC, std::vector<sai_qos_map_t>{});
  sai_qos_map_t d{};
  d.key.dscp = 46;
  d.value.tc = 5;
  fs_->qosMapManager.get(dscpToTc).mapToValueList.push_back(d);
  auto tcToQueue = fs_->qosMapManager.create(
      SAI_QOS_MAP_TYPE_TC_TO_QUEUE, std::vector<sai_qos_map_t>{});
  sai_qos_map_t q{};
  q.key.tc = 5;
  q.value.queue_index = 6;
  fs_->qosMapManager.get(tcToQueue).mapToValueList.push_back(q);
  fs_->switchManager.get(kSwitchId).setDscpToTc(dscpToTc);
  fs_->switchManager.get(kSwitchId).setTcToQueue(tcToQueue);
  fs_->markForwardingDbDirty();

  Pkt p;
  p.dscp = 46;
  ASSERT_EQ(rx(in_, p).egress.size(), 1);
  EXPECT_EQ(queueStat(out_, 6, SAI_QUEUE_STAT_PACKETS), 1);
}

TEST_F(FakeSaiPipelineTest, CpuInjectedPacketUsesSwitchQosMaps) {
  setupRouted();
  auto dscpToTc = fs_->qosMapManager.create(
      SAI_QOS_MAP_TYPE_DSCP_TO_TC, std::vector<sai_qos_map_t>{});
  sai_qos_map_t d{};
  d.key.dscp = 46;
  d.value.tc = 5;
  fs_->qosMapManager.get(dscpToTc).mapToValueList.push_back(d);
  auto tcToQueue = fs_->qosMapManager.create(
      SAI_QOS_MAP_TYPE_TC_TO_QUEUE, std::vector<sai_qos_map_t>{});
  sai_qos_map_t q{};
  q.key.tc = 5;
  q.value.queue_index = 6;
  fs_->qosMapManager.get(tcToQueue).mapToValueList.push_back(q);
  fs_->switchManager.get(kSwitchId).setDscpToTc(dscpToTc);
  fs_->switchManager.get(kSwitchId).setTcToQueue(tcToQueue);
  fs_->markForwardingDbDirty();

  Pkt p;
  p.dscp = 46;
  ASSERT_EQ(pipeline().injectFromCpu(p.build()).egress.size(), 1);
  EXPECT_EQ(queueStat(out_, 6, SAI_QUEUE_STAT_PACKETS), 1);
}

TEST_F(FakeSaiPipelineTest, SystemPortTcToQueueMapApplies) {
  setupRouted();
  auto tcToQueue = fs_->qosMapManager.create(
      SAI_QOS_MAP_TYPE_TC_TO_QUEUE, std::vector<sai_qos_map_t>{});
  sai_qos_map_t q{};
  q.key.tc = 0;
  q.value.queue_index = 4;
  fs_->qosMapManager.get(tcToQueue).mapToValueList.push_back(q);
  sai_system_port_config_t config{};
  config.port_id = 42;
  fs_->systemPortManager.create(config, kSwitchId, true, tcToQueue);
  fs_->portManager.get(out_).systemPortId = 42;
  fs_->markForwardingDbDirty();

  ASSERT_EQ(rx(in_, Pkt{}).egress.size(), 1);
  EXPECT_EQ(queueStat(out_, 4, SAI_QUEUE_STAT_PACKETS), 1);
}

TEST_F(FakeSaiPipelineTest, PortMtuDropsOversizedFrames) {
  setupRouted();
  fs_->portManager.get(out_).mtu = 100;
  fs_->markForwardingDbDirty();
  Pkt p;
  p.payload = 200;
  auto result = rx(in_, p);
  EXPECT_TRUE(result.egress.empty());
  ASSERT_EQ(result.drops.size(), 1);
  EXPECT_EQ(result.drops[0], "port MTU exceeded");
  EXPECT_EQ(stat(out_, SAI_PORT_STAT_IF_OUT_DISCARDS), 1);
}

TEST_F(FakeSaiPipelineTest, RouteCounterCountsHits) {
  setupRouted();
  constexpr sai_object_id_t kCounter = 0x77;
  FakeRouteEntry key{
      kSwitchId, kVr, folly::IPAddress::createNetwork("10.0.2.0/24")};
  fs_->routeManager.get(key).counterId = kCounter;
  fs_->markForwardingDbDirty();
  auto pkt = Pkt{}.build();
  auto len = pkt->computeChainDataLength();
  ASSERT_EQ(pipeline().processPacket(in_, std::move(pkt)).egress.size(), 1);
  EXPECT_EQ(stat(kCounter, SAI_COUNTER_STAT_PACKETS), 1);
  EXPECT_EQ(stat(kCounter, SAI_COUNTER_STAT_BYTES), len);
}

namespace {
// Guarded by gCapture->mutex
// NOLINTNEXTLINE(facebook-avoid-non-const-global-variables)
std::optional<uint8_t> gPuntQueue;

void onPacketRxQueue(
    sai_object_id_t /* switch_id */,
    sai_size_t /* buffer_size */,
    const void* /* buffer */,
    uint32_t attr_count,
    const sai_attribute_t* attr_list) {
  std::lock_guard<std::mutex> g(gCapture->mutex);
  for (uint32_t i = 0; i < attr_count; ++i) {
    if (attr_list[i].id == SAI_HOSTIF_PACKET_ATTR_EGRESS_QUEUE_INDEX) {
      gPuntQueue = attr_list[i].value.u8;
    }
  }
  gCapture->cv.notify_all();
}
} // namespace

TEST_F(FakeSaiApiIntegrationTest, PuntCarriesCpuQueue) {
  setupRouted();
  gPuntQueue.reset();
  sai_attribute_t notify;
  notify.id = SAI_SWITCH_ATTR_PACKET_EVENT_NOTIFY;
  notify.value.ptr = reinterpret_cast<void*>(&onPacketRxQueue);
  switchApi_->set_switch_attribute(kSwitchId, &notify);
  auto group = fs_->hostifTrapGroupManager.create(6u, sai_object_id_t{0});
  fs_->hostIfTrapManager.create(
      SAI_HOSTIF_TRAP_TYPE_IP2ME, SAI_PACKET_ACTION_TRAP, 1u, group);
  addRoute("10.0.0.1/32", fs_->getCpuPort());
  fs_->portManager.get(out_).internalLoopbackMode =
      SAI_PORT_INTERNAL_LOOPBACK_MODE_MAC;
  fs_->markForwardingDbDirty();

  sai_hostif_api_t* hostifApi = nullptr;
  sai_api_query(SAI_API_HOSTIF, reinterpret_cast<void**>(&hostifApi));
  Pkt p;
  p.dstMac = folly::MacAddress("02:00:00:00:00:02");
  p.dstIp = folly::IPAddress("10.0.0.1");
  auto buf = p.build();
  std::array<sai_attribute_t, 2> attrs{};
  attrs[0].id = SAI_HOSTIF_PACKET_ATTR_HOSTIF_TX_TYPE;
  attrs[0].value.s32 = SAI_HOSTIF_TX_TYPE_PIPELINE_BYPASS;
  attrs[1].id = SAI_HOSTIF_PACKET_ATTR_EGRESS_PORT_OR_LAG;
  attrs[1].value.oid = out_;
  ASSERT_EQ(
      hostifApi->send_hostif_packet(
          kSwitchId, buf->length(), buf->data(), attrs.size(), attrs.data()),
      SAI_STATUS_SUCCESS);
  ASSERT_TRUE(waitFor(capture_, [&] { return gPuntQueue.has_value(); }));
  EXPECT_EQ(*gPuntQueue, 6);
}

TEST_F(FakeSaiApiIntegrationTest, RouteCounterReadViaCounterApi) {
  setupRouted();
  // Above 32 bits, so a truncated COUNTER_ID would miss it
  constexpr sai_object_id_t kCounter = 0x100000077;
  sai_route_api_t* routeApi = nullptr;
  sai_api_query(SAI_API_ROUTE, reinterpret_cast<void**>(&routeApi));
  sai_route_entry_t entry{};
  entry.switch_id = kSwitchId;
  entry.vr_id = kVr;
  entry.destination.addr_family = SAI_IP_ADDR_FAMILY_IPV4;
  entry.destination.addr.ip4 = folly::IPAddressV4("10.0.2.0").toLong();
  entry.destination.mask.ip4 = folly::IPAddressV4("255.255.255.0").toLong();
  sai_attribute_t attr;
  attr.id = SAI_ROUTE_ENTRY_ATTR_COUNTER_ID;
  attr.value.oid = kCounter;
  ASSERT_EQ(
      routeApi->set_route_entry_attribute(&entry, &attr), SAI_STATUS_SUCCESS);
  ASSERT_EQ(rx(in_, Pkt{}).egress.size(), 1);

  sai_counter_api_t* counterApi = nullptr;
  sai_api_query(SAI_API_COUNTER, reinterpret_cast<void**>(&counterApi));
  std::array<sai_stat_id_t, 2> ids{
      SAI_COUNTER_STAT_PACKETS, SAI_COUNTER_STAT_BYTES};
  std::array<uint64_t, 2> values{};
  ASSERT_EQ(
      counterApi->get_counter_stats_ext(
          kCounter,
          ids.size(),
          ids.data(),
          SAI_STATS_MODE_READ_AND_CLEAR,
          values.data()),
      SAI_STATUS_SUCCESS);
  EXPECT_EQ(values[0], 1);
  EXPECT_GT(values[1], 0);
  counterApi->get_counter_stats(
      kCounter, ids.size(), ids.data(), values.data());
  EXPECT_EQ(values[0], 0);
}

// --- IP-in-IP tunnels ---

namespace {

sai_ip_address_t saiIpV6(const folly::IPAddress& ip) {
  sai_ip_address_t addr{};
  addr.addr_family = SAI_IP_ADDR_FAMILY_IPV6;
  for (size_t i = 0; i < 16; ++i) {
    addr.addr.ip6[i] = ip.bytes()[i];
  }
  return addr;
}

// IPv6 outer header (the only outer family FBOSS configures) around inner.
std::unique_ptr<folly::IOBuf> ipInIp(
    const Pkt& inner,
    const folly::IPAddress& outerSrc,
    const folly::IPAddress& outerDst,
    uint8_t outerTtl = 64,
    uint8_t outerTos = 0,
    uint8_t innerEcn = 0) {
  constexpr size_t kL3 = 14;
  auto innerBuf = inner.build();
  innerBuf->coalesce();
  bool innerV4 = inner.etherType == 0x0800;
  std::vector<uint8_t> innerIp(
      innerBuf->data() + kL3, innerBuf->data() + innerBuf->length());
  if (innerV4) {
    innerIp[1] |= innerEcn;
  } else {
    innerIp[1] |= innerEcn << 4;
  }
  std::vector<uint8_t> b(innerBuf->data(), innerBuf->data() + 12);
  b.push_back(0x86);
  b.push_back(0xDD);
  b.push_back(0x60 | (outerTos >> 4));
  b.push_back((outerTos & 0x0F) << 4);
  b.push_back(0);
  b.push_back(0);
  b.push_back(innerIp.size() >> 8);
  b.push_back(innerIp.size() & 0xFF);
  b.push_back(innerV4 ? 4 : 41);
  b.push_back(outerTtl);
  b.insert(b.end(), outerSrc.bytes(), outerSrc.bytes() + 16);
  b.insert(b.end(), outerDst.bytes(), outerDst.bytes() + 16);
  size_t innerStart = b.size();
  b.insert(b.end(), innerIp.begin(), innerIp.end());
  auto buf = folly::IOBuf::copyBuffer(b.data(), b.size());
  if (innerV4) {
    recalcIPv4Checksum(*buf, innerStart);
  }
  return buf;
}

uint8_t ecnOf(const folly::IOBuf& pkt, const PacketMetadata& meta) {
  auto copy = pkt.clone();
  copy->coalesce();
  const uint8_t* l3 = copy->data() + meta.l3Offset;
  return meta.isIPv4 ? (l3[1] & 0x03) : ((l3[1] >> 4) & 0x03);
}

} // namespace

class FakeSaiTunnelTest : public FakeSaiPipelineTest {
 protected:
  void SetUp() override {
    FakeSaiPipelineTest::SetUp();
    setupRouted();
    addNeighbor(outRif_, "2001:db8::2");
    addRoute("2001:db8:1::/64", addNextHop(outRif_, "2001:db8::2"));
  }

  // FBOSS decap tunnel: underlay and overlay are the same router interface
  // (SaiTunnelManager::addTunnel) and the term entry is in the default VR.
  sai_object_id_t addDecapTunnel(
      sai_tunnel_ttl_mode_t ttlMode,
      sai_tunnel_dscp_mode_t dscpMode,
      sai_tunnel_decap_ecn_mode_t ecnMode =
          SAI_TUNNEL_DECAP_ECN_MODE_COPY_FROM_OUTER,
      sai_tunnel_term_table_entry_type_t termType =
          SAI_TUNNEL_TERM_TABLE_ENTRY_TYPE_P2MP,
      std::optional<folly::IPAddress> termSrc = std::nullopt) {
    auto tunnel = fs_->tunnelManager.create(
        SAI_TUNNEL_TYPE_IPINIP,
        inRif_,
        inRif_,
        std::optional<sai_tunnel_ttl_mode_t>(ttlMode),
        std::optional<sai_tunnel_dscp_mode_t>(dscpMode),
        std::optional<sai_tunnel_decap_ecn_mode_t>(ecnMode));
    std::optional<sai_ip_address_t> src;
    if (termSrc) {
      src = saiIpV6(*termSrc);
    }
    fs_->tunnelTermManager.create(
        termType,
        kVr,
        saiIpV6(kTermDst),
        SAI_TUNNEL_TYPE_IPINIP,
        tunnel,
        src,
        std::optional<sai_ip_address_t>(),
        std::optional<sai_ip_address_t>());
    fs_->markForwardingDbDirty();
    return tunnel;
  }

  Pkt innerV6() const {
    Pkt inner;
    inner.etherType = 0x86DD;
    inner.srcIp = folly::IPAddress("4004::23");
    inner.dstIp = folly::IPAddress("2001:db8:1::3");
    inner.ttl = 50;
    inner.dscp = 10;
    return inner;
  }

  Pkt innerV4() const {
    Pkt inner;
    inner.ttl = 50;
    inner.dscp = 10;
    return inner;
  }

  const folly::IPAddress kTermDst{"2000::1"};
  const folly::IPAddress kOuterSrc{"1000::1"};
};

TEST_F(FakeSaiTunnelTest, DecapV6InV6PipeKeepsInnerTtlAndDscp) {
  addDecapTunnel(
      SAI_TUNNEL_TTL_MODE_PIPE_MODEL, SAI_TUNNEL_DSCP_MODE_PIPE_MODEL);
  auto outer = ipInIp(innerV6(), kOuterSrc, kTermDst, 64, 46 << 2);
  auto outerLen = outer->computeChainDataLength();
  auto result = pipeline().processPacket(in_, std::move(outer));
  ASSERT_EQ(result.egress.size(), 1);
  EXPECT_EQ(result.egress[0].port, out_);
  const auto& pkt = *result.egress[0].packet;
  auto meta = parsePacket(pkt);
  EXPECT_TRUE(meta.isIPv6);
  EXPECT_EQ(meta.srcIP, folly::IPAddress("4004::23"));
  EXPECT_EQ(meta.dstIP, folly::IPAddress("2001:db8:1::3"));
  EXPECT_EQ(meta.ipProto, 17);
  EXPECT_EQ(meta.ttl, 49);
  EXPECT_EQ(meta.dscp, 10);
  EXPECT_EQ(meta.dstMac, kNbrMac);
  EXPECT_EQ(pkt.computeChainDataLength(), outerLen - 40);
}

TEST_F(FakeSaiTunnelTest, DecapV4InV6UniformCopiesOuterTtlAndDscp) {
  addDecapTunnel(
      SAI_TUNNEL_TTL_MODE_UNIFORM_MODEL, SAI_TUNNEL_DSCP_MODE_UNIFORM_MODEL);
  auto result = pipeline().processPacket(
      in_, ipInIp(innerV4(), kOuterSrc, kTermDst, 64, 46 << 2));
  ASSERT_EQ(result.egress.size(), 1);
  const auto& pkt = *result.egress[0].packet;
  auto meta = parsePacket(pkt);
  EXPECT_TRUE(meta.isIPv4);
  EXPECT_EQ(meta.etherType, 0x0800);
  EXPECT_EQ(meta.dstIP, folly::IPAddress("10.0.2.1"));
  EXPECT_EQ(meta.ttl, 63);
  EXPECT_EQ(meta.dscp, 46);
  EXPECT_TRUE(ipv4ChecksumValid(pkt, meta.l3Offset));
}

TEST_F(FakeSaiTunnelTest, DecapEcnStandard) {
  addDecapTunnel(
      SAI_TUNNEL_TTL_MODE_PIPE_MODEL,
      SAI_TUNNEL_DSCP_MODE_PIPE_MODEL,
      SAI_TUNNEL_DECAP_ECN_MODE_STANDARD);
  // CE on the outer header marks an ECN capable inner packet
  auto result = pipeline().processPacket(
      in_, ipInIp(innerV6(), kOuterSrc, kTermDst, 64, 0x03, 0x02));
  ASSERT_EQ(result.egress.size(), 1);
  auto meta = parsePacket(*result.egress[0].packet);
  EXPECT_EQ(ecnOf(*result.egress[0].packet, meta), 0x03);
  EXPECT_EQ(meta.dscp, 10);
  // and drops a not-ECT one
  result = pipeline().processPacket(
      in_, ipInIp(innerV6(), kOuterSrc, kTermDst, 64, 0x03, 0x00));
  EXPECT_TRUE(result.egress.empty());
  ASSERT_EQ(result.drops.size(), 1);
}

TEST_F(FakeSaiTunnelTest, DecapEcnCopyFromOuter) {
  addDecapTunnel(
      SAI_TUNNEL_TTL_MODE_PIPE_MODEL,
      SAI_TUNNEL_DSCP_MODE_PIPE_MODEL,
      SAI_TUNNEL_DECAP_ECN_MODE_COPY_FROM_OUTER);
  auto result = pipeline().processPacket(
      in_, ipInIp(innerV6(), kOuterSrc, kTermDst, 64, 0x01, 0x02));
  ASSERT_EQ(result.egress.size(), 1);
  auto meta = parsePacket(*result.egress[0].packet);
  EXPECT_EQ(ecnOf(*result.egress[0].packet, meta), 0x01);
}

TEST_F(FakeSaiTunnelTest, TermMissIsRoutedAsOuterPacket) {
  addDecapTunnel(
      SAI_TUNNEL_TTL_MODE_PIPE_MODEL, SAI_TUNNEL_DSCP_MODE_PIPE_MODEL);
  auto outerDst = folly::IPAddress("2001:db8:1::6");
  auto outer = ipInIp(innerV6(), kOuterSrc, outerDst);
  auto outerLen = outer->computeChainDataLength();
  auto result = pipeline().processPacket(in_, std::move(outer));
  ASSERT_EQ(result.egress.size(), 1);
  auto meta = parsePacket(*result.egress[0].packet);
  EXPECT_EQ(meta.dstIP, outerDst);
  EXPECT_EQ(meta.ipProto, 41);
  EXPECT_EQ(meta.ttl, 63);
  EXPECT_EQ(result.egress[0].packet->computeChainDataLength(), outerLen);
}

TEST_F(FakeSaiTunnelTest, NoTunnelConfiguredRoutesOuterPacket) {
  auto result = pipeline().processPacket(
      in_, ipInIp(innerV6(), kOuterSrc, folly::IPAddress("2001:db8:1::6")));
  ASSERT_EQ(result.egress.size(), 1);
  EXPECT_EQ(parsePacket(*result.egress[0].packet).ipProto, 41);
}

TEST_F(FakeSaiTunnelTest, TermEntryIsPerVirtualRouter) {
  addDecapTunnel(
      SAI_TUNNEL_TTL_MODE_PIPE_MODEL, SAI_TUNNEL_DSCP_MODE_PIPE_MODEL);
  auto vr2 = fs_->virtualRouteManager.create();
  auto port2 = addPort();
  addPortRif(port2, vr2);
  auto result =
      pipeline().processPacket(port2, ipInIp(innerV6(), kOuterSrc, kTermDst));
  EXPECT_TRUE(result.egress.empty());
  ASSERT_EQ(result.drops.size(), 1);
  EXPECT_EQ(result.drops[0], "no route");
}

TEST_F(FakeSaiTunnelTest, P2PTermMatchesSource) {
  addDecapTunnel(
      SAI_TUNNEL_TTL_MODE_PIPE_MODEL,
      SAI_TUNNEL_DSCP_MODE_PIPE_MODEL,
      SAI_TUNNEL_DECAP_ECN_MODE_COPY_FROM_OUTER,
      SAI_TUNNEL_TERM_TABLE_ENTRY_TYPE_P2P,
      kOuterSrc);
  auto result =
      pipeline().processPacket(in_, ipInIp(innerV6(), kOuterSrc, kTermDst));
  ASSERT_EQ(result.egress.size(), 1);
  EXPECT_EQ(parsePacket(*result.egress[0].packet).ipProto, 17);

  // Other sources fall through to the route lookup, which has no route
  result = pipeline().processPacket(
      in_, ipInIp(innerV6(), folly::IPAddress("1000::2"), kTermDst));
  EXPECT_TRUE(result.egress.empty());
  ASSERT_EQ(result.drops.size(), 1);
  EXPECT_EQ(result.drops[0], "no route");
}

TEST_F(FakeSaiTunnelTest, DecapThenTtlExpiryUsesInnerTtl) {
  addDecapTunnel(
      SAI_TUNNEL_TTL_MODE_PIPE_MODEL, SAI_TUNNEL_DSCP_MODE_PIPE_MODEL);
  auto ttlTrap = addTrap(SAI_HOSTIF_TRAP_TYPE_TTL_ERROR);
  auto inner = innerV6();
  inner.ttl = 1;
  auto result =
      pipeline().processPacket(in_, ipInIp(inner, kOuterSrc, kTermDst, 64));
  EXPECT_TRUE(result.egress.empty());
  ASSERT_EQ(result.punts.size(), 1);
  EXPECT_EQ(result.punts[0].trapId, ttlTrap);
  EXPECT_EQ(parsePacket(*result.punts[0].packet).ipProto, 17);
}

TEST_F(FakeSaiTunnelTest, TermEntryViaSaiApi) {
  auto tunnel = addDecapTunnel(
      SAI_TUNNEL_TTL_MODE_PIPE_MODEL, SAI_TUNNEL_DSCP_MODE_PIPE_MODEL);
  sai_tunnel_api_t* tunnelApi = nullptr;
  sai_api_query(SAI_API_TUNNEL, reinterpret_cast<void**>(&tunnelApi));
  std::array<sai_attribute_t, 6> attrs{};
  attrs[0].id = SAI_TUNNEL_TERM_TABLE_ENTRY_ATTR_TYPE;
  attrs[0].value.s32 = SAI_TUNNEL_TERM_TABLE_ENTRY_TYPE_P2P;
  attrs[1].id = SAI_TUNNEL_TERM_TABLE_ENTRY_ATTR_VR_ID;
  attrs[1].value.oid = kVr;
  attrs[2].id = SAI_TUNNEL_TERM_TABLE_ENTRY_ATTR_DST_IP;
  attrs[2].value.ipaddr = saiIpV6(folly::IPAddress("2000::2"));
  attrs[3].id = SAI_TUNNEL_TERM_TABLE_ENTRY_ATTR_SRC_IP;
  attrs[3].value.ipaddr = saiIpV6(kOuterSrc);
  attrs[4].id = SAI_TUNNEL_TERM_TABLE_ENTRY_ATTR_TUNNEL_TYPE;
  attrs[4].value.s32 = SAI_TUNNEL_TYPE_IPINIP;
  attrs[5].id = SAI_TUNNEL_TERM_TABLE_ENTRY_ATTR_ACTION_TUNNEL_ID;
  attrs[5].value.oid = tunnel;
  sai_object_id_t term{};
  ASSERT_EQ(
      tunnelApi->create_tunnel_term_table_entry(
          &term, kSwitchId, attrs.size(), attrs.data()),
      SAI_STATUS_SUCCESS);
  auto result = pipeline().processPacket(
      in_, ipInIp(innerV6(), kOuterSrc, folly::IPAddress("2000::2")));
  ASSERT_EQ(result.egress.size(), 1);
  EXPECT_EQ(parsePacket(*result.egress[0].packet).ipProto, 17);

  tunnelApi->remove_tunnel_term_table_entry(term);
  EXPECT_TRUE(
      pipeline()
          .processPacket(
              in_, ipInIp(innerV6(), kOuterSrc, folly::IPAddress("2000::2")))
          .egress.empty());
}

#if SAI_API_VERSION >= SAI_VERSION(1, 12, 0)
TEST_F(FakeSaiTunnelTest, EncapNextHopAddsOuterHeader) {
  auto tunnel = fs_->tunnelManager.create(
      SAI_TUNNEL_TYPE_IPINIP,
      outRif_,
      outRif_,
      std::optional<sai_tunnel_ttl_mode_t>(),
      std::optional<sai_tunnel_dscp_mode_t>(),
      std::optional<sai_tunnel_decap_ecn_mode_t>());
  auto& t = fs_->tunnelManager.get(tunnel);
  t.encapSrcIp = saiIpV6(folly::IPAddress("2401:db00::1"));
  t.encapTtlMode = SAI_TUNNEL_TTL_MODE_UNIFORM_MODEL;
  t.encapDscpMode = SAI_TUNNEL_DSCP_MODE_UNIFORM_MODEL;
  auto encapDst = folly::IPAddress("2001:db8:1::ff");
  auto encapNh = fs_->nextHopManager.create(
      SAI_NEXT_HOP_TYPE_TUNNEL_ENCAP,
      encapDst,
      sai_object_id_t{SAI_NULL_OBJECT_ID},
      std::vector<sai_uint32_t>{},
      false);
  fs_->nextHopManager.get(encapNh).tunnelId = tunnel;
  fs_->markForwardingDbDirty();
  addRoute("10.9.0.0/16", encapNh);

  Pkt p;
  p.dstIp = folly::IPAddress("10.9.0.1");
  p.dscp = 48;
  auto inLen = p.build()->computeChainDataLength();
  auto result = rx(in_, p);
  ASSERT_EQ(result.egress.size(), 1);
  EXPECT_EQ(result.egress[0].port, out_);
  const auto& pkt = *result.egress[0].packet;
  EXPECT_EQ(pkt.computeChainDataLength(), inLen + 40);
  auto meta = parsePacket(pkt);
  EXPECT_TRUE(meta.isIPv6);
  EXPECT_EQ(meta.srcIP, folly::IPAddress("2401:db00::1"));
  EXPECT_EQ(meta.dstIP, encapDst);
  EXPECT_EQ(meta.ipProto, 4);
  EXPECT_EQ(meta.dscp, 48);
  // Uniform: the outer header carries the decremented inner TTL, and the
  // underlay hop does not decrement it again.
  EXPECT_EQ(meta.ttl, 63);
  auto copy = pkt.clone();
  copy->coalesce();
  const uint8_t* innerIp = copy->data() + meta.l4Offset;
  EXPECT_EQ(innerIp[8], 63);
  EXPECT_TRUE(ipv4ChecksumValid(pkt, meta.l4Offset));
}

TEST_F(FakeSaiTunnelTest, EncapKeepsBytesBeyondIpLength) {
  auto tunnel = fs_->tunnelManager.create(
      SAI_TUNNEL_TYPE_IPINIP,
      outRif_,
      outRif_,
      std::optional<sai_tunnel_ttl_mode_t>(),
      std::optional<sai_tunnel_dscp_mode_t>(),
      std::optional<sai_tunnel_decap_ecn_mode_t>());
  fs_->tunnelManager.get(tunnel).encapSrcIp =
      saiIpV6(folly::IPAddress("2401:db00::1"));
  auto encapNh = fs_->nextHopManager.create(
      SAI_NEXT_HOP_TYPE_TUNNEL_ENCAP,
      folly::IPAddress("2001:db8:1::ff"),
      sai_object_id_t{SAI_NULL_OBJECT_ID},
      std::vector<sai_uint32_t>{},
      false);
  fs_->nextHopManager.get(encapNh).tunnelId = tunnel;
  fs_->markForwardingDbDirty();
  addRoute("10.9.0.0/16", encapNh);

  Pkt p;
  p.dstIp = folly::IPAddress("10.9.0.1");
  auto frame = p.build();
  frame->coalesce();
  std::vector<uint8_t> bytes(frame->data(), frame->data() + frame->length());
  bytes.insert(bytes.end(), 20, 0xAB);
  auto result = pipeline().processPacket(
      in_, folly::IOBuf::copyBuffer(bytes.data(), bytes.size()));
  ASSERT_EQ(result.egress.size(), 1);
  EXPECT_EQ(
      result.egress[0].packet->computeChainDataLength(), bytes.size() + 40);
}

TEST_F(FakeSaiTunnelTest, AclRedirectToEncapNextHop) {
  auto tunnel = fs_->tunnelManager.create(
      SAI_TUNNEL_TYPE_IPINIP,
      outRif_,
      outRif_,
      std::optional<sai_tunnel_ttl_mode_t>(),
      std::optional<sai_tunnel_dscp_mode_t>(),
      std::optional<sai_tunnel_decap_ecn_mode_t>());
  fs_->tunnelManager.get(tunnel).encapSrcIp =
      saiIpV6(folly::IPAddress("2401:db00::1"));
  auto encapNh = fs_->nextHopManager.create(
      SAI_NEXT_HOP_TYPE_TUNNEL_ENCAP,
      folly::IPAddress("2001:db8:1::ff"),
      sai_object_id_t{SAI_NULL_OBJECT_ID},
      std::vector<sai_uint32_t>{},
      false);
  fs_->nextHopManager.get(encapNh).tunnelId = tunnel;
  auto table = addAclTable();
  auto& entry = addAclEntry(table, 100);
  entry.fieldL4DstPortEnable = true;
  entry.fieldL4DstPortData = 443;
  entry.fieldL4DstPortMask = 0xFFFF;
  entry.actionRedirectEnable = true;
  entry.actionRedirectData = encapNh;
  fs_->markForwardingDbDirty();

  Pkt https;
  https.dstPort = 443;
  auto result = rx(in_, https);
  ASSERT_EQ(result.egress.size(), 1);
  EXPECT_EQ(parsePacket(*result.egress[0].packet).ipProto, 4);
  result = rx(in_, Pkt{});
  ASSERT_EQ(result.egress.size(), 1);
  EXPECT_EQ(parsePacket(*result.egress[0].packet).ipProto, 17);
}
#endif

// --- VXLAN ---

namespace {

constexpr sai_object_id_t kOverlayVr = 0x3000000000007;
constexpr sai_uint32_t kVni = 5000;
const folly::IPAddress kLocalVtep{"2000::1"};
const folly::IPAddress kRemoteVtep{"2000::2"};

// Outer Ethernet | IPv6 | UDP | VXLAN | the whole inner frame
std::unique_ptr<folly::IOBuf> vxlanFrame(
    const Pkt& inner,
    sai_uint32_t vni,
    const folly::IPAddress& outerDst = kLocalVtep,
    uint16_t udpDstPort = 4789,
    uint8_t outerTos = 0,
    uint8_t innerEcn = 0) {
  auto innerBuf = inner.build();
  innerBuf->coalesce();
  std::vector<uint8_t> innerFrame(
      innerBuf->data(), innerBuf->data() + innerBuf->length());
  innerFrame[14 + 1] |= innerEcn << 4;
  size_t udpLen = 8 + 8 + innerFrame.size();
  std::vector<uint8_t> b;
  auto put16 = [&](uint16_t v) {
    b.push_back(v >> 8);
    b.push_back(v & 0xFF);
  };
  b.insert(b.end(), kRouterMac.bytes(), kRouterMac.bytes() + 6);
  b.insert(b.end(), kNbrMac.bytes(), kNbrMac.bytes() + 6);
  put16(0x86DD);
  b.push_back(0x60 | (outerTos >> 4));
  b.push_back((outerTos & 0x0F) << 4);
  b.insert(b.end(), {0, 0});
  put16(udpLen);
  b.push_back(17);
  b.push_back(64);
  b.insert(b.end(), kRemoteVtep.bytes(), kRemoteVtep.bytes() + 16);
  b.insert(b.end(), outerDst.bytes(), outerDst.bytes() + 16);
  put16(49152);
  put16(udpDstPort);
  put16(udpLen);
  put16(0);
  b.insert(b.end(), {0x08, 0, 0, 0});
  b.push_back((vni >> 16) & 0xFF);
  b.push_back((vni >> 8) & 0xFF);
  b.push_back(vni & 0xFF);
  b.push_back(0);
  b.insert(b.end(), innerFrame.begin(), innerFrame.end());
  return folly::IOBuf::copyBuffer(b.data(), b.size());
}

} // namespace

// FBOSS VXLAN tunnel (SaiVxlanTunnelManager): VR <-> VNI maps and a P2MP term
// on the local VTEP in the default VR. The overlay route lives only in
// kOverlayVr.
class FakeSaiVxlanTest : public FakeSaiPipelineTest {
 protected:
  void SetUp() override {
    FakeSaiPipelineTest::SetUp();
    setupRouted();
    sai_mac_t mac{};
    std::memcpy(mac, kRouterMac.bytes(), sizeof(mac));
    fs_->switchManager.get(kSwitchId).setSrcMac(mac);
    addNeighbor(outRif_, "2001:db8::2");
    addRoute(
        "2001:db8:1::/64",
        addNextHop(outRif_, "2001:db8::2"),
        SAI_PACKET_ACTION_FORWARD,
        kOverlayVr);
    addVxlanTunnel();
  }

  sai_object_id_t addVxlanTunnel() {
    auto tunnel = fs_->tunnelManager.create(
        SAI_TUNNEL_TYPE_VXLAN,
        inRif_,
        sai_object_id_t{SAI_NULL_OBJECT_ID},
        std::optional<sai_tunnel_ttl_mode_t>(SAI_TUNNEL_TTL_MODE_PIPE_MODEL),
        std::optional<sai_tunnel_dscp_mode_t>(SAI_TUNNEL_DSCP_MODE_PIPE_MODEL),
        std::optional<sai_tunnel_decap_ecn_mode_t>());
    auto encapMap = fs_->tunnelMapManager.create(
        SAI_TUNNEL_MAP_TYPE_VIRTUAL_ROUTER_ID_TO_VNI);
    auto decapMap = fs_->tunnelMapManager.create(
        SAI_TUNNEL_MAP_TYPE_VNI_TO_VIRTUAL_ROUTER_ID);
    fs_->tunnelMapEntryManager.create(
        SAI_TUNNEL_MAP_TYPE_VIRTUAL_ROUTER_ID_TO_VNI,
        encapMap,
        sai_uint32_t{0},
        kVni,
        kOverlayVr,
        sai_object_id_t{0});
    fs_->tunnelMapEntryManager.create(
        SAI_TUNNEL_MAP_TYPE_VNI_TO_VIRTUAL_ROUTER_ID,
        decapMap,
        kVni,
        sai_uint32_t{0},
        sai_object_id_t{0},
        kOverlayVr);
    auto& t = fs_->tunnelManager.get(tunnel);
    t.encapSrcIp = saiIpV6(kLocalVtep);
    t.encapMappers = {encapMap};
    t.decapMappers = {decapMap};
    fs_->tunnelTermManager.create(
        SAI_TUNNEL_TERM_TABLE_ENTRY_TYPE_P2MP,
        kVr,
        saiIpV6(kLocalVtep),
        SAI_TUNNEL_TYPE_VXLAN,
        tunnel,
        std::optional<sai_ip_address_t>(),
        std::optional<sai_ip_address_t>(),
        std::optional<sai_ip_address_t>());
    fs_->markForwardingDbDirty();
    return tunnel;
  }

  Pkt overlayV6() const {
    Pkt inner;
    inner.etherType = 0x86DD;
    inner.srcIp = folly::IPAddress("4004::23");
    inner.dstIp = folly::IPAddress("2001:db8:1::3");
    inner.ttl = 50;
    return inner;
  }
};

TEST_F(FakeSaiVxlanTest, DecapRoutesInnerPacketInVniVr) {
  auto outer = vxlanFrame(overlayV6(), kVni);
  auto outerLen = outer->computeChainDataLength();
  auto result = pipeline().processPacket(in_, std::move(outer));
  ASSERT_EQ(result.egress.size(), 1);
  EXPECT_EQ(result.egress[0].port, out_);
  const auto& pkt = *result.egress[0].packet;
  EXPECT_EQ(pkt.computeChainDataLength(), outerLen - 70);
  auto meta = parsePacket(pkt);
  EXPECT_EQ(meta.dstIP, folly::IPAddress("2001:db8:1::3"));
  EXPECT_EQ(meta.dstMac, kNbrMac);
  // Pipe mode keeps the inner TTL, then the overlay route decrements it
  EXPECT_EQ(meta.ttl, 49);
}

TEST_F(FakeSaiVxlanTest, DecapMergesOuterCeIntoInnerEcn) {
  auto result = pipeline().processPacket(
      in_,
      vxlanFrame(
          overlayV6(),
          kVni,
          kLocalVtep,
          4789,
          /*outerTos=*/0x03,
          fake_pkt::kEcnEct0));
  ASSERT_EQ(result.egress.size(), 1);
  EXPECT_EQ(parsePacket(*result.egress[0].packet).ecn, fake_pkt::kEcnCe);
}

TEST_F(FakeSaiVxlanTest, DecapDropsUnmappedVni) {
  EXPECT_TRUE(
      pipeline()
          .processPacket(in_, vxlanFrame(overlayV6(), kVni + 1))
          .egress.empty());
  EXPECT_EQ(stat(in_, SAI_PORT_STAT_IF_IN_DISCARDS), 1);
}

TEST_F(FakeSaiVxlanTest, DecapDropsInnerDmacNotRouterMac) {
  auto inner = overlayV6();
  inner.dstMac = folly::MacAddress("02:00:00:00:00:99");
  EXPECT_TRUE(
      pipeline().processPacket(in_, vxlanFrame(inner, kVni)).egress.empty());
}

TEST_F(FakeSaiVxlanTest, OtherUdpPortIsNotTerminated) {
  // Not VXLAN: routed as plain UDP in the default VR, which has no route
  EXPECT_TRUE(
      pipeline()
          .processPacket(in_, vxlanFrame(overlayV6(), kVni, kLocalVtep, 4790))
          .egress.empty());
}

#if SAI_API_VERSION >= SAI_VERSION(1, 12, 0)
class FakeSaiVxlanEncapTest : public FakeSaiVxlanTest {
 protected:
  void SetUp() override {
    FakeSaiVxlanTest::SetUp();
    overlayPort_ = addPort();
    addPortRif(overlayPort_, kOverlayVr);
    addRoute(kRemoteVtep.str() + "/128", addNextHop(outRif_, "2001:db8::2"));
  }

  void addOverlayRoute(sai_uint32_t vni, std::optional<folly::MacAddress> mac) {
    auto nh = fs_->nextHopManager.create(
        SAI_NEXT_HOP_TYPE_TUNNEL_ENCAP,
        kRemoteVtep,
        sai_object_id_t{SAI_NULL_OBJECT_ID},
        std::vector<sai_uint32_t>{},
        false);
    auto& fake = fs_->nextHopManager.get(nh);
    fake.tunnelId = fs_->tunnelManager.map().begin()->first;
    fake.tunnelVni = vni;
    fake.overlayDstMac = mac;
    fs_->markForwardingDbDirty();
    addRoute("3001::/64", nh, SAI_PACKET_ACTION_FORWARD, kOverlayVr);
  }

  Pkt toOverlay() const {
    Pkt p;
    p.etherType = 0x86DD;
    p.srcIp = folly::IPAddress("4004::23");
    p.dstIp = folly::IPAddress("3001::1");
    return p;
  }

  // VNI and inner DMAC of an encapsulated packet
  static std::pair<sai_uint32_t, folly::MacAddress> vxlanFields(
      const folly::IOBuf& pkt,
      const PacketMetadata& meta) {
    auto copy = pkt.clone();
    copy->coalesce();
    const uint8_t* vxlan = copy->data() + meta.l4Offset + 8;
    sai_uint32_t vni = (vxlan[4] << 16) | (vxlan[5] << 8) | vxlan[6];
    return {vni, folly::MacAddress::fromBinary({vxlan + 8, 6})};
  }

  sai_object_id_t overlayPort_{};
};

TEST_F(FakeSaiVxlanEncapTest, EncapUsesNextHopVniAndMac) {
  const folly::MacAddress kInnerMac{"02:00:00:00:00:77"};
  addOverlayRoute(7000, kInnerMac);
  auto in = toOverlay();
  auto inLen = in.build()->computeChainDataLength();
  auto result = rx(overlayPort_, in);
  ASSERT_EQ(result.egress.size(), 1);
  EXPECT_EQ(result.egress[0].port, out_);
  const auto& pkt = *result.egress[0].packet;
  EXPECT_EQ(pkt.computeChainDataLength(), inLen + 70);
  auto meta = parsePacket(pkt);
  EXPECT_TRUE(meta.isIPv6);
  EXPECT_EQ(meta.srcIP, kLocalVtep);
  EXPECT_EQ(meta.dstIP, kRemoteVtep);
  EXPECT_EQ(meta.ipProto, 17);
  EXPECT_EQ(meta.l4DstPort, 4789);
  EXPECT_EQ(meta.dstMac, kNbrMac);
  EXPECT_EQ(
      vxlanFields(pkt, meta), std::make_pair(sai_uint32_t{7000}, kInnerMac));
}

TEST_F(FakeSaiVxlanEncapTest, EncapCopiesInnerDscpAndEcnToOuter) {
  addOverlayRoute(7000, std::nullopt);
  auto in = toOverlay();
  in.dscp = 46;
  auto frame = in.build();
  frame->coalesce();
  frame->writableData()[14 + 1] |= 2 << 4; // inner ECN ECT(0)
  auto result = pipeline().processPacket(overlayPort_, std::move(frame));
  ASSERT_EQ(result.egress.size(), 1);
  const auto& pkt = *result.egress[0].packet;
  auto meta = parsePacket(pkt);
  EXPECT_EQ(meta.dscp, 46);
  EXPECT_EQ(meta.ecn, 2);
}

TEST_F(FakeSaiVxlanEncapTest, EncapTakesVniFromVrMap) {
  addOverlayRoute(0, std::nullopt);
  auto result = rx(overlayPort_, toOverlay());
  ASSERT_EQ(result.egress.size(), 1);
  const auto& pkt = *result.egress[0].packet;
  auto meta = parsePacket(pkt);
  EXPECT_EQ(vxlanFields(pkt, meta), std::make_pair(kVni, kRouterMac));
}
#endif

// --- SRv6 ---

namespace {

const folly::IPAddressV6 kTunnelSrc{"2001:db8::1"};
const std::string kUnderlayNbr{"fe80::2"};

// Wraps the IP packet of inner in an outer IPv6 header and optional SRH.
std::unique_ptr<folly::IOBuf> srv6Frame(
    const Pkt& inner,
    const folly::IPAddressV6& outerDst,
    const std::vector<folly::IPAddressV6>& srhList = {},
    uint8_t segmentsLeft = 0,
    uint8_t hopLimit = 24,
    uint8_t tclass = 0) {
  auto in = inner.build();
  in->coalesce();
  std::vector<uint8_t> b(in->data(), in->data() + 12);
  auto put16 = [&](uint16_t v) {
    b.push_back(v >> 8);
    b.push_back(v & 0xFF);
  };
  put16(0x86DD);
  size_t srhLen = srhList.empty() ? 0 : 8 + 16 * srhList.size();
  size_t innerLen = in->length() - 14;
  uint8_t innerProto = inner.etherType == 0x0800 ? 4 : 41;
  b.push_back(0x60 | (tclass >> 4));
  b.push_back((tclass & 0x0F) << 4);
  put16(1); // flow label
  put16(srhLen + innerLen);
  b.push_back(srhLen ? 43 : innerProto);
  b.push_back(hopLimit);
  folly::IPAddressV6 src("2001:db8::99");
  b.insert(b.end(), src.bytes(), src.bytes() + 16);
  b.insert(b.end(), outerDst.bytes(), outerDst.bytes() + 16);
  if (srhLen) {
    b.push_back(innerProto);
    b.push_back(2 * srhList.size());
    b.push_back(4); // routing type: SRH
    b.push_back(segmentsLeft);
    b.push_back(srhList.size() - 1);
    b.push_back(0);
    put16(0);
    for (const auto& segment : srhList) {
      b.insert(b.end(), segment.bytes(), segment.bytes() + 16);
    }
  }
  b.insert(b.end(), in->data() + 14, in->data() + in->length());
  return folly::IOBuf::copyBuffer(b.data(), b.size());
}

// The frame with its outer IPv6 header and SRH removed.
std::unique_ptr<folly::IOBuf> innerFrame(const folly::IOBuf& pkt) {
  auto outer = parsePacket(pkt);
  auto copy = pkt.clone();
  copy->coalesce();
  std::vector<uint8_t> b(copy->data(), copy->data() + outer.l3Offset);
  uint16_t etherType = outer.payloadProto() == 4 ? 0x0800 : 0x86DD;
  b[outer.l3Offset - 2] = etherType >> 8;
  b[outer.l3Offset - 1] = etherType & 0xFF;
  b.insert(
      b.end(), copy->data() + outer.l4Offset, copy->data() + copy->length());
  return folly::IOBuf::copyBuffer(b.data(), b.size());
}

std::string l3Bytes(const folly::IOBuf& frame) {
  auto meta = parsePacket(frame);
  auto copy = frame.clone();
  copy->coalesce();
  return std::string(
      reinterpret_cast<const char*>(copy->data() + meta.l3Offset),
      copy->length() - meta.l3Offset);
}

uint32_t flowLabel(const folly::IOBuf& pkt) {
  auto meta = parsePacket(pkt);
  auto copy = pkt.clone();
  copy->coalesce();
  const uint8_t* l3 = copy->data() + meta.l3Offset;
  return ((l3[1] & 0x0F) << 16) | (l3[2] << 8) | l3[3];
}

} // namespace

TEST_F(FakeSaiPipelineTest, ParseSrh) {
  Pkt inner;
  inner.etherType = 0x86DD;
  inner.srcIp = folly::IPAddress("2001:db8::10");
  inner.dstIp = folly::IPAddress("2001:db8:2::1");
  folly::IPAddressV6 first("3001:db8:1::");
  folly::IPAddressV6 last("3001:db8:2::");
  auto frame = srv6Frame(inner, first, {last, first}, 1);
  auto meta = parsePacket(*frame);
  EXPECT_TRUE(meta.isIPv6);
  EXPECT_TRUE(meta.hasSrh);
  EXPECT_EQ(meta.ipProto, 43);
  EXPECT_EQ(meta.payloadProto(), 41);
  EXPECT_EQ(meta.srhSegmentsLeft, 1);
  EXPECT_EQ(meta.srhLastEntry, 1);
  EXPECT_EQ(meta.srhOffset, 14 + 40);
  EXPECT_EQ(meta.srhLen, 8 + 32);
  EXPECT_EQ(meta.l4Offset, 14 + 40 + 8 + 32);
  EXPECT_EQ(srhSegment(*frame, meta, 0), last);
  EXPECT_EQ(srhSegment(*frame, meta, 1), first);
  EXPECT_EQ(parsePacket(*innerFrame(*frame)).dstIP, inner.dstIp);
}

#if SAI_API_VERSION >= SAI_VERSION(1, 12, 0)

class FakeSaiSrv6Test : public FakeSaiPipelineTest {
 protected:
  // Routed setup plus an IPv6 link-local underlay next hop out of out_.
  void SetUp() override {
    FakeSaiPipelineTest::SetUp();
    setupRouted();
    addNeighbor(outRif_, kUnderlayNbr);
    underlayNh_ = addNextHop(outRif_, kUnderlayNbr);
    tunnel_ = addSrv6Tunnel(outRif_);
  }

  PipelineResult rx(sai_object_id_t port, std::unique_ptr<folly::IOBuf> pkt) {
    return pipeline().processPacket(port, std::move(pkt));
  }
  using FakeSaiPipelineTest::rx;

  sai_object_id_t addSrv6Tunnel(sai_object_id_t underlayRif) {
    auto tunnel = fs_->tunnelManager.create(
        SAI_TUNNEL_TYPE_SRV6,
        underlayRif,
        sai_object_id_t{SAI_NULL_OBJECT_ID},
        std::optional<sai_tunnel_ttl_mode_t>(),
        std::optional<sai_tunnel_dscp_mode_t>(),
        std::optional<sai_tunnel_decap_ecn_mode_t>());
    auto& t = fs_->tunnelManager.get(tunnel);
    t.encapSrcIp = saiIpV6(folly::IPAddress(kTunnelSrc));
    t.encapTtlMode = SAI_TUNNEL_TTL_MODE_UNIFORM_MODEL;
    t.encapDscpMode = SAI_TUNNEL_DSCP_MODE_UNIFORM_MODEL;
    fs_->markForwardingDbDirty();
    return tunnel;
  }

  sai_object_id_t addSidList(
      const std::vector<std::string>& sids,
      sai_object_id_t underlayNextHop,
      sai_int32_t type = SAI_SRV6_SIDLIST_TYPE_ENCAPS_RED) {
    std::vector<std::array<uint8_t, 16>> segments;
    segments.reserve(sids.size());
    for (const auto& sid : sids) {
      segments.push_back(folly::IPAddressV6(sid).toByteArray());
    }
    auto sidList = fs_->srv6SidListManager.create(
        type, std::move(segments), underlayNextHop);
    fs_->markForwardingDbDirty();
    return sidList;
  }

  sai_object_id_t addSrv6NextHop(
      sai_object_id_t sidList,
      sai_object_id_t tunnel) {
    auto nh = fs_->nextHopManager.create(
        SAI_NEXT_HOP_TYPE_SRV6_SIDLIST,
        folly::IPAddress("::"),
        sai_object_id_t{SAI_NULL_OBJECT_ID},
        std::vector<sai_uint32_t>{},
        false);
    auto& nextHop = fs_->nextHopManager.get(nh);
    nextHop.tunnelId = tunnel;
    nextHop.srv6SidlistId = sidList;
    fs_->markForwardingDbDirty();
    return nh;
  }

  // SRv6 next hop over tunnel_ whose SID list resolves to underlayNh_
  sai_object_id_t addSrv6Path(const std::vector<std::string>& sids) {
    return addSrv6NextHop(addSidList(sids, underlayNh_), tunnel_);
  }

  // Keyed as SaiSrv6MySidManager does: 32-bit block, node or function len.
  void addMySid(
      const std::string& sid,
      uint8_t nodeLen,
      uint8_t functionLen,
      sai_int32_t behavior,
      sai_object_id_t nextHop,
      sai_int32_t flavor = SAI_MY_SID_ENTRY_ENDPOINT_BEHAVIOR_FLAVOR_NONE,
      sai_int32_t action = SAI_PACKET_ACTION_FORWARD,
      sai_object_id_t tunnel = SAI_NULL_OBJECT_ID) {
    sai_my_sid_entry_t entry{};
    entry.switch_id = kSwitchId;
    entry.vr_id = kVr;
    entry.locator_block_len = 32;
    entry.locator_node_len = nodeLen;
    entry.function_len = functionLen;
    entry.args_len = 0;
    auto bytes = folly::IPAddressV6(sid).toByteArray();
    for (size_t i = 0; i < bytes.size(); ++i) {
      entry.sid[i] = bytes[i];
    }
    FakeSaiMySidEntry key(entry);
    fs_->mySidEntryManager.create(key);
    auto& attrs = fs_->mySidEntryManager.get(key);
    attrs.endpointBehavior = behavior;
    attrs.endpointBehaviorFlavor = flavor;
    attrs.nextHopId = nextHop;
    attrs.vrf = kVr;
    attrs.packetAction = action;
    attrs.tunnelId = tunnel;
    fs_->markForwardingDbDirty();
  }

  sai_object_id_t underlayNh_{}, tunnel_{};
};

TEST_F(FakeSaiSrv6Test, EncapSingleSidHasNoSrh) {
  addRoute("100.0.0.0/24", addSrv6Path({"3001:db8:1:2:3:4:5:6"}));
  Pkt p;
  p.dstIp = folly::IPAddress("100.0.0.1");
  p.ttl = 24;
  p.dscp = 42;
  auto result = rx(in_, p);
  ASSERT_EQ(result.egress.size(), 1);
  EXPECT_EQ(result.egress[0].port, out_);
  const auto& pkt = *result.egress[0].packet;
  auto outer = parsePacket(pkt);
  EXPECT_TRUE(outer.isIPv6);
  EXPECT_FALSE(outer.hasSrh);
  EXPECT_EQ(outer.ipProto, 4);
  EXPECT_EQ(outer.dstMac, kNbrMac);
  EXPECT_EQ(outer.srcIP, folly::IPAddress(kTunnelSrc));
  EXPECT_EQ(outer.dstIP, folly::IPAddress("3001:db8:1:2:3:4:5:6"));
  // Uniform: outer copies the decremented inner TTL and the inner DSCP
  EXPECT_EQ(outer.ttl, 23);
  EXPECT_EQ(outer.dscp, 42);
  EXPECT_NE(flowLabel(pkt), 0);
  auto innerBuf = innerFrame(pkt);
  auto inner = parsePacket(*innerBuf);
  EXPECT_EQ(inner.dstIP, p.dstIp);
  EXPECT_EQ(inner.ttl, 23);
  EXPECT_TRUE(ipv4ChecksumValid(*innerBuf, inner.l3Offset));
}

TEST_F(FakeSaiSrv6Test, EncapMultiSidAddsReducedSrh) {
  addRoute(
      "2800:2::/64",
      addSrv6Path({"3001:db8:1::", "3001:db8:2::", "3001:db8:3::"}));
  Pkt p;
  p.etherType = 0x86DD;
  p.srcIp = folly::IPAddress("1::10");
  p.dstIp = folly::IPAddress("2800:2::1");
  p.ttl = 24;
  auto result = rx(in_, p);
  ASSERT_EQ(result.egress.size(), 1);
  const auto& pkt = *result.egress[0].packet;
  auto outer = parsePacket(pkt);
  EXPECT_EQ(outer.dstIP, folly::IPAddress("3001:db8:1::"));
  ASSERT_TRUE(outer.hasSrh);
  EXPECT_EQ(outer.ipProto, 43);
  EXPECT_EQ(outer.payloadProto(), 41);
  EXPECT_EQ(outer.srhSegmentsLeft, 2);
  EXPECT_EQ(outer.srhLastEntry, 1);
  EXPECT_EQ(srhSegment(pkt, outer, 0), folly::IPAddressV6("3001:db8:3::"));
  EXPECT_EQ(srhSegment(pkt, outer, 1), folly::IPAddressV6("3001:db8:2::"));
  auto inner = parsePacket(*innerFrame(pkt));
  EXPECT_EQ(inner.dstIP, p.dstIp);
  EXPECT_EQ(inner.ttl, 23);
}

TEST_F(FakeSaiSrv6Test, EncapWithoutUnderlayNextHopRoutesOuter) {
  addRoute(
      "100.0.0.0/24",
      addSrv6NextHop(
          addSidList({"3001:db8:1::"}, SAI_NULL_OBJECT_ID), tunnel_));
  addRoute("3001:db8::/32", underlayNh_);
  Pkt p;
  p.dstIp = folly::IPAddress("100.0.0.1");
  p.ttl = 24;
  auto result = rx(in_, p);
  ASSERT_EQ(result.egress.size(), 1);
  EXPECT_EQ(result.egress[0].port, out_);
  auto outer = parsePacket(*result.egress[0].packet);
  EXPECT_EQ(outer.dstIP, folly::IPAddress("3001:db8:1::"));
  EXPECT_EQ(outer.ttl, 23);
}

TEST_F(FakeSaiSrv6Test, UnusableUnderlayNextHopDropsInsteadOfRouting) {
  auto nonIpNextHop = addSrv6Path({"3001:db8:9::"});
  addRoute(
      "100.0.0.0/24",
      addSrv6NextHop(addSidList({"3001:db8:1::"}, nonIpNextHop), tunnel_));
  addRoute("3001:db8::/32", underlayNh_);
  Pkt p;
  p.dstIp = folly::IPAddress("100.0.0.1");
  p.ttl = 24;
  auto result = rx(in_, p);
  EXPECT_TRUE(result.egress.empty());
  ASSERT_EQ(result.drops.size(), 1);
  EXPECT_EQ(result.drops[0], "SRv6 underlay next hop not modeled");
}

TEST_F(FakeSaiSrv6Test, EcmpOverSrv6NextHops) {
  auto nhg = fs_->nextHopGroupManager.create(SAI_NEXT_HOP_GROUP_TYPE_ECMP);
  for (const auto& sid : {"3001:db8:1::", "3001:db8:2::"}) {
    fs_->nextHopGroupManager.createMember(
        nhg, nhg, addSrv6Path({sid}), std::optional<sai_uint32_t>{});
  }
  fs_->markForwardingDbDirty();
  addRoute("100.0.0.0/24", nhg);
  std::set<folly::IPAddress> sids;
  for (uint16_t sport = 1000; sport < 1100; ++sport) {
    Pkt p;
    p.dstIp = folly::IPAddress("100.0.0.1");
    p.srcPort = sport;
    auto first = parsePacket(*rx(in_, p).egress.at(0).packet).dstIP;
    EXPECT_EQ(parsePacket(*rx(in_, p).egress.at(0).packet).dstIP, first);
    sids.insert(first);
  }
  EXPECT_EQ(
      sids,
      (std::set<folly::IPAddress>{
          folly::IPAddress("3001:db8:1::"), folly::IPAddress("3001:db8:2::")}));
}

TEST_F(FakeSaiSrv6Test, UnShiftsAndForwardsToNextHop) {
  addMySid(
      "3001:db8:1::",
      16,
      0,
      SAI_MY_SID_ENTRY_ENDPOINT_BEHAVIOR_UN,
      underlayNh_);
  Pkt inner;
  auto result =
      rx(in_, srv6Frame(inner, folly::IPAddressV6("3001:db8:1:2:3::")));
  ASSERT_EQ(result.egress.size(), 1);
  EXPECT_EQ(result.egress[0].port, out_);
  const auto& pkt = *result.egress[0].packet;
  auto outer = parsePacket(pkt);
  EXPECT_EQ(outer.dstIP, folly::IPAddress("3001:db8:2:3::"));
  EXPECT_EQ(outer.ttl, 23);
  EXPECT_EQ(l3Bytes(*innerFrame(pkt)), l3Bytes(*inner.build()));
}

TEST_F(FakeSaiSrv6Test, UaShiftsOrDecapsLastUsid) {
  addMySid(
      "fdad:ffff:1::",
      0,
      16,
      SAI_MY_SID_ENTRY_ENDPOINT_BEHAVIOR_UA,
      underlayNh_,
      SAI_MY_SID_ENTRY_ENDPOINT_BEHAVIOR_FLAVOR_PSP_AND_USD);
  Pkt inner;
  auto result =
      rx(in_, srv6Frame(inner, folly::IPAddressV6("fdad:ffff:1:aa::")));
  ASSERT_EQ(result.egress.size(), 1);
  auto outer = parsePacket(*result.egress[0].packet);
  EXPECT_EQ(outer.dstIP, folly::IPAddress("fdad:ffff:aa::"));
  EXPECT_EQ(outer.ttl, 23);

  // Last uSID and no SRH: USD exposes the inner packet, which is routed
  inner.ttl = 64;
  result = rx(in_, srv6Frame(inner, folly::IPAddressV6("fdad:ffff:1::")));
  ASSERT_EQ(result.egress.size(), 1);
  EXPECT_EQ(result.egress[0].port, out_);
  auto decapped = parsePacket(*result.egress[0].packet);
  EXPECT_TRUE(decapped.isIPv4);
  EXPECT_EQ(decapped.dstIP, inner.dstIp);
  EXPECT_EQ(decapped.ttl, 63);
}

TEST_F(FakeSaiSrv6Test, UaLastUsidTakesNextSegmentWithPsp) {
  addMySid(
      "fdad:ffff:1::",
      0,
      16,
      SAI_MY_SID_ENTRY_ENDPOINT_BEHAVIOR_UA,
      underlayNh_,
      SAI_MY_SID_ENTRY_ENDPOINT_BEHAVIOR_FLAVOR_PSP_AND_USD);
  Pkt inner;
  auto result =
      rx(in_,
         srv6Frame(
             inner,
             folly::IPAddressV6("fdad:ffff:1::"),
             {folly::IPAddressV6("3001:db8:9::")},
             1));
  ASSERT_EQ(result.egress.size(), 1);
  const auto& pkt = *result.egress[0].packet;
  auto outer = parsePacket(pkt);
  EXPECT_EQ(outer.dstIP, folly::IPAddress("3001:db8:9::"));
  EXPECT_FALSE(outer.hasSrh);
  EXPECT_EQ(outer.ipProto, 4);
  EXPECT_EQ(outer.ttl, 23);
  EXPECT_EQ(l3Bytes(*innerFrame(pkt)), l3Bytes(*inner.build()));
}

#if SAI_API_VERSION >= SAI_VERSION(1, 16, 1)
TEST_F(FakeSaiSrv6Test, Udt46PuntsUndecappedPacketForTheSwitch) {
  addMySid(
      "3001:db8:7fff::",
      0,
      16,
      SAI_MY_SID_ENTRY_ENDPOINT_BEHAVIOR_UDT46,
      SAI_NULL_OBJECT_ID);
  addRoute("10.0.9.9/32", fs_->getCpuPort());
  Pkt inner;
  inner.dstIp = folly::IPAddress("10.0.9.9");
  auto result =
      rx(in_, srv6Frame(inner, folly::IPAddressV6("3001:db8:7fff::")));
  EXPECT_TRUE(result.egress.empty());
  ASSERT_EQ(result.punts.size(), 1);
  auto meta = parsePacket(*result.punts[0].packet);
  EXPECT_TRUE(meta.isIPv6);
  EXPECT_EQ(meta.dstIP, folly::IPAddress("3001:db8:7fff::"));
}

TEST_F(FakeSaiSrv6Test, Udt46DecapsIntoVrf) {
  auto decapTunnel = fs_->tunnelManager.create(
      SAI_TUNNEL_TYPE_SRV6,
      sai_object_id_t{SAI_NULL_OBJECT_ID},
      sai_object_id_t{SAI_NULL_OBJECT_ID},
      std::optional<sai_tunnel_ttl_mode_t>(),
      std::optional<sai_tunnel_dscp_mode_t>(),
      std::optional<sai_tunnel_decap_ecn_mode_t>());
  fs_->tunnelManager.get(decapTunnel).ecnMode =
      SAI_TUNNEL_DECAP_ECN_MODE_COPY_FROM_OUTER;
  addMySid(
      "3001:db8:7fff::",
      0,
      16,
      SAI_MY_SID_ENTRY_ENDPOINT_BEHAVIOR_UDT46,
      SAI_NULL_OBJECT_ID,
      SAI_MY_SID_ENTRY_ENDPOINT_BEHAVIOR_FLAVOR_NONE,
      SAI_PACKET_ACTION_FORWARD,
      decapTunnel);
  Pkt inner;
  inner.dscp = 42;
  inner.ttl = 64;
  auto result =
      rx(in_,
         srv6Frame(
             inner,
             folly::IPAddressV6("3001:db8:7fff::"),
             {},
             0,
             24,
             (24 << 2) | 3));
  ASSERT_EQ(result.egress.size(), 1);
  EXPECT_EQ(result.egress[0].port, out_);
  const auto& pkt = *result.egress[0].packet;
  auto meta = parsePacket(pkt);
  EXPECT_TRUE(meta.isIPv4);
  EXPECT_EQ(meta.dstIP, inner.dstIp);
  // Uniform decap: TTL and DSCP come from the outer header
  EXPECT_EQ(meta.ttl, 23);
  EXPECT_EQ(meta.dscp, 24);
  EXPECT_EQ(meta.ecn, 3);
  EXPECT_TRUE(ipv4ChecksumValid(pkt, meta.l3Offset));

  result = rx(in_, srv6Frame(inner, folly::IPAddressV6("3001:db8:7fff:1:2::")));
  EXPECT_TRUE(result.egress.empty());
  ASSERT_EQ(result.drops.size(), 1);
  EXPECT_EQ(result.drops[0], "my SID: decap SID is not the last segment");
}
#endif

TEST_F(FakeSaiSrv6Test, B6EncapsRedReplacesOuterHeader) {
  addMySid(
      "fc00:100:1::",
      0,
      16,
      SAI_MY_SID_ENTRY_ENDPOINT_BEHAVIOR_B6_ENCAPS_RED,
      addSrv6Path({"3001:db8:4:5:6::"}));
  Pkt inner;
  auto result = rx(
      in_,
      srv6Frame(inner, folly::IPAddressV6("fc00:100:1::"), {}, 0, 24, 42 << 2));
  ASSERT_EQ(result.egress.size(), 1);
  EXPECT_EQ(result.egress[0].port, out_);
  const auto& pkt = *result.egress[0].packet;
  auto outer = parsePacket(pkt);
  EXPECT_EQ(outer.dstIP, folly::IPAddress("3001:db8:4:5:6::"));
  EXPECT_EQ(outer.srcIP, folly::IPAddress(kTunnelSrc));
  EXPECT_FALSE(outer.hasSrh);
  EXPECT_EQ(outer.ipProto, 4);
  EXPECT_EQ(outer.ttl, 23);
  EXPECT_EQ(outer.dscp, 42);
  EXPECT_EQ(l3Bytes(*innerFrame(pkt)), l3Bytes(*inner.build()));
}

TEST_F(FakeSaiSrv6Test, MySidDropActionAndUnclaimedSid) {
  addMySid(
      "fdad:ffff:1::",
      0,
      16,
      SAI_MY_SID_ENTRY_ENDPOINT_BEHAVIOR_UA,
      SAI_NULL_OBJECT_ID,
      SAI_MY_SID_ENTRY_ENDPOINT_BEHAVIOR_FLAVOR_PSP_AND_USD,
      SAI_PACKET_ACTION_DROP);
  auto result =
      rx(in_, srv6Frame(Pkt{}, folly::IPAddressV6("fdad:ffff:1:aa::")));
  EXPECT_TRUE(result.egress.empty());
  ASSERT_EQ(result.drops.size(), 1);
  EXPECT_EQ(result.drops[0], "my SID action drop");
  EXPECT_EQ(stat(in_, SAI_PORT_STAT_IF_IN_DISCARDS), 1);

  // A uSID in the block that no entry claims falls through to the route table
  result = rx(in_, srv6Frame(Pkt{}, folly::IPAddressV6("fdad:ffff:3:4::")));
  ASSERT_EQ(result.drops.size(), 1);
  EXPECT_EQ(result.drops[0], "no route");
}

// IP-in-IP termination runs before the my SID table: a packet whose DA a
// term entry claims is decapsulated as IP-in-IP even if it is also a SID.
TEST_F(FakeSaiSrv6Test, TunnelTermEntryWinsOverMySid) {
  addMySid(
      "3001:db8:1::",
      16,
      0,
      SAI_MY_SID_ENTRY_ENDPOINT_BEHAVIOR_UN,
      underlayNh_);
  auto tunnel = fs_->tunnelManager.create(
      SAI_TUNNEL_TYPE_IPINIP,
      inRif_,
      inRif_,
      std::optional<sai_tunnel_ttl_mode_t>(),
      std::optional<sai_tunnel_dscp_mode_t>(),
      std::optional<sai_tunnel_decap_ecn_mode_t>());
  fs_->tunnelTermManager.create(
      SAI_TUNNEL_TERM_TABLE_ENTRY_TYPE_P2MP,
      kVr,
      saiIpV6(folly::IPAddress("3001:db8:1:2::")),
      SAI_TUNNEL_TYPE_IPINIP,
      tunnel,
      std::optional<sai_ip_address_t>(),
      std::optional<sai_ip_address_t>(),
      std::optional<sai_ip_address_t>());
  fs_->markForwardingDbDirty();
  Pkt inner;
  auto result = rx(in_, srv6Frame(inner, folly::IPAddressV6("3001:db8:1:2::")));
  ASSERT_EQ(result.egress.size(), 1);
  auto meta = parsePacket(*result.egress[0].packet);
  EXPECT_TRUE(meta.isIPv4);
  EXPECT_EQ(meta.dstIP, inner.dstIp);

  // Without a term entry the same SID is a uN shift
  result = rx(in_, srv6Frame(inner, folly::IPAddressV6("3001:db8:1:3::")));
  ASSERT_EQ(result.egress.size(), 1);
  EXPECT_EQ(
      parsePacket(*result.egress[0].packet).dstIP,
      folly::IPAddress("3001:db8:3::"));
}

TEST_F(FakeSaiSrv6Test, ShiftWithHopLimitOneTraps) {
  addMySid(
      "3001:db8:1::",
      16,
      0,
      SAI_MY_SID_ENTRY_ENDPOINT_BEHAVIOR_UN,
      underlayNh_);
  auto ttlTrap = addTrap(SAI_HOSTIF_TRAP_TYPE_TTL_ERROR);
  auto result =
      rx(in_, srv6Frame(Pkt{}, folly::IPAddressV6("3001:db8:1:2::"), {}, 0, 1));
  EXPECT_TRUE(result.egress.empty());
  ASSERT_EQ(result.punts.size(), 1);
  EXPECT_EQ(result.punts[0].trapId, ttlTrap);
}

#endif
