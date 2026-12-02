// Copyright (c) Meta Platforms, Inc. and affiliates.

#include "fboss/agent/hw/sai/switch/SaiIsolationGroupManager.h"
#include "fboss/agent/hw/sai/switch/SaiManagerTable.h"
#include "fboss/agent/hw/sai/switch/SaiPortManager.h"
#include "fboss/agent/hw/sai/switch/tests/ManagerTestBase.h"
#include "fboss/agent/state/IsolationGroup.h"
#include "fboss/agent/types.h"

#include <set>
#include <string>

using namespace facebook::fboss;

namespace {
constexpr auto kGroupName = "isolationGroup";
} // namespace

class IsolationGroupManagerTest : public ManagerTestBase {
 public:
  void SetUp() override {
    setupStage = SetupStage::PORT;
    ManagerTestBase::SetUp();
  }

  std::shared_ptr<IsolationGroup> makeIsolationGroup(
      const std::string& name,
      const std::set<int32_t>& memberPorts) const {
    auto group = std::make_shared<IsolationGroup>(name);
    group->setType(cfg::IsolationGroupType::PORT);
    group->setMemberPorts(memberPorts);
    return group;
  }

  // The set of port oids the group's member objects point at, read back from
  // the adapter rather than from the manager's own bookkeeping.
  std::set<sai_object_id_t> getMemberPortOids(
      IsolationGroupSaiId groupId) const {
    auto& api = saiApiTable->isolationGroupApi();
    std::set<sai_object_id_t> observed;
    auto members = api.getAttribute(
        groupId, SaiIsolationGroupTraits::Attributes::IsolationMemberList{});
    for (auto member : members) {
      observed.insert(api.getAttribute(
          IsolationGroupMemberSaiId{member},
          SaiIsolationGroupMemberTraits::Attributes::IsolationObject{}));
    }
    return observed;
  }

  std::set<sai_object_id_t> portOids(
      const std::set<int32_t>& memberPorts) const {
    std::set<sai_object_id_t> oids;
    for (auto memberPort : memberPorts) {
      oids.insert(saiManagerTable->portManager()
                      .getPortHandle(PortID(memberPort))
                      ->port->adapterKey());
    }
    return oids;
  }

  sai_object_id_t getPortIsolationGroup(PortID portId) const {
    auto saiPortId = saiManagerTable->portManager()
                         .getPortHandle(portId)
                         ->port->adapterKey();
    return saiApiTable->portApi().getAttribute(
        saiPortId, SaiPortTraits::Attributes::IsolationGroup{});
  }
};

TEST_F(IsolationGroupManagerTest, addIsolationGroup) {
  auto group = makeIsolationGroup(kGroupName, {1, 2});
  saiManagerTable->isolationGroupManager().addIsolationGroup(group);

  auto handle =
      saiManagerTable->isolationGroupManager().getIsolationGroupHandle(
          kGroupName);
  ASSERT_NE(nullptr, handle);
  EXPECT_EQ(
      saiApiTable->isolationGroupApi().getAttribute(
          handle->isolationGroup->adapterKey(),
          SaiIsolationGroupTraits::Attributes::Type{}),
      SAI_ISOLATION_GROUP_TYPE_PORT);
  EXPECT_EQ(
      getMemberPortOids(handle->isolationGroup->adapterKey()),
      portOids({1, 2}));
}

TEST_F(IsolationGroupManagerTest, addDuplicateIsolationGroup) {
  auto group = makeIsolationGroup(kGroupName, {1});
  saiManagerTable->isolationGroupManager().addIsolationGroup(group);
  EXPECT_THROW(
      saiManagerTable->isolationGroupManager().addIsolationGroup(group),
      FbossError);
}

TEST_F(IsolationGroupManagerTest, removeIsolationGroup) {
  auto group = makeIsolationGroup(kGroupName, {1, 2});
  saiManagerTable->isolationGroupManager().addIsolationGroup(group);
  saiManagerTable->isolationGroupManager().removeIsolationGroup(group);
  EXPECT_EQ(
      nullptr,
      saiManagerTable->isolationGroupManager().getIsolationGroupHandleIf(
          kGroupName));
}

TEST_F(IsolationGroupManagerTest, removeUnknownIsolationGroup) {
  auto group = makeIsolationGroup(kGroupName, {1});
  EXPECT_THROW(
      saiManagerTable->isolationGroupManager().removeIsolationGroup(group),
      FbossError);
}

/*
 * The whole point of keying the group on its name: changing membership must
 * leave the group's oid alone, so any port already bound to it stays bound.
 */

TEST_F(IsolationGroupManagerTest, changeMembershipKeepsGroupOid) {
  auto oldGroup = makeIsolationGroup(kGroupName, {1, 2});
  saiManagerTable->isolationGroupManager().addIsolationGroup(oldGroup);
  auto handle =
      saiManagerTable->isolationGroupManager().getIsolationGroupHandle(
          kGroupName);
  auto originalOid = handle->isolationGroup->adapterKey();

  auto newGroup = makeIsolationGroup(kGroupName, {2, 3});
  saiManagerTable->isolationGroupManager().changeIsolationGroup(
      oldGroup, newGroup);

  handle = saiManagerTable->isolationGroupManager().getIsolationGroupHandle(
      kGroupName);
  EXPECT_EQ(handle->isolationGroup->adapterKey(), originalOid);
  EXPECT_EQ(getMemberPortOids(originalOid), portOids({2, 3}));
}

TEST_F(IsolationGroupManagerTest, changeMembershipToEmpty) {
  auto oldGroup = makeIsolationGroup(kGroupName, {1, 2});
  saiManagerTable->isolationGroupManager().addIsolationGroup(oldGroup);
  auto newGroup = makeIsolationGroup(kGroupName, {});
  saiManagerTable->isolationGroupManager().changeIsolationGroup(
      oldGroup, newGroup);

  auto handle =
      saiManagerTable->isolationGroupManager().getIsolationGroupHandle(
          kGroupName);
  EXPECT_TRUE(getMemberPortOids(handle->isolationGroup->adapterKey()).empty());
}
