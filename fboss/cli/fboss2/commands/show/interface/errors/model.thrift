package "facebook.com/fboss/cli"

namespace cpp2 facebook.fboss.cli

struct InterfaceErrorsModel {
  1: list<ErrorCounters> error_counters;
}

// inputDiscards split into drops by ACL rules and all other ingress drops.
struct InputDiscardSplit {
  1: i64 aclDiscards;
  2: i64 otherDiscards;
}

// Packets per second, averaged over the last 60 seconds.
struct InputDiscardRates {
  1: i64 discards;
  // Unset when the switch does not report ACL drops for the port.
  2: optional i64 aclDiscards;
  3: optional i64 otherDiscards;
}

struct ErrorCounters {
  1: string interfaceName;
  2: i64 inputErrors;
  3: i64 inputDiscards;
  4: i64 outputErrors;
  5: i64 outputDiscards;
  // Unset when the switch does not report ACL drops for the port.
  6: optional InputDiscardSplit inputDiscardSplit;
  // Unset when the agent's rate counters could not be read.
  7: optional InputDiscardRates inputDiscardRates;
}
