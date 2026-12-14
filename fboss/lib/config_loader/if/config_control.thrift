package "facebook.com/fboss/config"

namespace cpp2 facebook.fboss.config

struct ConfigProvenance {
  1: map<string, string> tags = {};
}

struct LoadedConfigFile {
  1: string path;

  // Fingerprint of the exact contents of the latest confirmed config file.
  2: string fingerprint;

  // Tags from the optional .provenance sidecar the producer publishes
  // alongside the resolved config file.
  3: optional ConfigProvenance provenance;

  // True when the other fields describe the last confirmed file and
  // the daemon can no longer verify which values are active.
  4: bool uncertain = false;
}

struct LoadedConfigInfo {
  1: map<string, LoadedConfigFile> configs;
}

struct ReloadConfigRequest {
  // Named reload operation. Omit for the daemon's default config set.
  1: optional string target;
}

enum ReloadConfigStatus {
  APPLIED = 1,
  ALREADY_MATCHES = 2,
  RESTART_REQUIRED = 3,
  FAILED = 4,
}

struct ReloadConfigResult {
  1: ReloadConfigStatus status;

  2: optional string reason;

  // Full daemon report from this reload, even for a single target.
  // ALREADY_MATCHES includes file metadata for the confirmed candidate.
  3: LoadedConfigInfo loaded;
}

struct GetLoadedConfigResponse {
  1: LoadedConfigInfo loaded;
}

service ConfigControl {
  ReloadConfigResult reloadConfigWithResult(1: ReloadConfigRequest request);
  GetLoadedConfigResponse getLoadedConfig();
}
