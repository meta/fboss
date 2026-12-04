namespace cpp2 facebook.fboss.platform.sensor_config
namespace go neteng.fboss.platform.sensor_config
namespace py neteng.fboss.platform.sensor_config
namespace py3 neteng.fboss.platform.sensor_config
namespace py.asyncio neteng.fboss.platform.asyncio.sensor_config

include "thrift/annotation/hack.thrift"
include "thrift/annotation/thrift.thrift"

@hack.NamePrefix{prefix = "NetengFbossPlatformSensorConfig_"}
@hack.LegacyOmitPrefixInNameString
@thrift.AllowLegacyMissingUris
package;

// `SensorType` :  SensorType represents the type of sensor being measured.
//  For Power, should be Watt (W)
//  For Voltage, should be Volt (V)
//  For Current, should be Ampere (A)
//  For Temperature, should be celsius (C)
//  For Fan, should be RPM
//  For PWM, should be Percent(%)
//  For Status, should be Boolean
@hack.Attributes{
  attributes = [
    "Oncalls('fboss_platform')",
    "JSEnum(shape('flow_enum' => false))",
    "GraphQLEnum('XFBSensorType')",
    "SelfDescriptive",
    "RelayFlowEnum",
  ],
}
enum SensorType {
  POWER = 0,
  VOLTAGE = 1,
  CURRENT = 2,
  TEMPERATURE = 3,
  FAN = 4,
  PWM = 5,
  STATUS = 6,
}

// `Threshold`: defined the various threshold below for various sensors
//
// `maxAlarmVal`: Threshold where if sensor value goes above it,
//                then an alarm should be triggered
//
// `minAlarmVal`: Threshold where if sensor value goes below it,
//                then an alarm should be triggered
//
// `upperCriticalVal`: Threshold where if sensor value goes above it, then both
//                     an alarm and self-healing remediation logic should kick
//                     in
//
// `lowerCriticalVal`: Threshold where if sensor value goes below it, then both
//                     an alarm and self-healing remediation logic should kick
//                     in
struct Thresholds {
  3: optional double maxAlarmVal;
  4: optional double minAlarmVal;
  5: optional double upperCriticalVal;
  6: optional double lowerCriticalVal;
}

// `PmSensor`: Describes a sensor in PmUnit.
//
// `name`: Name of the sensor. This isn't neccessarily same as PmUnitScopedName in PM config.
//
// `sysfsPath`: Sensor's sysfs path in /run/devmap/. E.g /run/devmap/sensors/MCB_SENSOR1/...
//
// `thresholds`: Manufacture provided threshold values
//
// `compute`: Compute method, same format and calculation approach as lm_sensor, e.g. @*0.1
//
// `type`: See SensorType definition above.
struct PmSensor {
  1: string name;
  2: string sysfsPath;
  3: optional Thresholds thresholds;
  4: optional string compute;
  5: SensorType type;
}

// `VersionedPmSensor`: Describes a set of sensors which would exist in Platforms with
// minimum productionState, productionSubState and respinVariantIndicator.
//
// `sensors`: A set of sensors belong to this version. They're mutually exclusive from other versions.
// If there're any carry-over sensors in the other versions, they must be redefined in that version.
//
// `productionState`: Production State (EEPROM V6 Type 8).
//
// `productionSubState`: Production Sub-State (EEPROM V6 Type 9).
//
// `respinVariantIndicator`: Re-Spin/Variant Indicator (EEPROM V6 Type 10).
//
// `productName`: Optional EEPROM Product Name to match against. When set,
// this VersionedPmSensor only applies if the hardware's EEPROM Product Name
// matches this value. Enables vendor-specific thresholds (e.g., different
// PSU vendors on the same platform).
struct VersionedPmSensor {
  1: list<PmSensor> sensors;
  2: i16 productionState;
  3: i16 productionSubState;
  4: i16 respinVariantIndicator;
  5: optional string productName;
}

// `PmUnitSensors`: Describes every sensor in PmUnit.
//
// `slotPath`: Refers to the location of slot in the platform.
//
// `pmUnitName`: Name of the PmUnit.
//
// `sensors`: List of common pmSensor across respins. See above PmSensor definition.
//
// `versionedSensors`: List of versionedPmSensors for specific respin.
// See above VersionedPmSensor definition.
struct PmUnitSensors {
  1: string slotPath;
  2: string pmUnitName;
  3: list<PmSensor> sensors;
  4: list<VersionedPmSensor> versionedSensors;
}

// `AsicCommand`: Describes the command to get sensor data from Switch ASIC.
//
// `sensorName`: Name of the sensor.
//
// `cmd`: Command to get sensor data from ASIC.
//
// `sensorType`: See SensorType definition above.
struct AsicCommand {
  1: string sensorName;
  2: string cmd;
  3: SensorType sensorType;
}

