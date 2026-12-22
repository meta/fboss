// Copyright (c) Meta Platforms, Inc. and affiliates.

#include <gtest/gtest.h>

#include <sstream>
#include <string>

#include <folly/json/dynamic.h>

#include "fboss/cli/fboss2/commands/show/interface/transceiver/CmdShowInterfaceTransceiver.h"
#include "fboss/cli/fboss2/commands/show/interface/transceiver/TransceiverLimits.h"
#include "fboss/cli/fboss2/commands/show/interface/transceiver/verbose/CmdShowInterfaceTransceiverVerbose.h"
#include "fboss/cli/fboss2/test/CmdHandlerTestBase.h"

namespace facebook::fboss {

namespace {

TransceiverInfo makeTransceiverInfo(
    const std::string& tcvrName,
    bool present,
    const std::vector<std::string>& programmedPorts,
    const std::vector<std::string>& interfaces) {
  TransceiverInfo info;
  info.tcvrState()->tcvrName() = tcvrName;
  info.tcvrState()->present() = present;
  for (const auto& port : programmedPorts) {
    info.tcvrState()->portNameToHostLanes()[port] = {0};
  }
  info.tcvrState()->interfaces() =
      std::set<std::string>(interfaces.begin(), interfaces.end());
  return info;
}

std::vector<std::string> entryNames(
    const cli::ShowInterfaceTransceiverModel& model) {
  std::vector<std::string> names;
  for (const auto& entry : *model.entries()) {
    names.push_back(*entry.name());
  }
  return names;
}

Sensor sensor(double value) {
  Sensor s;
  s.value() = value;
  return s;
}

// A two-lane CMIS module with one port that latched Rx Local Fault and doesn't
// support Rx Loss of Alignment or PCS alarms.
cli::TransceiverDetailEntry makeCmisEntry() {
  TcvrState state;
  state.present() = true;
  state.tcvrName() = "eth1/9";
  state.transceiverManagementInterface() = TransceiverManagementInterface::CMIS;
  state.stateMachineState() = TransceiverStateMachineState::ACTIVE;
  state.moduleMediaInterface() = MediaInterfaceCode::ZR_800G;
  state.eepromCsumValid() = true;

  ModuleStatus status;
  status.cmisModuleState() = CmisModuleState::READY;
  FirmwareStatus fwStatus;
  fwStatus.version() = "10.40";
  fwStatus.buildNumber() = 15;
  status.fwStatus() = fwStatus;
  state.status() = status;

  TransceiverSettings settings;
  settings.powerControl() = PowerControlState::HIGH_POWER_OVERRIDE;
  std::vector<HostLaneSettings> hostSettings(2);
  for (int lane = 0; lane < 2; ++lane) {
    hostSettings[lane].lane() = lane;
    hostSettings[lane].rxOutputPreCursor() = lane + 1;
  }
  settings.hostLaneSettings() = hostSettings;
  state.settings() = settings;

  std::vector<HostLaneSignals> hostSignals(2);
  for (int lane = 0; lane < 2; ++lane) {
    hostSignals[lane].lane() = lane;
    hostSignals[lane].txLos() = lane == 1;
    hostSignals[lane].cmisLaneState() = CmisLaneState::ACTIVATED;
  }
  state.hostLaneSignals() = hostSignals;

  DatapathLatchedFlags latched;
  latched.txLossOfAlignmentLatched() = false;
  latched.txRemoteFaultLatched() = false;
  latched.txLocalFaultLatched() = false;
  latched.rxRemoteFaultLatched() = false;
  latched.rxLocalFaultLatched() = true;
  state.portNameToDatapathLatchedFlags() = {{"eth1/9/1", latched}};

  Vendor vendor;
  vendor.name() = "VENDOR";
  vendor.partNumber() = "PN";
  vendor.rev() = "01";
  vendor.serialNumber() = "SN";
  vendor.dateCode() = "260101";
  state.vendor() = vendor;

  TunableLaserStatus laser;
  laser.tuningStatus() = LaserStatusBitMask::LASER_TUNE_NOT_IN_PROGRESS;
  laser.wavelengthLockingStatus() = LaserStatusBitMask::WAVELENGTH_LOCKED;
  laser.laserStatusFlagsByte() = 0;
  laser.laserFrequencyMhz() = 193100000;
  state.tunableLaserStatus() = laser;

  TcvrStats stats;
  Channel channel;
  channel.channel() = 0;
  channel.sensors()->txPwr() = sensor(0.64);
  channel.sensors()->rxPwr() = sensor(0.61);
  channel.sensors()->txBias() = sensor(186.7);
  channel.sensors()->rxSnr() = sensor(15.12);
  stats.channels()->push_back(channel);
  GlobalSensors globalSensors;
  globalSensors.temp() = sensor(53.79);
  globalSensors.vcc() = sensor(3.24);
  stats.sensor() = globalSensors;

  cli::TransceiverDetailEntry entry;
  entry.name() = "eth1/9";
  entry.interfaces() = {"eth1/9/1"};
  entry.tcvrState() = state;
  entry.tcvrStats() = stats;
  return entry;
}

std::string key(auto enumValue) {
  return std::to_string(static_cast<int>(enumValue));
}

folly::dynamic thresholds(double rxPowerMinDbm) {
  return folly::dynamic::object("rx_power_min_dbm", rxPowerMinDbm)(
      "rx_power_max_dbm", 4.0);
}

// FR4_200G has a pluggable and an on-board entry, and MINIPHOTON_OBO modules
// are on board.
folly::dynamic linkParametersMap() {
  return folly::dynamic::object(
      "module_connections",
      folly::dynamic::object(
          key(TransceiverModuleIdentifier::MINIPHOTON_OBO), 2))(
      "thresholds",
      folly::dynamic::object(
          key(MediaInterfaceCode::FR4_200G),
          folly::dynamic::object("1", thresholds(-7.0))(
              "2", thresholds(-8.0))));
}

TcvrState tcvrState(
    MediaInterfaceCode media,
    TransceiverModuleIdentifier identifier) {
  TcvrState state;
  state.moduleMediaInterface() = media;
  state.identifier() = identifier;
  return state;
}

cli::TransceiverLimits rxPowerLimits(double minDbm, double maxDbm) {
  cli::TransceiverLimits limits;
  limits.rxPowerMinDbm() = minDbm;
  limits.rxPowerMaxDbm() = maxDbm;
  return limits;
}

constexpr auto kRed = "\033[1;31m";
constexpr auto kGreen = "\033[32m";
constexpr auto kReset = "\033[0m";

std::string red(const std::string& text) {
  return kRed + text + kReset;
}

std::string green(const std::string& text) {
  return kGreen + text + kReset;
}

} // namespace

class CmdShowInterfaceTransceiverTestFixture : public CmdHandlerTestBase {
 public:
  void SetUp() override {
    CmdHandlerTestBase::SetUp();
    transceiverInfo_[8] = makeTransceiverInfo(
        "eth1/9", true, {"eth1/9/1"}, {"eth1/9/1", "eth1/9/3"});
    transceiverInfo_[9] = makeTransceiverInfo(
        "eth1/10",
        true,
        {"eth1/10/5", "eth1/10/1"},
        {"eth1/10/1", "eth1/10/5"});
    // Present but with no programmed ports
    transceiverInfo_[1] = makeTransceiverInfo("eth1/2", true, {}, {"eth1/2/1"});
    // Not present, so never shown
    transceiverInfo_[3] =
        makeTransceiverInfo("eth1/4", false, {"eth1/4/1"}, {"eth1/4/1"});
  }

