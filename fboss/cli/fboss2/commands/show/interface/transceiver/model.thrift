package "facebook.com/fboss/cli"

namespace cpp2 facebook.fboss.cli

include "fboss/qsfp_service/if/transceiver.thrift"

struct TransceiverDetailEntry {
  1: string name;
  2: list<string> interfaces;
  3: transceiver.TcvrState tcvrState;
  4: transceiver.TcvrStats tcvrStats;
}

struct ShowInterfaceTransceiverModel {
  1: list<TransceiverDetailEntry> entries;
  // Also show interrupt flags and alarm thresholds.
  2: bool verbose;
}