// `PerSlotPowerConfig`: Describes power consumption of individual slots.
// This is used for PSU/PEM/HSC/PWRBRK which are useful to monitor individually.
//
// `name`: Unique name of the power component
//         (e.g., PSU1, PSU2, PEM1, PEM2, HSC1, HSC2, PWRBRK1, PWRBRK2).
//
// `powerSensorName`: Name of the power sensor if available. This should be set
//                    if the component has a direct power measurement sensor.
//
// `voltageSensorName`: Name of the voltage sensor. This should be set if no
//                      direct power sensor is available and power needs to be
//                      calculated from voltage and current.
//
// `currentSensorName`: Name of the current sensor. This should be set if no
//                      direct power sensor is available and power needs to be
//                      calculated from voltage and current.
//
// `slotPath`: Optional platform_manager slot path for this PSU/PEM/HSC/PWRBRK
//             (e.g. "/PSU_SLOT@0"). When set, sensor_service uses it for
//             presence lookups and ConfigValidator enforces every
//             referenced sensor lives at the same path. When unset on a
//             PSU/PEM slot, sensor_service logs a warning and skips
//             presence counting for that slot.
struct PerSlotPowerConfig {
  1: string name;
  2: optional string powerSensorName;
  3: optional string voltageSensorName;
  4: optional string currentSensorName;
  5: optional string slotPath;
}

// `PowerConfig`: Consolidates all power-related configurations.
//
// `perSlotPowerConfigs`: List of per-slot power configurations
//                        for PSU/PEM/HSC/PWRBRK.
//
// `otherPowerSensorNames`: List of other power sensor names that are not part
//                          of per-slot configurations (e.g., FANx power sensors).
//
// `powerDelta`: A fixed wattage value that is added to the total power consumption.
//               Example: some switches have standby power consumption that is not
//               measured by sensors. In this case, we can add a fixed value to
//               the total power consumption.
//
// `inputVoltageSensors`: List of input voltage sensor names. Only sensors
//     that directly reflect input voltage coming into the switch from
//     external power source. The purpose is to monitor external voltage
//     being supplied to the switch.
//
// `dcVoltageMin`: Minimum expected DC voltage (default 9V, covers 12V PEM).
//                 Sensor config JSON can override if needed.
//
// `dcVoltageMax`: Maximum expected DC voltage (default 64V, covers 48V PSU).
//                 Sensor config JSON can override if needed.
//
// `acVoltageMin`: Minimum expected AC voltage (default 90V).
//                 Sensor config JSON can override if needed.
//
// `acVoltageMax`: Maximum expected AC voltage (default 305V).
//                 Sensor config JSON can override if needed.
struct PowerConfig {
  1: list<PerSlotPowerConfig> perSlotPowerConfigs;
  2: list<string> otherPowerSensorNames;
  3: double powerDelta;
  4: list<string> inputVoltageSensors;
  5: i32 dcVoltageMin = 9;
  6: i32 dcVoltageMax = 64;
  7: i32 acVoltageMin = 90;
  8: i32 acVoltageMax = 305;
  // Minimum PSU/PEM count expected for AC and DC respectively. Drives
  // the psu.unexpected_num_present_psu alert; not published when 0
  // (ConfigValidator warns on PSU/PEM platforms leaving both at 0).
  // HSC and PWRBRK slots are excluded — not field-replaceable.
  9: i32 minAcPsuCount = 0;
  10: i32 minDcPsuCount = 0;
}

// `TemperatureConfig`: Describes temperature of components.
//
// `name`: Unique name of the component (e.g., ASIC, ASIC1).
//
// `temperatureSensorNames`: List of temperature sensors for this component.
//                           The maximum value among these sensors will be used
//                           to determine the overall temperature.
struct TemperatureConfig {
  1: string name;
  2: list<string> temperatureSensorNames;
}

// The configuration for sensor mapping.
//
// `loggedSensorNames`: Names of sensors whose polled values must be written to
// the sensor_service log file on every poll cycle, in addition to the usual
// ODS/fb303 publication.
//
// Motivation (SEV S649086): some CPLD status/alarm registers are read-clear —
// the very act of reading them to publish to ODS clears them in hardware. ODS
// aggregation and down-sampling can then drop the transient value before it is
// ever observed, so an abnormal event leaves no durable trace. Emitting the raw
// polled value to the log file on each cycle guarantees every sample is captured
// for offline debugging, independent of ODS retention.
//
// Each name must reference a sensor that exists on every hardware version of
// this platform — i.e. a base sensor, an asicCommand sensor, or a versioned
// sensor present in every versionedSensors entry (ConfigValidator enforces
// this). An empty list disables the feature.
struct SensorConfig {
  1: string platformName;
  6: list<PmUnitSensors> pmUnitSensorsList;
  7: optional AsicCommand asicCommand;
  11: PowerConfig powerConfig;
  12: list<TemperatureConfig> temperatureConfigs;
  13: list<string> loggedSensorNames;
}
