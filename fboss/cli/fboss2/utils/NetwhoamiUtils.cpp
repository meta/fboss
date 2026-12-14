// (c) Meta Platforms, Inc. and affiliates. Confidential and proprietary.

#include "fboss/cli/fboss2/utils/NetwhoamiUtils.h"
#include "fboss/agent/FbossError.h"
#include "neteng/netwhoami/lib/cpp/Client.h"
#include "neteng/netwhoami/lib/cpp/Recover.h"
#include "neteng/netwhoami/lib/cpp/Scope.h"

namespace facebook::fboss {

std::optional<facebook::netwhoami::NetWhoAmI> getNetWhoAmI(
    const HostInfo& hostInfo) {
  try {
    if (hostInfo.isLocalHost()) {
      return netwhoami::recoverWhoAmI();
    } else {
      auto netwhoamiClient = netwhoami::srclient();
      facebook::netwhoami::NetWhoAmI whoami;
      netwhoamiClient->sync_fetch_one(whoami, hostInfo.getName());
      return whoami;
    }
  } catch (std::exception& ex) {
    std::cerr << "Error fetching netwhoami " << ex.what() << std::endl;
    return std::nullopt;
  }
}

bool isDsfRole(Role role) {
  return role == Role::FDSW || role == Role::SDSW || role == Role::EDSW ||
      role == Role::RDSW;
}

bool isNetosNative(const HostInfo& hostInfo) {
  return isNetosNative(getNetWhoAmI(hostInfo));
}

bool isNetosNative(
    const std::optional<facebook::netwhoami::NetWhoAmI>& whoami) {
  return whoami && whoami->current().has_value() &&
      whoami->current()->os_variant() == netwhoami::OsVariant::NETOS;
}

std::vector<std::string> getRbbPlaneMembers(const std::string& rbbPlane) {
  netwhoami::ScopeField field;
  field.rbb_plane() = std::vector<std::string>{rbbPlane};
  netwhoami::ScopeTerm term;
  term.field() = std::move(field);

  std::vector<std::string> members;
  netwhoami::srclient()->sync_resolve_hosts(
      members, netwhoami::scope({{term}}));
  if (members.empty()) {
    throw FbossError("RBB plane has no members: ", rbbPlane);
  }
  return members;
}

} // namespace facebook::fboss
