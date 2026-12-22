package "facebook.com/fboss/cli"

namespace cpp2 facebook.fboss.cli

include "fboss/qsfp_service/if/transceiver.thrift"

// Pass/fail limits for one transceiver, taken from the NGT link parameter
// thresholds in configerator (neteng/ngt/link/link_parameter_thresholds).
struct TransceiverLimits {
  1: optional double txPowerMinDbm;
  2: optional double txPowerMaxDbm;
  3: optional double rxPowerMinDbm;
  4: optional double rxPowerMaxDbm;
  5: optional double txBiasMinMa;
  6: optional double mediaSnrMinDb;
  7: optional double temperatureMinC;
  8: optional double temperatureMaxC;
  9: optional double vccMinV;
  10: optional double vccMaxV;
}

struct TransceiverDetailEntry {
  1: string name;
  2: list<string> interfaces;
  3: transceiver.TcvrState tcvrState;
  4: transceiver.TcvrStats tcvrStats;
  // Unset when no thresholds apply to the transceiver or they can't be read.
  5: optional TransceiverLimits limits;
}

struct ShowInterfaceTransceiverModel {
  1: list<TransceiverDetailEntry> entries;
  // Also show interrupt flags and alarm thresholds.
  2: bool verbose;
}
