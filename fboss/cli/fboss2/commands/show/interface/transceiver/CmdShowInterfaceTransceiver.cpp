// (c) Meta Platforms, Inc. and affiliates. Confidential and proprietary.

#include "fboss/cli/fboss2/commands/show/interface/transceiver/CmdShowInterfaceTransceiver.h"
#include "fboss/cli/fboss2/CmdHandler.cpp"

#include <fmt/chrono.h>
#include <fmt/format.h>
#include <folly/String.h>
#include <thrift/lib/cpp/util/EnumUtils.h>
#include <algorithm>
#include <ctime>
#include <functional>
#include <set>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

#include "fboss/cli/fboss2/utils/TransceiverUtils.h"
#include "fboss/qsfp_service/if/gen-cpp2/QsfpService.h"

namespace facebook::fboss {

namespace {

using apache::thrift::util::enumNameSafe;

// Mirrors the layout of wedge_qsfp_util's per-lane tables.
constexpr int kLaneLabelWidth = 22;
constexpr int kLaneValueWidth = 12;

void printLine(std::ostream& out, const std::string& line) {
  out << folly::rtrimWhitespace(line) << "\n";
}

std::string flag(bool value) {
  return value ? "1" : "0";
}

template <typename T, typename Getter>
std::vector<std::string> laneValues(const std::vector<T>& lanes, Getter get) {
  std::vector<std::string> values;
  values.reserve(lanes.size());
  for (const auto& lane : lanes) {
    values.push_back(get(lane));
  }
  return values;
}

class LaneTable {
 public:
  LaneTable(std::string title, std::vector<std::string> columns)
      : title_(std::move(title)), columns_(std::move(columns)) {}

  LaneTable(std::string title, size_t numLanes) : title_(std::move(title)) {
    for (size_t lane = 1; lane <= numLanes; ++lane) {
      columns_.push_back(fmt::format("Lane {}", lane));
    }
  }

  void addRow(std::string label, std::vector<std::string> values) {
    rows_.emplace_back(std::move(label), std::move(values));
  }

  void print(std::ostream& out) const {
    if (columns_.empty() || rows_.empty()) {
      return;
    }
    auto line = fmt::format("  {:<{}}", title_, kLaneLabelWidth + 2);
    for (const auto& column : columns_) {
      line += fmt::format(" {:<{}}", column, kLaneValueWidth);
    }
    printLine(out, line);
    for (const auto& [label, values] : rows_) {
      line = fmt::format("    {:<{}}", label, kLaneLabelWidth);
      for (const auto& value : values) {
        line += fmt::format(" {:<{}}", value, kLaneValueWidth);
      }
      printLine(out, line);
    }
  }

