// (c) Meta Platforms, Inc. and affiliates. Confidential and proprietary.

#pragma once

#include "fboss/agent/Constants.h"
#include "fboss/agent/gen-cpp2/switch_state_types.h"
#include "fboss/agent/state/NodeBase.h"
#include "fboss/agent/state/Thrifty.h"
#include "fboss/agent/types.h"

#include <map>
#include <optional>

namespace facebook::fboss {

USE_THRIFT_COW(VxlanTunnel);

class VxlanTunnel
    : public ThriftStructNode<VxlanTunnel, state::VxLanTunnelFields> {
 public:
  using Base = ThriftStructNode<VxlanTunnel, state::VxLanTunnelFields>;
  // A new tunnel maps the default VRF to VNI 0xFFFFFE. VNI 0 is
  // not programmable in hardware, and some ASICs reject the maximum
  // VNI 0xFFFFFF, so the default mapping uses 0xFFFFFE.
  explicit VxlanTunnel(const std::string& id) {
    set<switch_state_tags::vxlanTunnelId>(id);
    setVrfVni(kDefaultVrf, 0xFFFFFE);
  }
  std::string getID() const {
    return get<switch_state_tags::vxlanTunnelId>()->cref();
  }
  InterfaceID getUnderlayIntfId() const {
    return InterfaceID(get<switch_state_tags::underlayIntfId>()->cref());
  }
  void setUnderlayIntfId(InterfaceID id) {
    set<switch_state_tags::underlayIntfId>(static_cast<int>(id));
  }
  std::optional<folly::IPAddress> getSrcIP() const {
    const auto& ip = cref<switch_state_tags::srcIp>();
    if (!ip) {
      return std::nullopt;
    }
    return folly::IPAddress(ip->cref());
  }
  void setSrcIP(std::optional<folly::IPAddress> ip) {
    if (!ip) {
      ref<switch_state_tags::srcIp>().reset();
      return;
    }
    set<switch_state_tags::srcIp>(ip->str());
  }
  std::optional<folly::IPAddress> getDstIP() const {
    const auto& ip = cref<switch_state_tags::dstIp>();
    if (!ip) {
      return std::nullopt;
    }
    return folly::IPAddress(ip->cref());
  }
  void setDstIP(std::optional<folly::IPAddress> ip) {
    if (!ip) {
      ref<switch_state_tags::dstIp>().reset();
      return;
    }
    set<switch_state_tags::dstIp>(ip->str());
  }
  std::optional<cfg::TunnelMode> getTTLMode() const {
    const auto& mode = cref<switch_state_tags::ttlMode>();
    if (!mode) {
      return std::nullopt;
    }
    return mode->cref();
  }
  void setTTLMode(std::optional<cfg::TunnelMode> mode) {
    if (!mode) {
      ref<switch_state_tags::ttlMode>().reset();
      return;
    }
    set<switch_state_tags::ttlMode>(*mode);
  }
  std::optional<cfg::TunnelMode> getDscpMode() const {
    const auto& mode = cref<switch_state_tags::dscpMode>();
    if (!mode) {
      return std::nullopt;
    }
    return mode->cref();
  }
  void setDscpMode(std::optional<cfg::TunnelMode> mode) {
    if (!mode) {
      ref<switch_state_tags::dscpMode>().reset();
      return;
    }
    set<switch_state_tags::dscpMode>(*mode);
  }
  std::optional<cfg::TunnelMode> getEcnMode() const {
    const auto& mode = cref<switch_state_tags::ecnMode>();
    if (!mode) {
      return std::nullopt;
    }
    return mode->cref();
  }
  void setEcnMode(std::optional<cfg::TunnelMode> mode) {
    if (!mode) {
      ref<switch_state_tags::ecnMode>().reset();
      return;
    }
    set<switch_state_tags::ecnMode>(*mode);
  }
  std::optional<cfg::TunnelTerminationType> getTunnelTermType() const {
    const auto& type = cref<switch_state_tags::tunnelTermType>();
    if (!type) {
      return std::nullopt;
    }
    return type->cref();
  }
  void setTunnelTermType(std::optional<cfg::TunnelTerminationType> type) {
    if (!type) {
      ref<switch_state_tags::tunnelTermType>().reset();
      return;
    }
    set<switch_state_tags::tunnelTermType>(*type);
  }
  TunnelType getType() const {
    return get<switch_state_tags::tunnelType>()->cref();
  }
  void setType(TunnelType type) {
    set<switch_state_tags::tunnelType>(type);
  }
  std::optional<std::map<int64_t, int64_t>> getVrf2Vni() const {
    if (auto vrf2Vni = cref<switch_state_tags::vrf2Vni>()) {
      return vrf2Vni->toThrift();
    }
    return std::nullopt;
  }
  void setVrf2Vni(const std::optional<std::map<int64_t, int64_t>>& vrf2Vni) {
    if (!vrf2Vni) {
      ref<switch_state_tags::vrf2Vni>().reset();
    } else {
      set<switch_state_tags::vrf2Vni>(*vrf2Vni);
    }
  }
  std::optional<std::map<int64_t, int64_t>> getVniToVrf() const {
    if (auto vniToVrf = cref<switch_state_tags::vniToVrf>()) {
      return vniToVrf->toThrift();
    }
    return std::nullopt;
  }
  void setVniToVrf(const std::optional<std::map<int64_t, int64_t>>& vniToVrf) {
    if (!vniToVrf) {
      ref<switch_state_tags::vniToVrf>().reset();
    } else {
      set<switch_state_tags::vniToVrf>(*vniToVrf);
    }
  }
  std::optional<int64_t> getVrfOfVni(int64_t vni) const {
    const auto& vniToVrf = cref<switch_state_tags::vniToVrf>();
    if (!vniToVrf) {
      return std::nullopt;
    }
    // Const access, as a published map must not be written
    const auto& map = *vniToVrf;
    auto it = map.find(vni);
    if (it == map.end()) {
      return std::nullopt;
    }
    return it->second->cref();
  }
  // Updates both maps, replacing the VNI vrf had and the VRF vni had
  void setVrfVni(int64_t vrf, int64_t vni) {
    removeVrfVni(vrf);
    if (auto owner = getVrfOfVni(vni)) {
      removeVrfVni(*owner);
    }
    // modify() clones a published map and creates a missing one
    this->template modify<switch_state_tags::vrf2Vni>()->emplace(vrf, vni);
    this->template modify<switch_state_tags::vniToVrf>()->emplace(vni, vrf);
  }
  void removeVrfVni(int64_t vrf) {
    const auto& vrf2Vni = cref<switch_state_tags::vrf2Vni>();
    if (!vrf2Vni) {
      return;
    }
    const auto& map = *vrf2Vni;
    auto it = map.find(vrf);
    if (it == map.end()) {
      return;
    }
    int64_t vni = it->second->cref();
    this->template modify<switch_state_tags::vrf2Vni>()->remove(vrf);
    if (cref<switch_state_tags::vniToVrf>()) {
      this->template modify<switch_state_tags::vniToVrf>()->remove(vni);
    }
  }

 private:
  // Inherit the constructors required for clone()
  using Base::Base;
  friend class CloneAllocator;
};
} // namespace facebook::fboss
