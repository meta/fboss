// Copyright (c) Meta Platforms, Inc. and affiliates.

#include "fboss/agent/hw/sai/switch/SaiIsolationGroupManager.h"
#include "fboss/agent/hw/sai/switch/SaiManagerTable.h"
#include "fboss/agent/hw/sai/switch/SaiPortManager.h"
#include "fboss/agent/hw/sai/switch/tests/ManagerTestBase.h"
#include "fboss/agent/state/IsolationGroup.h"
#include "fboss/agent/state/Port.h"
#include "fboss/agent/types.h"

#include <optional>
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

  std::shared_ptr<Port> makeSwPort(
      PortID portId,
      const std::optional<std::string>& isolationGroup) const {
    state::PortFields portFields;
    portFields.portId() = portId;
    portFields.portName() = "port";
    auto port = std::make_shared<Port>(std::move(portFields));
    port->setIsolationGroup(isolationGroup);
    return port;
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

TEST_F(IsolationGroupManagerTest, bindAndUnbindPort) {
  auto group = makeIsolationGroup(kGroupName, {1, 2});
  saiManagerTable->isolationGroupManager().addIsolationGroup(group);
  auto handle =
      saiManagerTable->isolationGroupManager().getIsolationGroupHandle(
          kGroupName);

  // Unbound by default.
  EXPECT_EQ(getPortIsolationGroup(PortID(1)), SAI_NULL_OBJECT_ID);

  saiManagerTable->portManager().programIsolationGroup(
      PortID(1), std::string(kGroupName));
  EXPECT_EQ(
      getPortIsolationGroup(PortID(1)), handle->isolationGroup->adapterKey());
  // Binding one port must not bind another.
  EXPECT_EQ(getPortIsolationGroup(PortID(2)), SAI_NULL_OBJECT_ID);

  saiManagerTable->portManager().programIsolationGroup(PortID(1), std::nullopt);
  EXPECT_EQ(getPortIsolationGroup(PortID(1)), SAI_NULL_OBJECT_ID);
}

// A port may be bound to a group it is itself a member of.
TEST_F(IsolationGroupManagerTest, bindPortThatIsAlsoAMember) {
  auto group = makeIsolationGroup(kGroupName, {1, 2});
  saiManagerTable->isolationGroupManager().addIsolationGroup(group);
  auto handle =
      saiManagerTable->isolationGroupManager().getIsolationGroupHandle(
          kGroupName);

  saiManagerTable->portManager().programIsolationGroup(
      PortID(1), std::string(kGroupName));
  EXPECT_EQ(
      getPortIsolationGroup(PortID(1)), handle->isolationGroup->adapterKey());
  EXPECT_EQ(
      getMemberPortOids(handle->isolationGroup->adapterKey()),
      portOids({1, 2}));
}

// One group bound to several ports, which is the intended usage.
TEST_F(IsolationGroupManagerTest, bindMultiplePortsToOneGroup) {
  auto group = makeIsolationGroup(kGroupName, {1, 2, 3});
  saiManagerTable->isolationGroupManager().addIsolationGroup(group);
  auto handle =
      saiManagerTable->isolationGroupManager().getIsolationGroupHandle(
          kGroupName);
  auto groupOid = handle->isolationGroup->adapterKey();

  saiManagerTable->portManager().programIsolationGroup(
      PortID(1), std::string(kGroupName));
  saiManagerTable->portManager().programIsolationGroup(
      PortID(2), std::string(kGroupName));
  EXPECT_EQ(getPortIsolationGroup(PortID(1)), groupOid);
  EXPECT_EQ(getPortIsolationGroup(PortID(2)), groupOid);
  EXPECT_EQ(getPortIsolationGroup(PortID(3)), SAI_NULL_OBJECT_ID);
}

TEST_F(IsolationGroupManagerTest, bindToUnknownGroupThrows) {
  EXPECT_THROW(
      saiManagerTable->portManager().programIsolationGroup(
          PortID(1), std::string("noSuchGroup")),
      FbossError);
}

// Teardown must leave no port pointing at a group that is about to go away.
TEST_F(IsolationGroupManagerTest, clearIsolationGroupsUnbindsPorts) {
  auto group = makeIsolationGroup(kGroupName, {1, 2});
  saiManagerTable->isolationGroupManager().addIsolationGroup(group);
  saiManagerTable->portManager().programIsolationGroup(
      PortID(1), std::string(kGroupName));
  saiManagerTable->portManager().programIsolationGroup(
      PortID(2), std::string(kGroupName));

  saiManagerTable->portManager().clearIsolationGroups();
  EXPECT_EQ(getPortIsolationGroup(PortID(1)), SAI_NULL_OBJECT_ID);
  EXPECT_EQ(getPortIsolationGroup(PortID(2)), SAI_NULL_OBJECT_ID);
}

// Moving to a group that already exists binds it directly, never passing
// through unbound.
TEST_F(IsolationGroupManagerTest, moveToExistingGroupBindsDirectly) {
  auto& groupManager = saiManagerTable->isolationGroupManager();
  groupManager.addIsolationGroup(makeIsolationGroup("groupA", {2}));
  groupManager.addIsolationGroup(makeIsolationGroup("groupB", {3}));
  saiManagerTable->portManager().programIsolationGroup(
      PortID(1), std::string("groupA"));

  saiManagerTable->portManager().unbindIsolationGroup(
      makeSwPort(PortID(1), "groupA"), makeSwPort(PortID(1), "groupB"));
  EXPECT_EQ(
      getPortIsolationGroup(PortID(1)),
      groupManager.getIsolationGroupHandle("groupB")
          ->isolationGroup->adapterKey());
}

// Moving to a group that does not exist yet unbinds; the bind pass binds it
// once the group has been created.
TEST_F(IsolationGroupManagerTest, moveToNewGroupUnbinds) {
  auto& groupManager = saiManagerTable->isolationGroupManager();
  groupManager.addIsolationGroup(makeIsolationGroup("groupA", {2}));
  saiManagerTable->portManager().programIsolationGroup(
      PortID(1), std::string("groupA"));

  saiManagerTable->portManager().unbindIsolationGroup(
      makeSwPort(PortID(1), "groupA"), makeSwPort(PortID(1), "groupB"));
  EXPECT_EQ(getPortIsolationGroup(PortID(1)), SAI_NULL_OBJECT_ID);
}

// A port being removed releases its group, so the group can be removed in the
// same delta.
TEST_F(IsolationGroupManagerTest, unbindRemovedPort) {
  auto& groupManager = saiManagerTable->isolationGroupManager();
  auto group = makeIsolationGroup(kGroupName, {2});
  groupManager.addIsolationGroup(group);
  saiManagerTable->portManager().programIsolationGroup(
      PortID(1), std::string(kGroupName));

  saiManagerTable->portManager().unbindRemovedPortIsolationGroup(
      makeSwPort(PortID(1), std::string(kGroupName)));
  EXPECT_EQ(getPortIsolationGroup(PortID(1)), SAI_NULL_OBJECT_ID);
  groupManager.removeIsolationGroup(group);
  EXPECT_EQ(groupManager.getIsolationGroupHandleIf(kGroupName), nullptr);
}

// A member port being removed leaves its groups first; the later membership
// change that also drops it must not trip over the missing member.
TEST_F(IsolationGroupManagerTest, removePortFromGroups) {
  auto& groupManager = saiManagerTable->isolationGroupManager();
  auto oldGroup = makeIsolationGroup(kGroupName, {2, 3});
  groupManager.addIsolationGroup(oldGroup);
  auto groupId = groupManager.getIsolationGroupHandle(kGroupName)
                     ->isolationGroup->adapterKey();

  groupManager.removePortFromGroups(makeSwPort(PortID(2), std::nullopt));
  EXPECT_EQ(getMemberPortOids(groupId), portOids({3}));

  groupManager.changeIsolationGroup(
      oldGroup, makeIsolationGroup(kGroupName, {3}));
  EXPECT_EQ(getMemberPortOids(groupId), portOids({3}));
}