 protected:
  std::map<int, TransceiverInfo> transceiverInfo_;
};

TEST_F(CmdShowInterfaceTransceiverTestFixture, wikiDocHooks) {
  EXPECT_FALSE(CmdShowInterfaceTransceiverTraits::description().empty());
  EXPECT_FALSE(CmdShowInterfaceTransceiver::sampleModel().entries()->empty());
  EXPECT_FALSE(CmdShowInterfaceTransceiverVerboseTraits::description().empty());
  EXPECT_TRUE(*CmdShowInterfaceTransceiverVerbose::sampleModel().verbose());
}

TEST_F(
    CmdShowInterfaceTransceiverTestFixture,
    defaultShowsPresentTransceivers) {
  auto model = CmdShowInterfaceTransceiver::createModel(
      transceiverInfo_, {}, /*verbose=*/false);

  EXPECT_EQ(
      entryNames(model),
      std::vector<std::string>({"eth1/2", "eth1/9", "eth1/10"}));
  const auto& entries = *model.entries();
  EXPECT_EQ(*entries[0].interfaces(), std::vector<std::string>());
  EXPECT_EQ(*entries[1].interfaces(), std::vector<std::string>({"eth1/9/1"}));
  EXPECT_EQ(
      *entries[2].interfaces(),
      std::vector<std::string>({"eth1/10/1", "eth1/10/5"}));
  EXPECT_FALSE(*model.verbose());
}

// Queried interfaces select their transceivers, each shown once, including
// interfaces that aren't currently programmed.
TEST_F(CmdShowInterfaceTransceiverTestFixture, queriedInterfaces) {
  auto model = CmdShowInterfaceTransceiver::createModel(
      transceiverInfo_,
      {"eth1/9/3", "eth1/4/1", "eth1/10/1", "eth1/10/5"},
      /*verbose=*/true);

  EXPECT_EQ(entryNames(model), std::vector<std::string>({"eth1/9", "eth1/10"}));
  EXPECT_TRUE(*model.verbose());
}

TEST_F(CmdShowInterfaceTransceiverTestFixture, printCmis) {
  cli::ShowInterfaceTransceiverModel model;
  model.entries() = {makeCmisEntry()};

  std::stringstream ss;
  CmdShowInterfaceTransceiver::printModel(model, ss);

  std::string expected =
      "eth1/9  Interfaces: eth1/9/1\n"
      "  Transceiver Management Interface: CMIS\n"
      "  Module State: READY\n"
      "    StateMachine State: ACTIVE\n"
      "  Module Media Interface: ZR_800G\n"
      "  Power Control: HIGH_POWER_OVERRIDE\n"
      "  FW Version: 10.40\n"
      "  FW Build Number: 15\n"
      "  EEPROM Checksum: Valid\n"
      "  Host Lane Signals:       Lane 1       Lane 2\n"
      "    Tx LOS                 0            1\n"
      "    Lane state             ACTIVATED    ACTIVATED\n"
      "  Host Lane Settings:      Lane 1       Lane 2\n"
      "    Rx Out Precursor       1            2\n"
      "  Lane Dom Monitors:       Lane 1\n"
      "    Tx Pwr (mW)            0.64\n"
      "    Rx Pwr (mW)            0.61\n"
      "    Tx Bias (mA)           186.70\n"
      "    Rx SNR                 15.12\n"
      "  Global DOM Monitors:\n"
      "    Temperature: 53.79 C\n"
      "    Supply Voltage: 3.24 V\n"
      "  Datapath Latched Alarms: eth1/9/1\n"
      "    Tx Loss of Alignment   0\n"
      "    Tx Remote Fault        0\n"
      "    Tx Local Fault         0\n"
      "    Rx Loss of Alignment   -\n"
      "    Rx Remote Fault        0\n"
      "    Rx Local Fault         1\n"
      "    Tx PCS Alarm           -\n"
      "    Rx PCS Alarm           -\n"
      "  Vendor Info:\n"
      "    Vendor: VENDOR\n"
      "    Vendor PN: PN\n"
      "    Vendor Rev: 01\n"
      "    Vendor SN: SN\n"
      "    Date Code: 260101\n"
      "  Laser Tuning Status: LASER_TUNE_NOT_IN_PROGRESS\n"
      "  Laser Wavelength Lock Status: WAVELENGTH_LOCKED\n"
      "  Laser Status Flags Byte: 0x00\n"
      "  Laser Frequency (MHz): 193100000\n";
  EXPECT_EQ(ss.str(), expected);
}

TEST_F(CmdShowInterfaceTransceiverTestFixture, printCmisLanePrecoding) {
  auto entry = makeCmisEntry();
  auto& state = *entry.tcvrState();
  state.diagCapability()->precodingSupport()->line() = true;
  state.portNameToMediaLanes() = {{"eth1/9/1", {0, 2}}};
  link::PrecodingState precoding;
  precoding.lineTx() = true;
  state.settings()
      ->precodingOperationalState()
      .ensure()
      .portPrecodingMap()
      .ensure()["eth1/9/1"]
      .tcvrPrecoding() = precoding;
  cli::ShowInterfaceTransceiverModel model;
  model.entries() = {entry};

  std::stringstream ss;
  CmdShowInterfaceTransceiver::printModel(model, ss);

  const auto output = ss.str();
  EXPECT_NE(output.find("Lane Precoding:"), std::string::npos);
  EXPECT_NE(
      output.find("Media Tx (to fiber)    1            N/A          1"),
      std::string::npos);
  EXPECT_NE(
      output.find("Media Rx (from fiber)  0            N/A          0"),
      std::string::npos);
  EXPECT_NE(
      output.find("Host Tx (to ASIC)      N/A          N/A"),
      std::string::npos);
}

// Verbose adds interrupt flags and thresholds before the EEPROM checksum.
TEST_F(CmdShowInterfaceTransceiverTestFixture, printCmisVerbose) {
  auto entry = makeCmisEntry();
  FlagLevels flags;
  flags.alarm()->high() = true;
  entry.tcvrStats()->channels()[0].sensors()->txBias()->flags() = flags;
  entry.tcvrStats()->sensor()->temp()->flags() = flags;
  cli::ShowInterfaceTransceiverModel model;
  model.entries() = {entry};
  model.verbose() = true;

  std::stringstream ss;
  CmdShowInterfaceTransceiver::printModel(model, ss);
  auto output = ss.str();

  EXPECT_NE(
      output.find(
          "  Global Interrupt Flags:\n"
          "    Temp: 0x08\n"
          "    Vcc: 0x00\n"
          "  Lane Interrupts:         Lane 1\n"
          "    Tx Pwr High Alarm      -\n"),
      std::string::npos);
  EXPECT_NE(
      output.find(
          "    Tx Bias High Alarm     1\n"
          "    Tx Bias High Warn      0\n"),
      std::string::npos);
  EXPECT_LT(
      output.find("Lane Interrupts:"), output.find("EEPROM Checksum: Valid"));
}

TEST_F(
    CmdShowInterfaceTransceiverTestFixture,
    printUnknownManagementInterface) {
  cli::TransceiverDetailEntry entry;
  entry.name() = "eth1/2";
  cli::ShowInterfaceTransceiverModel model;
  model.entries() = {entry};

  std::stringstream ss;
  CmdShowInterfaceTransceiver::printModel(model, ss);
  EXPECT_EQ(
      ss.str(), "eth1/2  Interfaces: none\n  Management interface unknown\n");
}

TEST_F(CmdShowInterfaceTransceiverTestFixture, printEmpty) {
  std::stringstream ss;
  CmdShowInterfaceTransceiver::printModel({}, ss);
  EXPECT_EQ(ss.str(), "No transceivers found\n");
}

TEST(TransceiverLimitsTest, pluggableByDefault) {
  const auto limits = selectTransceiverLimits(
      linkParametersMap(),
      tcvrState(
          MediaInterfaceCode::FR4_200G, TransceiverModuleIdentifier::QSFP_DD));
  EXPECT_EQ(limits, rxPowerLimits(-7.0, 4.0));
}

TEST(TransceiverLimitsTest, onBoardModule) {
  const auto limits = selectTransceiverLimits(
      linkParametersMap(),
      tcvrState(
          MediaInterfaceCode::FR4_200G,
          TransceiverModuleIdentifier::MINIPHOTON_OBO));
  EXPECT_EQ(limits, rxPowerLimits(-8.0, 4.0));
}

TEST(TransceiverLimitsTest, lowestConnectionWhenPluggableUnlisted) {
  const folly::dynamic config = folly::dynamic::object(
      "thresholds",
      folly::dynamic::object(
          key(MediaInterfaceCode::FR4_400G),
          folly::dynamic::object("3", thresholds(-9.0))(
              "2", thresholds(-8.0))));
  const auto limits = selectTransceiverLimits(
      config,
      tcvrState(
          MediaInterfaceCode::FR4_400G, TransceiverModuleIdentifier::QSFP_DD));
  EXPECT_EQ(limits, rxPowerLimits(-8.0, 4.0));
}

TEST(TransceiverLimitsTest, unlistedMediaHasNoLimits) {
  const auto limits = selectTransceiverLimits(
      linkParametersMap(),
      tcvrState(
          MediaInterfaceCode::CR8_400G, TransceiverModuleIdentifier::QSFP_DD));
  EXPECT_EQ(limits, std::nullopt);
}

TEST(TransceiverLimitsTest, unreadableConfigHasNoLimits) {
  const auto limits = selectTransceiverLimits(
      nullptr,
      tcvrState(
          MediaInterfaceCode::FR4_200G, TransceiverModuleIdentifier::QSFP_DD));
  EXPECT_EQ(limits, std::nullopt);
}

TEST(TransceiverLimitsTest, compiledInThresholds) {
  const auto lookup = loadTransceiverLimits();
  EXPECT_NE(
      lookup(tcvrState(
          MediaInterfaceCode::FR4_200G, TransceiverModuleIdentifier::QSFP_DD)),
      std::nullopt);
}

TEST_F(CmdShowInterfaceTransceiverTestFixture, createModelAddsLimits) {
  const auto limits = rxPowerLimits(-7.0, 4.0);
  auto model = CmdShowInterfaceTransceiver::createModel(
      transceiverInfo_,
      {"eth1/9/1"},
      /*verbose=*/false,
      [&](const TcvrState&) { return limits; });
  ASSERT_EQ(model.entries()->size(), 1);
  EXPECT_EQ(model.entries()->front().limits(), limits);
}

TEST_F(CmdShowInterfaceTransceiverTestFixture, printCmisColor) {
  auto entry = makeCmisEntry();
  // 0.61 mW is -2.1 dBm, below the minimum.
  entry.limits() = rxPowerLimits(-2.0, 4.0);
  entry.limits()->temperatureMaxC() = 75.0;
  entry.tcvrState()->hostLaneSignals()->at(1).cmisLaneState() =
      CmisLaneState::DEACTIVATED;
  entry.tcvrState()->hostLaneSignals()->at(0).dataPathDeInit() = false;
  entry.tcvrState()->hostLaneSignals()->at(1).dataPathDeInit() = true;
  MediaLaneSettings mediaSettings;
  mediaSettings.lane() = 0;
  mediaSettings.txDisable() = true;
  entry.tcvrState()->settings()->mediaLaneSettings() = {mediaSettings};
  entry.tcvrState()->status()->cmisModuleState() = CmisModuleState::LOW_POWER;
  entry.tcvrState()->status()->fwStatus()->fwFault() = 2;
  entry.tcvrState()->eepromCsumValid() = false;
  entry.tcvrState()->tunableLaserStatus()->wavelengthLockingStatus() =
      LaserStatusBitMask::WAVELENGTH_UNLOCKED;
  cli::ShowInterfaceTransceiverModel model;
  model.entries() = {entry};

  std::stringstream ss;
  CmdShowInterfaceTransceiver::printModel(model, ss, /*color=*/true);

  const auto output = ss.str();
  for (const auto& line : std::vector<std::string>{
           "    Tx LOS                 " + green("0") + "            " +
               red("1") + "\n",
           "    Datapath de-init       " + green("0") + "            " +
               red("1") + "\n",
           "    Lane state             " + green("ACTIVATED") + "    " +
               red("DEACTIVATED") + "\n",
           "    Tx Disable             " + red("1") + "\n",
           "  Module State: " + red("LOW_POWER") + "\n",
           "  Power Control: " + green("HIGH_POWER_OVERRIDE") + "\n",
           "  Firmware fault: " + red("0x2") + "\n",
           "  EEPROM Checksum: " + red("Invalid") + "\n",
           "  Laser Wavelength Lock Status: " + red("WAVELENGTH_UNLOCKED") +
               "\n",
           "    Tx Pwr (mW)            0.64\n",
           "    Rx Pwr (mW)            " + red("0.61") + "\n",
           "    Temperature: " + green("53.79") + " C\n",
           "    Supply Voltage: 3.24 V\n",
           "    Tx Remote Fault        " + green("0") + "\n",
           "    Rx Local Fault         " + red("1") + "\n",
       }) {
    EXPECT_NE(output.find(line), std::string::npos) << line;
  }
}

} // namespace facebook::fboss
