// Copyright (c) Meta Platforms, Inc. and affiliates.

#pragma once

#include <string>
#include <vector>
#include "fboss/cli/fboss2/CmdHandler.h"
#include "fboss/cli/fboss2/gen-cpp2/cli_metadata_types.h"
#include "fboss/cli/fboss2/utils/CmdUtilsCommon.h"
#include "fboss/cli/fboss2/utils/HostInfo.h"

namespace facebook::fboss {

// Arguments for `config json-patch <service> <patch-file> [<level>]`.
//   <service>     which config to patch; only "agent" is supported
//   <patch-file>  path to a JSON merge patch (RFC 7396)
//   <level>       how the commit applies the change: hitless, warmboot or
//                 coldboot. Optional; coldboot when omitted, because the
//                 command cannot tell which fields need a restart and a
//                 coldboot is the only level that applies every field.
class JsonPatchArgs : public utils::BaseObjectArgType<std::string> {
 public:
  /* implicit */ JsonPatchArgs( // NOLINT(google-explicit-constructor)
      std::vector<std::string> v);

  const std::string& getPatchFile() const {
    return patchFile_;
  }

  cli::ConfigActionLevel getLevel() const {
    return level_;
  }

  // The level as the user would type it (hitless, warmboot, coldboot).
  const std::string& getLevelName() const {
    return levelName_;
  }

 private:
  std::string patchFile_;
  cli::ConfigActionLevel level_ =
      cli::ConfigActionLevel::DISRUPTIVE_SERVICE_RESTART;
  std::string levelName_;
};

struct CmdConfigJsonPatchTraits : public WriteCommandTraits {
  static void addCliArg(CLI::App& cmd, std::vector<std::string>& args) {
    cmd.add_option(
        "json_patch_args",
        args,
        "agent <patch-file> [hitless|warmboot|coldboot]\n"
        "  Merge the JSON merge patch (RFC 7396) in <patch-file> into the "
        "agent config of the current config session: objects are merged, "
        "arrays and scalars are replaced whole, null deletes an optional "
        "field.\n"
        "  The last argument is how 'config session commit' applies the "
        "change (default: coldboot).");
  }
  using ObjectArgType = JsonPatchArgs;
  using RetType = std::string;
};

class CmdConfigJsonPatch
    : public CmdHandler<CmdConfigJsonPatch, CmdConfigJsonPatchTraits> {
 public:
  using ObjectArgType = CmdConfigJsonPatchTraits::ObjectArgType;
  using RetType = CmdConfigJsonPatchTraits::RetType;

  RetType queryClient(const HostInfo& hostInfo, const ObjectArgType& args);

  void printOutput(const RetType& logMsg);
};

} // namespace facebook::fboss