 private:
  std::string title_;
  std::vector<std::string> columns_;
  std::vector<std::pair<std::string, std::vector<std::string>>> rows_;
};

// Adds a row only if the first lane reports the signal, assuming every lane
// reports the same set of signals.
template <typename T, typename Field>
void addOptionalFlagRow(
    LaneTable& table,
    const std::vector<T>& lanes,
    const std::string& label,
    Field field) {
  if (!field(lanes.front()).has_value()) {
    return;
  }
  table.addRow(label, laneValues(lanes, [&](const T& lane) {
                 return flag(field(lane).value_or(false));
               }));
}

template <typename T, typename Field>
void addOptionalIntRow(
    LaneTable& table,
    const std::vector<T>& lanes,
    const std::string& label,
    Field field,
    bool hex = false) {
  if (!field(lanes.front()).has_value()) {
    return;
  }
  table.addRow(label, laneValues(lanes, [&](const T& lane) {
                 auto value = field(lane).value_or(0);
                 return hex ? fmt::format("{:#x}", value)
                            : fmt::format("{}", value);
               }));
}

std::string localTime(int64_t seconds) {
  std::time_t t = seconds;
  std::tm tm{};
  localtime_r(&t, &tm);
  return fmt::format("{:%a %b %e %H:%M:%S %Y}", tm);
}

void printManagementInterface(
    std::ostream& out,
    const TcvrState& tcvrState,
    const std::string& indent) {
  if (auto mgmtInterface = tcvrState.transceiverManagementInterface()) {
    out << indent
        << "Transceiver Management Interface: " << enumNameSafe(*mgmtInterface)
        << "\n";
  }
}

void printModuleMediaInterface(
    std::ostream& out,
    const TcvrState& tcvrState,
    const std::string& indent) {
  if (auto media = tcvrState.moduleMediaInterface()) {
    out << indent << "Module Media Interface: " << enumNameSafe(*media) << "\n";
  }
}

void printCurrentMediaInterface(std::ostream& out, const TcvrState& tcvrState) {
  if (auto settings = tcvrState.settings()) {
    if (auto mediaInterface = settings->mediaInterface();
        mediaInterface && !mediaInterface->empty()) {
      out << "  Current Media Interface: "
          << utils::mediaInterfaceName(*mediaInterface->front().media())
          << "\n";
    }
  }
}

void printStateMachineState(std::ostream& out, const TcvrState& tcvrState) {
  if (auto state = tcvrState.stateMachineState()) {
    out << "    StateMachine State: " << enumNameSafe(*state) << "\n";
  }
}

void printHostLaneSignals(
    std::ostream& out,
    const std::vector<HostLaneSignals>& signals) {
  if (signals.empty()) {
    return;
  }
  LaneTable table("Host Lane Signals:", signals.size());
  addOptionalFlagRow(table, signals, "Tx LOS", [](const auto& s) {
    return s.txLos().to_optional();
  });
  addOptionalFlagRow(table, signals, "Tx LOL", [](const auto& s) {
    return s.txLol().to_optional();
  });
  addOptionalFlagRow(table, signals, "Tx Adaptive Eq Fault", [](const auto& s) {
    return s.txAdaptEqFault().to_optional();
  });
  addOptionalFlagRow(table, signals, "Datapath de-init", [](const auto& s) {
    return s.dataPathDeInit().to_optional();
  });
  addOptionalFlagRow(table, signals, "Mode Mismatch", [](const auto& s) {
    return s.modeMismatch().to_optional();
  });
  if (signals.front().cmisLaneState()) {
    table.addRow("Lane state", laneValues(signals, [](const auto& s) {
                   if (auto state = s.cmisLaneState()) {
                     return enumNameSafe(*state).substr(0, kLaneValueWidth);
                   }
                   return std::string("-");
                 }));
  }
  table.print(out);
}

void printMediaLaneSignals(
    std::ostream& out,
    const std::vector<MediaLaneSignals>& signals) {
  if (signals.empty()) {
    return;
  }
  LaneTable table("Media Lane Signals:", signals.size());
  addOptionalFlagRow(table, signals, "Rx LOS", [](const auto& s) {
    return s.rxLos().to_optional();
  });
  addOptionalFlagRow(table, signals, "Rx LOL", [](const auto& s) {
    return s.rxLol().to_optional();
  });
  addOptionalFlagRow(table, signals, "Tx Fault", [](const auto& s) {
    return s.txFault().to_optional();
  });
  addOptionalFlagRow(table, signals, "Mode Mismatch", [](const auto& s) {
    return s.modeMismatch().to_optional();
  });
  table.print(out);
}

void printHostLaneSettings(
    std::ostream& out,
    const std::vector<HostLaneSettings>& settings) {
  if (settings.empty()) {
    return;
  }
  LaneTable table("Host Lane Settings:", settings.size());
  addOptionalIntRow(
      table,
      settings,
      "Tx Input Equalization",
      [](const auto& s) { return s.txInputEqualization().to_optional(); },
      /*hex=*/true);
  addOptionalIntRow(
      table,
      settings,
      "Rx Output Emphasis",
      [](const auto& s) { return s.rxOutputEmphasis().to_optional(); },
      /*hex=*/true);
  addOptionalIntRow(table, settings, "Rx Out Precursor", [](const auto& s) {
    return s.rxOutputPreCursor().to_optional();
  });
  addOptionalIntRow(table, settings, "Rx Out Postcursor", [](const auto& s) {
    return s.rxOutputPostCursor().to_optional();
  });
  addOptionalIntRow(table, settings, "Rx Out Amplitude", [](const auto& s) {
    return s.rxOutputAmplitude().to_optional();
  });
  addOptionalFlagRow(table, settings, "Rx Output Disable", [](const auto& s) {
    return s.rxOutput().to_optional();
  });
  addOptionalFlagRow(table, settings, "Rx Squelch Disable", [](const auto& s) {
    return s.rxSquelch().to_optional();
  });
  addOptionalIntRow(table, settings, "Current AppSel", [](const auto& s) {
    return s.currentAppSel().to_optional();
  });
  table.print(out);
}

void printMediaLaneSettings(
    std::ostream& out,
    const std::vector<MediaLaneSettings>& settings) {
  if (settings.empty()) {
    return;
  }
  LaneTable table("Media Lane Settings:", settings.size());
  addOptionalFlagRow(table, settings, "Tx Disable", [](const auto& s) {
    return s.txDisable().to_optional();
  });
  addOptionalFlagRow(table, settings, "Tx Squelch Disable", [](const auto& s) {
    return s.txSquelch().to_optional();
  });
  addOptionalFlagRow(table, settings, "Tx Adaptive Eq Ctrl", [](const auto& s) {
    return s.txAdaptiveEqControl().to_optional();
  });
  addOptionalFlagRow(table, settings, "Tx Forced Squelch", [](const auto& s) {
    return s.txSquelchForce().to_optional();
  });
  table.print(out);
}

void printSignalsAndSettings(std::ostream& out, const TcvrState& tcvrState) {
  if (auto hostSignals = tcvrState.hostLaneSignals()) {
    printHostLaneSignals(out, *hostSignals);
  }
  if (auto mediaSignals = tcvrState.mediaLaneSignals()) {
    printMediaLaneSignals(out, *mediaSignals);
  }
  if (auto settings = tcvrState.settings()) {
    if (auto hostSettings = settings->hostLaneSettings()) {
      printHostLaneSettings(out, *hostSettings);
    }
    if (auto mediaSettings = settings->mediaLaneSettings()) {
      printMediaLaneSettings(out, *mediaSettings);
    }
  }
}

void printDomMonitors(std::ostream& out, const TcvrStats& tcvrStats) {
  const auto& channels = *tcvrStats.channels();
  if (!channels.empty()) {
    LaneTable table("Lane Dom Monitors:", channels.size());
    auto addSensorRow = [&](const std::string& label, auto sensor) {
      table.addRow(label, laneValues(channels, [&](const Channel& channel) {
                     if (auto value = sensor(*channel.sensors())) {
                       return fmt::format("{:.2f}", *value);
                     }
                     return std::string("-");
                   }));
    };
    const auto& first = *channels.front().sensors();
    addSensorRow("Tx Pwr (mW)", [](const ChannelSensors& s) {
      return std::optional<double>(*s.txPwr()->value());
    });
    if (first.txPwrdBm()) {
      addSensorRow("Tx Pwr (dBm)", [](const ChannelSensors& s) {
        return s.txPwrdBm() ? std::optional<double>(*s.txPwrdBm()->value())
                            : std::nullopt;
      });
    }
    addSensorRow("Rx Pwr (mW)", [](const ChannelSensors& s) {
      return std::optional<double>(*s.rxPwr()->value());
    });
    if (first.rxPwrdBm()) {
      addSensorRow("Rx Pwr (dBm)", [](const ChannelSensors& s) {
        return s.rxPwrdBm() ? std::optional<double>(*s.rxPwrdBm()->value())
                            : std::nullopt;
      });
    }
    addSensorRow("Tx Bias (mA)", [](const ChannelSensors& s) {
      return std::optional<double>(*s.txBias()->value());
    });
    if (first.rxSnr()) {
      addSensorRow("Rx SNR", [](const ChannelSensors& s) {
        return s.rxSnr() ? std::optional<double>(*s.rxSnr()->value())
                         : std::nullopt;
      });
    }
    table.print(out);
  }
  if (auto sensors = tcvrStats.sensor()) {
    out << "  Global DOM Monitors:\n";
    out << fmt::format(
        "    Temperature: {:.2f} C\n", *sensors->temp()->value());
    out << fmt::format(
        "    Supply Voltage: {:.2f} V\n", *sensors->vcc()->value());
  }
  if (auto margin = tcvrStats.dspTempMargin()) {
    out << fmt::format("    DSP Temperature Margin: {:.2f} C\n", *margin);
  }
  if (auto margin = tcvrStats.laserTempMargin()) {
    out << fmt::format("    Laser Temperature Margin: {:.2f} C\n", *margin);
  }
}

std::string latchedValue(const std::optional<bool>& latched) {
  return latched.has_value() ? flag(*latched) : "-";
}

// Datapath latches are per port rather than per lane, so the columns are the
// transceiver's ports. A port shows "-" for an alarm it doesn't support.
void printDatapathLatchedAlarms(std::ostream& out, const TcvrState& tcvrState) {
  const auto& flagsByPort = tcvrState.portNameToDatapathLatchedFlags();
  if (!flagsByPort || flagsByPort->empty()) {
    return;
  }
  std::vector<std::string> ports;
  for (const auto& [port, _] : *flagsByPort) {
    ports.push_back(port);
  }
  std::sort(ports.begin(), ports.end(), utils::comparePortName);

  LaneTable table("Datapath Latched Alarms:", ports);
  auto addRow =
      [&](const std::string& label,
          std::function<std::optional<bool>(const DatapathLatchedFlags&)>
              field) {
        table.addRow(label, laneValues(ports, [&](const std::string& port) {
                       return latchedValue(field(flagsByPort->at(port)));
                     }));
      };
  addRow("Tx Loss of Alignment", [](const auto& f) {
    return f.txLossOfAlignmentLatched().to_optional();
  });
  addRow("Tx Remote Fault", [](const auto& f) {
    return f.txRemoteFaultLatched().to_optional();
  });
  addRow("Tx Local Fault", [](const auto& f) {
    return f.txLocalFaultLatched().to_optional();
  });
  addRow("Rx Loss of Alignment", [](const auto& f) {
    return f.rxLossOfAlignmentLatched().to_optional();
  });
  addRow("Rx Remote Fault", [](const auto& f) {
    return f.rxRemoteFaultLatched().to_optional();
  });
  addRow("Rx Local Fault", [](const auto& f) {
    return f.rxLocalFaultLatched().to_optional();
  });
  addRow("Tx PCS Alarm", [](const auto& f) {
    return f.txPcsAlarmLatched().to_optional();
  });
  addRow("Rx PCS Alarm", [](const auto& f) {
    return f.rxPcsAlarmLatched().to_optional();
  });
  table.print(out);
}

void printVendorInfo(std::ostream& out, const TcvrState& tcvrState) {
  if (auto vendor = tcvrState.vendor()) {
    out << "  Vendor Info:\n";
    out << "    Vendor: " << *vendor->name() << "\n";
    out << "    Vendor PN: " << *vendor->partNumber() << "\n";
    out << "    Vendor Rev: " << *vendor->rev() << "\n";
    out << "    Vendor SN: " << *vendor->serialNumber() << "\n";
    out << "    Date Code: " << *vendor->dateCode() << "\n";
  }
}

void printCableInfo(std::ostream& out, const Cable& cable) {
  out << "  Cable Settings:\n";
  auto printLength = [&](const char* label, const auto& length) {
    if (length) {
      out << fmt::format("    Length ({}): {} m\n", label, *length);
    }
  };
  printLength("SMF", cable.singleMode());
  printLength("OM5", cable.om5());
  printLength("OM4", cable.om4());
  printLength("OM3", cable.om3());
  printLength("OM2", cable.om2());
  printLength("OM1", cable.om1());
  printLength("Copper", cable.copper());
  if (auto length = cable.length()) {
    out << fmt::format("    Length (Copper dM): {:.1f} m\n", *length);
  }
  if (auto gauge = cable.gauge()) {
    out << fmt::format("    DAC Cable Gauge: {}\n", *gauge);
  }
}

void printEepromChecksum(std::ostream& out, const TcvrState& tcvrState) {
  out << "  EEPROM Checksum: "
      << (*tcvrState.eepromCsumValid() ? "Valid" : "Invalid") << "\n";
}

void printTimeCollected(std::ostream& out, const TcvrState& tcvrState) {
  if (auto timeCollected = *tcvrState.timeCollected()) {
    out << "  Time collected: " << localTime(timeCollected) << "\n";
  }
}

void printGlobalInterruptFlags(
    std::ostream& out,
    const GlobalSensors& sensors) {
  auto monitors = [](const Sensor& sensor) {
    int value = 0;
    if (auto flags = sensor.flags()) {
      value = (*flags->alarm()->high() << 3) | (*flags->alarm()->low() << 2) |
          (*flags->warn()->high() << 1) | *flags->warn()->low();
    }
    return value;
  };
  out << "  Global Interrupt Flags:\n";
  out << fmt::format("    Temp: {:#04x}\n", monitors(*sensors.temp()));
  out << fmt::format("    Vcc: {:#04x}\n", monitors(*sensors.vcc()));
}

void printLaneInterruptFlags(
    std::ostream& out,
    const std::vector<Channel>& channels) {
  if (channels.empty()) {
    return;
  }
  LaneTable table("Lane Interrupts:", channels.size());
  using SensorGetter = std::function<const Sensor&(const ChannelSensors&)>;
  using FlagGetter = std::function<bool(const FlagLevels&)>;
  const std::vector<std::pair<std::string, SensorGetter>> sensors = {
      {"Tx Pwr",
       [](const ChannelSensors& s) -> const Sensor& { return *s.txPwr(); }},
      {"Tx Bias",
       [](const ChannelSensors& s) -> const Sensor& { return *s.txBias(); }},
      {"Rx Pwr",
       [](const ChannelSensors& s) -> const Sensor& { return *s.rxPwr(); }},
  };
  const std::vector<std::pair<std::string, FlagGetter>> levels = {
      {"High Alarm", [](const FlagLevels& f) { return *f.alarm()->high(); }},
      {"High Warn", [](const FlagLevels& f) { return *f.warn()->high(); }},
      {"Low Alarm", [](const FlagLevels& f) { return *f.alarm()->low(); }},
      {"Low Warn", [](const FlagLevels& f) { return *f.warn()->low(); }},
  };
  for (const auto& [sensorName, sensor] : sensors) {
    for (const auto& [levelName, level] : levels) {
      table.addRow(
          fmt::format("{} {}", sensorName, levelName),
          laneValues(channels, [&](const Channel& channel) {
            const auto& flags = sensor(*channel.sensors()).flags();
            return flags ? flag(level(*flags)) : std::string("-");
          }));
    }
  }
  table.print(out);
}

void printThresholds(std::ostream& out, const AlarmThreshold& thresholds) {
  out << "  Thresholds:\n";
  auto printLevels = [&](const char* monitor, const ThresholdLevels& levels) {
    const std::vector<std::pair<const char*, double>> rows = {
        {"High Alarm", *levels.alarm()->high()},
        {"High Warning", *levels.warn()->high()},
        {"Low Warning", *levels.warn()->low()},
        {"Low Alarm", *levels.alarm()->low()},
    };
    for (const auto& [name, value] : rows) {
      out << fmt::format("    {:<15} {:<14} {:.2f}\n", monitor, name, value);
    }
  };
  printLevels("Temp (C)", *thresholds.temp());
  printLevels("Vcc (V)", *thresholds.vcc());
  printLevels("Rx Power (mW)", *thresholds.rxPwr());
  printLevels("Tx Power (mW)", *thresholds.txPwr());
  printLevels("Tx Bias (mA)", *thresholds.txBias());
}

void printVerboseInfo(
    std::ostream& out,
    const TcvrState& tcvrState,
    const TcvrStats& tcvrStats) {
  if (auto sensors = tcvrStats.sensor()) {
    printGlobalInterruptFlags(out, *sensors);
  }
  printLaneInterruptFlags(out, *tcvrStats.channels());
  if (auto thresholds = tcvrState.thresholds()) {
    printThresholds(out, *thresholds);
  }
}

void printTunableLaserStatus(std::ostream& out, const TcvrState& tcvrState) {
  if (auto laser = tcvrState.tunableLaserStatus()) {
    out << "  Laser Tuning Status: " << enumNameSafe(*laser->tuningStatus())
        << "\n";
    out << "  Laser Wavelength Lock Status: "
        << enumNameSafe(*laser->wavelengthLockingStatus()) << "\n";
    out << fmt::format(
        "  Laser Status Flags Byte: {:#04x}\n", *laser->laserStatusFlagsByte());
    out << fmt::format(
        "  Laser Frequency (MHz): {}\n", *laser->laserFrequencyMhz());
  }
}

void printLanePrecoding(std::ostream& out, const TcvrState& tcvrState) {
  const auto& support = *tcvrState.diagCapability()->precodingSupport();
  if (!*support.line() && !*support.system()) {
    return;
  }

  constexpr int kNumLanes = 8;
  LaneTable table("Lane Precoding:", kNumLanes);
  auto addRows = [&](const auto& portLanes,
                     bool supported,
                     std::string txLabel,
                     std::string rxLabel,
                     auto txEnabled,
                     auto rxEnabled) {
    std::vector<std::string> tx(kNumLanes, "N/A");
    std::vector<std::string> rx(kNumLanes, "N/A");
    if (auto settings = tcvrState.settings(); supported && settings &&
        settings->precodingOperationalState() &&
        settings->precodingOperationalState()->portPrecodingMap()) {
      for (const auto& [port, state] :
           *settings->precodingOperationalState()->portPrecodingMap()) {
        const auto lanes = portLanes.find(port);
        if (lanes == portLanes.end() || !state.tcvrPrecoding()) {
          continue;
        }
        for (int lane : lanes->second) {
          if (lane >= 0 && lane < kNumLanes) {
            tx[lane] = flag(txEnabled(*state.tcvrPrecoding()));
            rx[lane] = flag(rxEnabled(*state.tcvrPrecoding()));
          }
        }
      }
    }
    table.addRow(std::move(txLabel), std::move(tx));
    table.addRow(std::move(rxLabel), std::move(rx));
  };
  addRows(
      *tcvrState.portNameToMediaLanes(),
      *support.line(),
      "Media Tx (to fiber)",
      "Media Rx (from fiber)",
      [](const auto& state) { return *state.lineTx(); },
      [](const auto& state) { return *state.lineRx(); });
  addRows(
      *tcvrState.portNameToHostLanes(),
      *support.system(),
      "Host Tx (to ASIC)",
      "Host Rx (from ASIC)",
      [](const auto& state) { return *state.systemTx(); },
      [](const auto& state) { return *state.systemRx(); });
  table.print(out);
}

void printCmisDetail(
    std::ostream& out,
    const TcvrState& tcvrState,
    const TcvrStats& tcvrStats,
    bool verbose) {
  const auto& moduleStatus = tcvrState.status();

  printManagementInterface(out, tcvrState, "  ");
  if (moduleStatus && moduleStatus->cmisModuleState()) {
    out << "  Module State: " << enumNameSafe(*moduleStatus->cmisModuleState())
        << "\n";
  }
  printStateMachineState(out, tcvrState);
  printModuleMediaInterface(out, tcvrState, "  ");
  printCurrentMediaInterface(out, tcvrState);
  if (auto settings = tcvrState.settings()) {
    out << "  Power Control: " << enumNameSafe(*settings->powerControl())
        << "\n";
  }

  if (moduleStatus) {
    if (auto fwStatus = moduleStatus->fwStatus()) {
      if (auto version = fwStatus->version()) {
        out << "  FW Version: " << *version << "\n";
      }
      if (auto buildNumber = fwStatus->buildNumber()) {
        out << "  FW Build Number: " << *buildNumber << "\n";
      }
      if (auto fwFault = fwStatus->fwFault()) {
        out << fmt::format("  Firmware fault: {:#x}\n", *fwFault);
      }
    }
    if (auto modeMismatch = moduleStatus->modeMismatchFlag()) {
      out << "  Mode Mismatch Flag: " << flag(*modeMismatch) << "\n";
    }
    if (auto dspMargin = moduleStatus->dspTempNegativeMarginFlag()) {
      out << "  DSP Temp Negative Margin Flag: " << flag(*dspMargin) << "\n";
    }
    if (auto laserMargin = moduleStatus->laserTempNegativeMarginFlag()) {
      out << "  Laser Temp Negative Margin Flag: " << flag(*laserMargin)
          << "\n";
    }
  }

  if (verbose) {
    printVerboseInfo(out, tcvrState, tcvrStats);
  }
  printEepromChecksum(out, tcvrState);
  printSignalsAndSettings(out, tcvrState);
  printLanePrecoding(out, tcvrState);
  printDomMonitors(out, tcvrStats);
  printDatapathLatchedAlarms(out, tcvrState);
  printVendorInfo(out, tcvrState);
  printTunableLaserStatus(out, tcvrState);
  printTimeCollected(out, tcvrState);
}

void printSffDetail(
    std::ostream& out,
    const TcvrState& tcvrState,
    const TcvrStats& tcvrStats,
    bool verbose) {
  out << "  Module Status:\n";
  if (auto identifier = tcvrState.identifier()) {
    out << "    Transceiver Identifier: " << enumNameSafe(*identifier) << "\n";
  }
  if (auto status = tcvrState.status()) {
    out << "    InterruptL: " << flag(status->interruptL().value_or(false))
        << "\n";
    out << "    Data_Not_Ready: "
        << flag(status->dataNotReady().value_or(false)) << "\n";
  }
  printModuleMediaInterface(out, tcvrState, "    ");
  if (auto ext = tcvrState.extendedSpecificationComplianceCode()) {
    out << "    Extended Specification Compliance Code: " << enumNameSafe(*ext)
        << "\n";
  }
  printStateMachineState(out, tcvrState);
  printManagementInterface(out, tcvrState, "    ");
  printSignalsAndSettings(out, tcvrState);
  printDomMonitors(out, tcvrStats);
  if (verbose) {
    printVerboseInfo(out, tcvrState, tcvrStats);
  }
  printVendorInfo(out, tcvrState);
  if (auto cable = tcvrState.cable()) {
    printCableInfo(out, *cable);
  }
  printEepromChecksum(out, tcvrState);
  if (auto settings = tcvrState.settings()) {
    out << "  Module Control:\n";
    out << "    Rate Select: " << enumNameSafe(*settings->rateSelect()) << "\n";
    out << "    Rate Select Setting: "
        << enumNameSafe(*settings->rateSelectSetting()) << "\n";
    out << "    CDR support:  TX: " << enumNameSafe(*settings->cdrTx())
        << "\tRX: " << enumNameSafe(*settings->cdrRx()) << "\n";
    out << "    Power Measurement: "
        << enumNameSafe(*settings->powerMeasurement()) << "\n";
    out << "    Power Control: " << enumNameSafe(*settings->powerControl())
        << "\n";
  }
  printTimeCollected(out, tcvrState);
}

void printSff8472Detail(
    std::ostream& out,
    const TcvrState& tcvrState,
    const TcvrStats& tcvrStats) {
  out << "  Module Status:\n";
  if (auto identifier = tcvrState.identifier()) {
    out << "    Transceiver Identifier: " << enumNameSafe(*identifier) << "\n";
  }
  printStateMachineState(out, tcvrState);
  printManagementInterface(out, tcvrState, "    ");
  printModuleMediaInterface(out, tcvrState, "    ");
  printCurrentMediaInterface(out, tcvrState);
  printSignalsAndSettings(out, tcvrState);
  printDomMonitors(out, tcvrStats);
  printVendorInfo(out, tcvrState);
  printTimeCollected(out, tcvrState);
}

} // namespace

std::string_view CmdShowInterfaceTransceiverTraits::description() {
  return "Displays the transceiver details qsfp_service has cached, in the same layout as wedge_qsfp_util: module and "
         "state machine state, media interface, firmware, per-lane host and media signals and settings, per-lane DOM "
         "monitors, the C-CMIS datapath latched alarms of each port, vendor info and tunable laser status. Latched "
         "alarms cover the interval since the previous qsfp_service refresh, and \"-\" means the module doesn't "
         "support that alarm. With no interfaces given, it shows every present transceiver; with interfaces, it shows "
         "the transceivers they belong to. Use \"show interface transceiver verbose\" to add interrupt flags and alarm "
         "thresholds.";
}

CmdShowInterfaceTransceiver::RetType CmdShowInterfaceTransceiver::createModel(
    const std::map<int, TransceiverInfo>& transceiverInfo,
    const std::vector<std::string>& queriedIfs,
    bool verbose) {
  const std::unordered_set<std::string> queriedIfSet(
      queriedIfs.begin(), queriedIfs.end());

  RetType model;
  model.verbose() = verbose;
  for (const auto& [_, tcvrInfo] : transceiverInfo) {
    const auto& tcvrState = *tcvrInfo.tcvrState();
    if (!*tcvrState.present()) {
      continue;
    }
    if (!queriedIfSet.empty() &&
        std::none_of(
            tcvrState.interfaces()->begin(),
            tcvrState.interfaces()->end(),
            [&](const auto& intf) { return queriedIfSet.contains(intf); })) {
      continue;
    }
    std::vector<std::string> ports;
    for (const auto& [portName, _] : *tcvrState.portNameToHostLanes()) {
      ports.push_back(portName);
    }
    std::sort(ports.begin(), ports.end(), utils::comparePortName);
    cli::TransceiverDetailEntry entry;
    entry.name() = *tcvrState.tcvrName();
    entry.interfaces() = std::move(ports);
    entry.tcvrState() = tcvrState;
    entry.tcvrStats() = *tcvrInfo.tcvrStats();
    model.entries()->push_back(std::move(entry));
  }
  return model;
}

CmdShowInterfaceTransceiver::RetType
CmdShowInterfaceTransceiver::queryTransceivers(
    const HostInfo& hostInfo,
    const utils::PortList& queriedIfs,
    bool verbose) {
  std::map<int, TransceiverInfo> transceiverInfo;
  auto qsfpClient =
      utils::createClient<apache::thrift::Client<QsfpService>>(hostInfo);
  qsfpClient->sync_getTransceiverInfo(transceiverInfo, {});
  return createModel(transceiverInfo, queriedIfs.data(), verbose);
}

CmdShowInterfaceTransceiver::RetType CmdShowInterfaceTransceiver::queryClient(
    const HostInfo& hostInfo,
    const utils::PortList& queriedIfs) {
  return queryTransceivers(hostInfo, queriedIfs, /*verbose=*/false);
}

void CmdShowInterfaceTransceiver::printModel(
    const RetType& model,
    std::ostream& out) {
  if (model.entries()->empty()) {
    out << "No transceivers found\n";
    return;
  }
  bool first = true;
  for (const auto& entry : *model.entries()) {
    if (!first) {
      out << "\n";
    }
    first = false;
    const auto& interfaces = *entry.interfaces();
    out << *entry.name() << "  Interfaces: "
        << (interfaces.empty() ? "none" : folly::join(", ", interfaces))
        << "\n";

    const auto& tcvrState = *entry.tcvrState();
    const auto& tcvrStats = *entry.tcvrStats();
    auto mgmtInterface = tcvrState.transceiverManagementInterface();
    if (!mgmtInterface) {
      out << "  Management interface unknown\n";
      continue;
    }
    switch (*mgmtInterface) {
      case TransceiverManagementInterface::SFF:
        printSffDetail(out, tcvrState, tcvrStats, *model.verbose());
        break;
      case TransceiverManagementInterface::SFF8472:
        printSff8472Detail(out, tcvrState, tcvrStats);
        break;
      default:
        printCmisDetail(out, tcvrState, tcvrStats, *model.verbose());
        break;
    }
  }
}

void CmdShowInterfaceTransceiver::printOutput(
    const RetType& model,
    std::ostream& out) {
  printModel(model, out);
}

CmdShowInterfaceTransceiver::RetType
CmdShowInterfaceTransceiver::sampleModel() {
  TcvrState tcvrState;
  tcvrState.present() = true;
  tcvrState.tcvrName() = "eth1/9";
  tcvrState.transceiverManagementInterface() =
      TransceiverManagementInterface::CMIS;
  tcvrState.stateMachineState() =
      TransceiverStateMachineState::TRANSCEIVER_PROGRAMMED;
  tcvrState.moduleMediaInterface() = MediaInterfaceCode::FR4_200G;
  tcvrState.eepromCsumValid() = true;
  ModuleStatus status;
  status.cmisModuleState() = CmisModuleState::READY;
  tcvrState.status() = status;
  TransceiverSettings settings;
  settings.powerControl() = PowerControlState::HIGH_POWER_OVERRIDE;
  std::vector<MediaLaneSettings> mediaLaneSettings(4);
  for (int lane = 0; lane < 4; ++lane) {
    mediaLaneSettings[lane].lane() = lane;
    mediaLaneSettings[lane].txDisable() = false;
  }
  settings.mediaLaneSettings() = mediaLaneSettings;
  tcvrState.settings() = settings;
  std::vector<MediaLaneSignals> mediaLaneSignals(4);
  for (int lane = 0; lane < 4; ++lane) {
    mediaLaneSignals[lane].lane() = lane;
    mediaLaneSignals[lane].rxLos() = false;
    mediaLaneSignals[lane].rxLol() = false;
  }
  tcvrState.mediaLaneSignals() = mediaLaneSignals;
  Vendor vendor;
  vendor.name() = "VENDOR";
  vendor.partNumber() = "PN-200G-FR4";
  vendor.rev() = "A";
  vendor.serialNumber() = "SN0001";
  vendor.dateCode() = "260101";
  tcvrState.vendor() = vendor;

  TcvrStats tcvrStats;
  for (int lane = 0; lane < 4; ++lane) {
    Channel channel;
    channel.channel() = lane;
    channel.sensors()->txPwr()->value() = 1.2;
    channel.sensors()->rxPwr()->value() = 1.1;
    channel.sensors()->txBias()->value() = 45.5;
    tcvrStats.channels()->push_back(channel);
  }
  GlobalSensors sensors;
  sensors.temp()->value() = 41.5;
  sensors.vcc()->value() = 3.29;
  tcvrStats.sensor() = sensors;

  cli::TransceiverDetailEntry entry;
  entry.name() = "eth1/9";
  entry.interfaces() = {"eth1/9/1", "eth1/9/5"};
  entry.tcvrState() = tcvrState;
  entry.tcvrStats() = tcvrStats;

  RetType model;
  model.entries() = {entry};
  return model;
}

// Template instantiations
template void CmdHandler<
    CmdShowInterfaceTransceiver,
    CmdShowInterfaceTransceiverTraits>::run();
template const ValidFilterMapType CmdHandler<
    CmdShowInterfaceTransceiver,
    CmdShowInterfaceTransceiverTraits>::getValidFilters();

} // namespace facebook::fboss
