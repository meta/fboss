package "facebook.com/fboss/cli"

namespace cpp2 facebook.fboss.cli

include "fboss/qsfp_service/if/transceiver.thrift"

// Capabilities of one transceiver, shown either for a queried interface (name
// is the interface) or for the whole transceiver (name is the transceiver and
// interfaces lists its programmed ports).
struct TransceiverCapabilitiesEntry {
  1: string name;
  2: i32 transceiverId;
  3: transceiver.DiagsCapability diagsCapability;
  4: optional list<string> interfaces;
}

struct ShowInterfaceTransceiverCapabilitiesModel {
  1: list<TransceiverCapabilitiesEntry> entries;
}
