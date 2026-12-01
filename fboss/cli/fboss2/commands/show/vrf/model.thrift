package "facebook.com/fboss/cli"

namespace cpp2 facebook.fboss.cli

struct ShowVrfModel {
  1: list<VrfEntry> vrfs;
}

struct VrfEntry {
  1: i32 vrfId;
  2: optional string name;
  3: optional i32 vni;
  4: list<string> ports;
}
