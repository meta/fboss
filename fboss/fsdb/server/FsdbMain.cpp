// Copyright 2004-present Facebook. All Rights Reserved.

#include <gflags/gflags.h>
#include "fboss/agent/FbossInit.h"
#include "fboss/fsdb/server/Server.h"
#include "fboss/lib/config_loader/ConfigControlFlag.h"
#include "fboss/lib/restart_tracker/RestartTimeTracker.h"

DEFINE_bool(memoryProfiling, false, "Whether to enable memory profiling");

DEFINE_string(
    fsdb_timestamp_dir,
    "/dev/shm/fboss",
    "The path to the dir where the timestamp files are stored");

namespace facebook::fboss::fsdb {

int fsdbMain(int argc, char** argv) {
  setVersionString();
  auto fsdbConfig = parseConfig(argc, argv);
  const bool enableConfigControl = FLAGS_fboss_enable_config_control;
  initFlagDefaults(fsdbConfig->getThrift().defaultCommandLineArgs().value());

  if (FLAGS_memoryProfiling) {
    setenv("MALLOC_CONF", "prof:true", 1); // Enable heap profile
  }
  facebook::fboss::fbossInit(argc, argv);

  startThriftServer(fsdbConfig, enableConfigControl);
  return 0;
}

} // namespace facebook::fboss::fsdb

int main(int argc, char** argv) {
  facebook::fboss::restart_time::init(
      "FLAGS_fsdb_timestamp_dir", false, "fsdb");
  facebook::fboss::restart_time::mark(
      facebook::fboss::RestartEvent::PROCESS_STARTED);

  return facebook::fboss::fsdb::fsdbMain(argc, argv);
}
