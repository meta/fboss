/*
 *  Copyright (c) 2004-present, Facebook, Inc.
 *  All rights reserved.
 *
 *  This source code is licensed under the BSD-style license found in the
 *  LICENSE file in the root directory of this source tree. An additional grant
 *  of patent rights can be found in the PATENTS file in the same directory.
 *
 */

#pragma once

#include <string_view>

#include "fboss/cli/fboss2/CmdHandler.h"
#include "fboss/cli/fboss2/commands/show/interface/CmdShowInterface.h"
#include "fboss/cli/fboss2/commands/show/interface/capabilities/gen-cpp2/model_types.h"

namespace facebook::fboss {

using utils::Table;

struct CmdShowInterfaceCapabilitiesTraits : public ReadCommandTraits {
  using Tags = CliTags<CliTag::Phy>;
  using ParentCmd = CmdShowInterface;
  static constexpr utils::ObjectArgTypeId ObjectArgTypeId =
      utils::ObjectArgTypeId::OBJECT_ARG_TYPE_ID_NONE;
  using ObjectArgType = std::monostate;
  using RetType = cli::InterfaceCapabilitiesModel;

  static std::string_view description() {
    return "Lists the port profiles each interface can run with the optics currently plugged in, one row per interface with each supported profile on its own line. Profiles the transceiver cannot support are left out. A profile name encodes speed, lane count, modulation, FEC and media; for example PROFILE_400G_4_PAM4_RS544X2N_OPTICAL is 400G over 4 PAM4 lanes with RS544 FEC on optics. Name interfaces before the command (for example 'show interface eth1/1/1 capabilities') to limit the output; with none, every interface is listed. Check this before changing an interface's speed or profile.";
  }
};

class CmdShowInterfaceCapabilities : public CmdHandler<
                                         CmdShowInterfaceCapabilities,
                                         CmdShowInterfaceCapabilitiesTraits> {
 public:
  using ObjectArgType = CmdShowInterfaceCapabilitiesTraits::ObjectArgType;
  using RetType = CmdShowInterfaceCapabilitiesTraits::RetType;

  RetType queryClient(
      const HostInfo& hostInfo,
      const std::vector<std::string>& queriedIfs);
  RetType createModel(
      const std::map<std::string, std::vector<cfg::PortProfileID>>&
          portProfiles,
      const std::vector<std::string>& queriedIfs);
  static RetType sampleModel() {
    RetType model;
    model.portProfiles() = {
        {"eth1/1/1",
         {cfg::PortProfileID::PROFILE_100G_4_NRZ_RS528_OPTICAL,
          cfg::PortProfileID::PROFILE_200G_4_PAM4_RS544X2N_OPTICAL,
          cfg::PortProfileID::PROFILE_400G_4_PAM4_RS544X2N_OPTICAL,
          cfg::PortProfileID::PROFILE_800G_8_PAM4_RS544X2N_OPTICAL}}};
    return model;
  }

  void printOutput(const RetType& model, std::ostream& out = std::cout);
};

} // namespace facebook::fboss
