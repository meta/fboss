/*
 *  Copyright (c) 2004-present, Facebook, Inc.
 *  All rights reserved.
 *
 *  This source code is licensed under the BSD-style license found in the
 *  LICENSE file in the root directory of this source tree. An additional grant
 *  of patent rights can be found in the PATENTS file in the same directory.
 *
 */
#include "fboss/cli/fboss2/utils/CmdUtils.h"
#include "fboss/cli/fboss2/utils/CmdUtilsCommon.h"

#include "fboss/cli/fboss2/CmdGlobalOptions.h"
#include "fboss/cli/fboss2/utils/HostInfo.h"

#include <syslog.h>

namespace facebook::fboss::utils {

std::vector<std::string> getHostsInSmcTier(
    const std::string& /* parentTierName */) {
  return {};
}

const std::string getOobNameFromHost(const std::string& /* host */) {
  return "";
}

void logUsage(const CmdLogInfo& cmdLogInfo) {
  if (CmdGlobalOptions::getInstance()->getLogUsage() == "none") {
    return;
  }
  openlog("fboss2", LOG_PID, LOG_USER);
  syslog(LOG_USER | LOG_INFO, "%s", formatUsageLine(cmdLogInfo).c_str());
}

std::vector<std::string> getBgpDrainedInterafces(const HostInfo& /*hostInfo*/) {
  return {};
}

std::string getBgpSwitchDrainState(const HostInfo& /*hostInfo*/) {
  return "UNAVAILABLE";
}

std::string getPortLookupClassStr(
    const std::optional<cfg::AclLookupClassPort>& lookupClassPort,
    const std::vector<int32_t>& /* vlans */) {
  return getAclLookupClassPortStr(lookupClassPort);
}

std::vector<std::string> getPortLookupClassNames() {
  return {
      "Unconstrained", "Restricted", "Blocked", "Tenant", "Quarantine", "--"};
}

} // namespace facebook::fboss::utils
