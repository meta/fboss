// Copyright (c) Meta Platforms, Inc. and affiliates.
//
// This source code is licensed under the BSD-style license found in the
// LICENSE file in the root directory of this source tree.
#include "fboss/agent/hw/sai/fake/FakeSaiForwardingDb.h"
#include "fboss/agent/hw/sai/fake/FakeSai.h"

#include <folly/logging/xlog.h>

#include <algorithm>
#include <numeric>

namespace facebook::fboss {

namespace {

constexpr sai_object_id_t kDefaultVirtualRouterId = 0;

bool macMatches(
    const folly::MacAddress& mac,
    const folly::MacAddress& value,
    const folly::MacAddress& mask) {
  return (mac.u64HBO() & mask.u64HBO()) == (value.u64HBO() & mask.u64HBO());
}

FwdHash compileHash(const FakeSai& fs, sai_object_id_t hashId, uint32_t seed) {
  FwdHash hash;
  hash.seed = seed;
  auto it = fs.hashManager.map().find(hashId);
  if (it != fs.hashManager.map().end()) {
    for (auto field : it->second.getNativeHashFields()) {
      if (field >= 0 && field < 64) {
        hash.fields |= 1ULL << field;
      }
    }
  }
  return hash;
}

// Resolves an ACL bind point value (a table or a table group) to tables.
std::vector<sai_object_id_t> resolveAclBinding(
    const FakeSai& fs,
    sai_object_id_t oid) {
  std::vector<sai_object_id_t> tables;
  if (oid == SAI_NULL_OBJECT_ID) {
    return tables;
  }
  if (fs.aclTableManager.map().count(oid)) {
    tables.push_back(oid);
    return tables;
  }
  auto groupIt = fs.aclTableGroupManager.map().find(oid);
  if (groupIt == fs.aclTableGroupManager.map().end()) {
    return tables;
  }
  std::vector<std::pair<sai_uint32_t, sai_object_id_t>> members;
  for (const auto& [_, member] : groupIt->second.fm().map()) {
    members.emplace_back(member.priority, member.tableId);
  }
  std::sort(members.begin(), members.end());
  for (const auto& [_, tableId] : members) {
    tables.push_back(tableId);
  }
  return tables;
}

void compilePortsAndLags(ForwardingDb& db, const FakeSai& fs) {
  for (const auto& [portId, port] : fs.portManager.map()) {
    auto& fwd = db.ports[portId];
    fwd.adminState = port.adminState;
    fwd.pvid = port.vlanId;
    fwd.loopback = port.isLoopback();
    fwd.mtu = port.mtu;
    fwd.disableTtlDecrement = port.disableTtlDecrement;
    fwd.userMeta = port.metadata;
    fwd.dscpToTcMap = port.qosDscpToTcMap;
    fwd.tcToQueueMap = port.qosTcToQueueMap;
    fwd.ingressAclTables = resolveAclBinding(fs, port.ingressAcl);
  }
  for (const auto& [queueId, queue] : fs.queueManager.map()) {
    auto portIt = db.ports.find(queue.port);
    bool egressQueue = queue.type == SAI_QUEUE_TYPE_UNICAST ||
        queue.type == SAI_QUEUE_TYPE_MULTICAST;
    if (egressQueue && portIt != db.ports.end() &&
        queue.index < portIt->second.queues.size()) {
      portIt->second.queues[queue.index] = queueId;
    }
  }
  for (const auto& [lagId, lag] : fs.lagManager.map()) {
    auto& fwdLag = db.lags[lagId];
    std::vector<sai_object_id_t> members;
    for (const auto& [_, member] : lag.fm().map()) {
      auto portIt = db.ports.find(member.portId_);
      if (portIt == db.ports.end()) {
        continue;
      }
      portIt->second.lag = lagId;
      if (lag.vlan != 0) {
        portIt->second.pvid = lag.vlan;
      }
      if (!member.egressDisable_) {
        members.push_back(member.portId_);
      }
    }
    std::sort(members.begin(), members.end());
    fwdLag.egressMembers = std::move(members);
  }
  for (const auto& [sysPortId, sysPort] : fs.systemPortManager.map()) {
    if (sysPortId == fs.cpuSystemPortId) {
      continue;
    }
    for (const auto& [portId, port] : fs.portManager.map()) {
      if (port.systemPortId != 0 &&
          port.systemPortId == sysPort.config.port_id) {
        db.systemPortToPort[sysPortId] = portId;
        db.ports[portId].systemPortTcToQueueMap = sysPort.qosToTcMapId;
        break;
      }
    }
  }
}

void compileBridge(ForwardingDb& db, const FakeSai& fs) {
  for (const auto& [_, bridge] : fs.bridgeManager.map()) {
    for (const auto& [bpId, bp] : bridge.fm().map()) {
      if (bp.type != SAI_BRIDGE_PORT_TYPE_PORT) {
        continue;
      }
      db.bridgePorts[bpId] = {bp.portId, bp.adminState, bp.learningMode};
      db.l2IfToBridgePort[bp.portId] = bpId;
    }
  }
  for (const auto& [vlanOid, vlan] : fs.vlanManager.map()) {
    auto& fwdVlan = db.vlans[vlan.vlanId];
    fwdVlan.oid = vlanOid;
    db.vlanOidToVid[vlanOid] = vlan.vlanId;
    for (const auto& [_, member] : vlan.fm().map()) {
      fwdVlan.members.push_back(
          {member.bridgePortId,
           member.vlanTaggingMode.value_or(SAI_VLAN_TAGGING_MODE_UNTAGGED) ==
               SAI_VLAN_TAGGING_MODE_TAGGED});
    }
    std::sort(
        fwdVlan.members.begin(),
        fwdVlan.members.end(),
        [](const auto& a, const auto& b) {
          return a.bridgePort < b.bridgePort;
        });
  }
  for (const auto& [fdbKey, fdb] : fs.fdbManager.map()) {
    const auto& [switchId, bvId, mac] = fdbKey;
    auto vidIt = db.vlanOidToVid.find(bvId);
    if (vidIt == db.vlanOidToVid.end()) {
      continue;
    }
    db.fdb[FwdFdbKey{vidIt->second, mac}] = {
        fdb.bridgePortId, fdb.metadata, fdb.type == SAI_FDB_ENTRY_TYPE_STATIC};
  }
}

void compileRouterInterfaces(ForwardingDb& db, const FakeSai& fs) {
  for (const auto& [rifId, rif] : fs.routeInterfaceManager.map()) {
    FwdRif fwd;
    fwd.type = rif.type;
    fwd.vr = rif.virtualRouterId;
    fwd.srcMac = rif.srcMac();
    fwd.mtu = rif.mtu;
    if (rif.type == SAI_ROUTER_INTERFACE_TYPE_PORT) {
      fwd.l2If = rif.portOrVlanId;
      db.l2IfToPortRif[rif.portOrVlanId] = rifId;
      auto sysPortIt = db.systemPortToPort.find(rif.portOrVlanId);
      if (sysPortIt != db.systemPortToPort.end()) {
        db.l2IfToPortRif[sysPortIt->second] = rifId;
      }
    } else if (rif.type == SAI_ROUTER_INTERFACE_TYPE_VLAN) {
      auto vidIt = db.vlanOidToVid.find(rif.portOrVlanId);
      if (vidIt == db.vlanOidToVid.end()) {
        continue;
      }
      fwd.vid = vidIt->second;
      db.vlans[fwd.vid].rif = rifId;
    } else {
      continue;
    }
    db.rifs[rifId] = fwd;
  }
  for (const auto& [_, myMac] : fs.myMacManager.map()) {
    db.myMacs.push_back({myMac.macAddress, myMac.macAddressMask, myMac.vlanId});
  }
}

void compileRouting(ForwardingDb& db, const FakeSai& fs) {
  for (const auto& [routeKey, route] : fs.routeManager.map()) {
    const auto& [switchId, vrId, cidr] = routeKey;
    db.routeTables[vrId].insert(
        cidr.first,
        cidr.second,
        FwdRoute{
            route.packetAction,
            route.nextHopId,
            route.metadata,
            route.counterId});
  }
  for (const auto& [nhId, nh] : fs.nextHopManager.map()) {
    db.nextHops[nhId] = {
        nh.type, nh.routerInterfaceId, nh.ip, nh.disableTtlDecrement};
  }
  for (const auto& [nhgId, nhg] : fs.nextHopGroupManager.map()) {
    std::vector<std::pair<sai_object_id_t, sai_uint32_t>> members;
    sai_uint32_t weightGcd = 0;
    for (const auto& [_, member] : nhg.fm().map()) {
      auto weight = std::max<sai_uint32_t>(member.weight.value_or(1), 1);
      members.emplace_back(member.nextHopId, weight);
      weightGcd = std::gcd(weightGcd, weight);
    }
    // Sorted so a rebuild never reshuffles flows across members
    std::sort(members.begin(), members.end());
    auto& expanded = db.nextHopGroups[nhgId];
    for (const auto& [nhId, weight] : members) {
      expanded.insert(expanded.end(), weight / weightGcd, nhId);
    }
  }
  for (const auto& [nbrKey, nbr] : fs.neighborManager.map()) {
    const auto& [switchId, rifId, ip] = nbrKey;
    db.neighbors[FwdNeighborKey{rifId, ip}] = {
        nbr.dstMac, nbr.encapIndex, nbr.isLocal, nbr.metadata};
    if (nbr.encapIndex != 0) {
      db.neighborEncap[nbr.encapIndex] = nbr.dstMac;
    }
    auto rifIt = db.rifs.find(rifId);
    if (!nbr.noHostRoute && rifIt != db.rifs.end()) {
      FwdRoute hostRoute;
      hostRoute.neighborRif = rifId;
      hostRoute.metadata = nbr.metadata;
      db.routeTables[rifIt->second.vr].insert(
          ip, ip.bitCount(), std::move(hostRoute));
    }
  }
}

void compileAclsAndTraps(ForwardingDb& db, const FakeSai& fs) {
  for (const auto& [tableId, table] : fs.aclTableManager.map()) {
    db.aclTables[tableId].stage = table.stage;
    if (table.stage == SAI_ACL_STAGE_EGRESS) {
      db.egressAclTables.push_back(tableId);
    }
  }
  std::sort(db.egressAclTables.begin(), db.egressAclTables.end());
  for (const auto& [_, entry] : fs.aclEntryManager.map()) {
    auto tableIt = db.aclTables.find(entry.tableId);
    if (entry.enabled && tableIt != db.aclTables.end()) {
      tableIt->second.entries.push_back(entry);
    }
  }
  for (auto& [_, table] : db.aclTables) {
    std::stable_sort(
        table.entries.begin(),
        table.entries.end(),
        [](const auto& a, const auto& b) { return a.priority > b.priority; });
  }
  for (const auto& [rangeId, range] : fs.aclRangeManager.map()) {
    db.aclRanges[rangeId] = {range.type, range.limit};
  }
  auto groupQueue = [&](sai_object_id_t group) -> uint8_t {
    auto it = fs.hostifTrapGroupManager.map().find(group);
    return it == fs.hostifTrapGroupManager.map().end() ? 0 : it->second.queueId;
  };
  for (const auto& [trapId, trap] : fs.hostIfTrapManager.map()) {
    db.traps[trap.trapType] = {trapId, trap.packetAction};
    db.trapQueues[trapId] = groupQueue(trap.trapGroup);
  }
  for (const auto& [trapId, trap] : fs.hostIfUserDefinedTrapManager.map()) {
    db.trapQueues[trapId] = groupQueue(trap.trapGroup);
  }
}

void compileQos(ForwardingDb& db, const FakeSai& fs) {
  for (const auto& [mapId, qosMap] : fs.qosMapManager.map()) {
    if (qosMap.type == SAI_QOS_MAP_TYPE_DSCP_TO_TC) {
      auto& table = db.dscpToTc[mapId];
      table.fill(0);
      for (const auto& entry : qosMap.mapToValueList) {
        table[entry.key.dscp & 0x3F] = entry.value.tc;
      }
    } else if (qosMap.type == SAI_QOS_MAP_TYPE_TC_TO_QUEUE) {
      auto& table = db.tcToQueue[mapId];
      std::iota(table.begin(), table.end(), 0);
      for (const auto& entry : qosMap.mapToValueList) {
        table[entry.key.tc & 0x0F] = entry.value.queue_index;
      }
    }
  }
}

} // namespace

bool ForwardingDb::isRouterMac(
    const folly::MacAddress& mac,
    sai_object_id_t rif,
    uint16_t vid) const {
  if (mac == switchSrcMac) {
    return true;
  }
  auto rifIt = rifs.find(rif);
  if (rifIt != rifs.end() && rifIt->second.srcMac == mac) {
    return true;
  }
  return std::any_of(myMacs.begin(), myMacs.end(), [&](const FwdMyMac& m) {
    return (m.vid == 0 || m.vid == vid) && macMatches(mac, m.mac, m.mask);
  });
}

std::unique_ptr<ForwardingDb> ForwardingDbManager::build(const FakeSai& fs) {
  auto db = std::make_unique<ForwardingDb>();
  db->cpuPort = fs.cpuPortId;
  db->defaultVr = kDefaultVirtualRouterId;
  if (!fs.switchManager.map().empty()) {
    const auto& [switchId, sw] = *fs.switchManager.map().begin();
    db->switchId = switchId;
    db->switchSrcMac = sw.srcMac();
    db->switchIngressAclTables = resolveAclBinding(fs, sw.getIngressAcl());
    db->ecmpHashV4 = compileHash(fs, sw.ecmpHashV4Id(), sw.ecmpSeed());
    db->ecmpHashV6 = compileHash(fs, sw.ecmpHashV6Id(), sw.ecmpSeed());
    db->lagHashV4 = compileHash(fs, sw.lagHashV4Id(), sw.lagSeed());
    db->lagHashV6 = compileHash(fs, sw.lagHashV6Id(), sw.lagSeed());
    db->switchDscpToTcMap = sw.dscpToTc();
    db->switchTcToQueueMap = sw.tcToQueue();
  }
  compilePortsAndLags(*db, fs);
  compileBridge(*db, fs);
  compileRouterInterfaces(*db, fs);
  compileRouting(*db, fs);
  compileAclsAndTraps(*db, fs);
  for (const auto& [_, counter] : fs.debugCounterManager.map()) {
    db->debugCounters.push_back(
        {counter.getIndex(), counter.getType(), counter.getDropReasons()});
  }
  compileQos(*db, fs);
  compileMirrors(*db, fs);
  compileMpls(*db, fs);
  compileIpInIpTunnels(*db, fs);
  compileVxlan(*db, fs);
  compileSrv6(*db, fs);
  return db;
}

const ForwardingDb& ForwardingDbManager::get(const FakeSai& fs) {
  if (!db_ || builtGeneration_ != fs.forwardingGeneration) {
    db_ = build(fs);
    builtGeneration_ = fs.forwardingGeneration;
    XLOG(DBG3) << "ForwardingDb rebuilt: " << db_->routeTables.size()
               << " VRs, " << db_->nextHops.size() << " next hops, "
               << db_->neighbors.size() << " neighbors, " << db_->fdb.size()
               << " FDB entries";
  }
  return *db_;
}

} // namespace facebook::fboss
