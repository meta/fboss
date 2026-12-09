---
id: debugging_without_cli
title: Debugging FBOSS Without CLI
description: Debugging FBOSS when the hardware agent is down and CLI is unavailable
keywords:
    - FBOSS
    - OSS
    - debug
    - systemd
    - journalctl
    - crash dumps
oncall: fboss_oss
sidebar_position: 5
---

# Debugging FBOSS Without CLI

This guide covers debugging FBOSS when the CLI is not available, typically when the hardware agent (`fboss_hw_agent`) is down or not responding. The [FBOSS CLI](fboss_cli.md) and [L1 debugging commands](clis_for_l1_debugging.md) require a running hardware agent. When that's not available, you'll need to use lower-level debugging tools.

## Service Status and Logs

### Checking Service Status

FBOSS services run under systemd. Check their status:

```bash
# Check all FBOSS services
systemctl status 'fboss*' 'platform_manager' 'qsfp_service' 'fsdb'

# Check specific service
systemctl status fboss_hw_agent@0

# Check if service is active
systemctl is-active fboss_sw_agent
```

### Viewing Service Logs

All FBOSS services log to journald. Use `journalctl` to view logs:

```bash
# View logs for a specific service
journalctl -u fboss_sw_agent

# Follow logs in real-time
journalctl -u fboss_hw_agent@0 -f

# View logs since last boot
journalctl -u platform_manager -b

# View logs from the last hour
journalctl -u qsfp_service --since "1 hour ago"

# View logs with priority level (err, warning, info, debug)
journalctl -u fboss_sw_agent -p err

# Combine multiple services
journalctl -u fboss_sw_agent -u fboss_hw_agent@0 -u qsfp_service

# Export logs to file
journalctl -u fboss_sw_agent --since "2 hours ago" > /tmp/fboss_sw_agent.log
```

Journald logs include detailed stack traces for crashes with systemd-coredump information, making them valuable for debugging service failures.

### Additional Log Files

FBOSS maintains several log files outside of journald:

```bash
# Boot history - shows WARM_BOOT vs COLD_BOOT events
cat /var/facebook/logs/fboss/fboss_sw_agent_boot_history.log

# Agent snapshots - detailed state snapshots
ls -lh /var/facebook/logs/fboss/fboss_sw_agent_snapshots.log
ls -lh /var/facebook/logs/fboss/fboss_hw_agent_snapshots.log

# QSFP service snapshots
ls -lh /var/facebook/logs/fboss/qsfp_service_snapshots.log
```

Boot history log format:
```plaintext
[ 2025 November 04 03:51:17 ]: Start of a WARM_BOOT, SDK version: sdk, Agent version: buildPackageVersion
[ 2025 November 04 03:52:55 ]: Start of a COLD_BOOT, SDK version: sdk, Agent version: buildPackageVersion
```

### Log Rotation

FBOSS services write to `/var/facebook/logs/fboss/` and the binaries do not rotate their own logs. The distro image ships a logrotate fragment that does it for them:

```bash
# Rotation policy
cat /etc/logrotate.d/fboss

# The distro logrotate timer applies it, raised to every 15 minutes
systemctl cat logrotate.timer
systemctl list-timers logrotate.timer

# Rotated logs are compressed into the archive directory
ls -lh /var/facebook/logs/fboss/archive/
```

Each log is capped at 100 MB live with 20 compressed generations retained. Rotation is size-driven, and because logrotate rotates a file at most once per run, the 15-minute interval is what bounds how far a busy log can overshoot its cap. At the stock daily interval a busy log would reach many GB between runs.

To see what rotation would do without changing anything, or to force a rotation immediately:

```bash
# Dry run, FBOSS logs only
logrotate -d /etc/logrotate.d/fboss

# Force a rotation now (all configured logs)
systemctl start logrotate.service
```

If you run FBOSS outside the distro image, or you modify `/etc/logrotate.d/fboss`, keep the `copytruncate` option. FBOSS services receive their log file descriptor from systemd via `StandardOutput=append:`, and the snapshot logs are opened directly by the process; neither can reopen a log file on request. Rename-based rotation therefore leaves the service writing into the renamed file while the live path disappears, and no disk space is reclaimed - the usual symptom being a filesystem that fills up even though rotation appears to be working.

### Service Dependencies

FBOSS services have dependencies. If a service fails, check its dependencies:

```bash
# Check dependency tree for a service
systemctl list-dependencies fboss_sw_agent
systemctl list-dependencies fboss_hw_agent@0

# Example: Restart services in dependency order
systemctl restart platform_manager
systemctl restart qsfp_service
systemctl restart fboss_hw_agent@0
systemctl restart fboss_sw_agent
```

## Crash Dumps and State Files

### Crash Dump Locations

When FBOSS agents crash, they dump state to specific locations:

```bash
# Crash info directory
/var/facebook/fboss/crash/

# Bad state updates that caused crashes
/var/facebook/fboss/crash/bad_update/old_state
/var/facebook/fboss/crash/bad_update/new_state

# Check for crash dumps
ls -la /var/facebook/fboss/crash/
```

### Analyzing Crash Dumps

```bash
# View crash state files
cat /var/facebook/fboss/crash/bad_update/old_state | jq .
cat /var/facebook/fboss/crash/bad_update/new_state | jq .
```

### Core Dumps

Core dumps are managed by systemd (LimitCORE=32G in service files):

```bash
# List core dumps
coredumpctl list

# Filter by FBOSS services
coredumpctl list | grep fboss

# View info about latest core
coredumpctl info

# View info for specific service
coredumpctl info fboss_sw_agent

# Extract core dump
coredumpctl dump fboss_sw_agent -o /tmp/fboss_sw_agent.core

# Debug with gdb
coredumpctl debug fboss_sw_agent
```

**Note:** Some core dumps may be marked as "inaccessible" if they were generated by root-owned processes. Use `sudo` to access them.

## Direct Hardware Access Utilities

**Important:** FBOSS utilities are located in `/opt/fboss/bin/` and are not in the default PATH. Use the full path when running these commands.

### wedge_qsfp_util - Transceiver Debugging

When `qsfp_service` is down, use `--direct-i2c` to access transceivers directly:

```bash
# Read transceiver info without qsfp_service
/opt/fboss/bin/wedge_qsfp_util eth1/1/1 --direct-i2c

# Verbose output with thresholds
/opt/fboss/bin/wedge_qsfp_util eth1/1/1 --direct-i2c --verbose

# Read specific register
/opt/fboss/bin/wedge_qsfp_util eth1/1/1 --direct-i2c --read-reg --offset 0 --length 128

# Reset transceiver
/opt/fboss/bin/wedge_qsfp_util eth1/1/1 --direct-i2c --qsfp_hard_reset
```

### weutil - EEPROM Information

```bash
# Read chassis EEPROM
/opt/fboss/bin/weutil

# List all EEPROMs
/opt/fboss/bin/weutil --list

# Read all EEPROMs
/opt/fboss/bin/weutil --all

# Read specific EEPROM
/opt/fboss/bin/weutil --eeprom SCM

# JSON output
/opt/fboss/bin/weutil --json
```

### fw_util - Firmware Versions

```bash
# Get all firmware versions
/opt/fboss/bin/fw_util --fw_action version --fw_target_name all

# Get specific component version
/opt/fboss/bin/fw_util --fw_action version --fw_target_name bios
```

### fixmyfboss - Diagnostic Tool

Automated diagnostic tool that runs various health checks:

```bash
# List available checks
/opt/fboss/bin/fixmyfboss --list-checks

# Run all checks with verbose output
/opt/fboss/bin/fixmyfboss --verbose

# Run with debug logging
/opt/fboss/bin/fixmyfboss --debug
```

Available checks include:
- MAC Address Correctness
- PCI Devices Exist
- Recent Manual Reboot Check
- Recent Kernel Panic Check
- Watchdog Did Not Stop Check
- i801 SMBUS Timeout Check

### showtech - System Information Collection

Collects comprehensive system information for troubleshooting:

```bash
# Collect all system information
/opt/fboss/bin/rma-showtech --details all

# Collect specific information (fboss, logs, sensors, etc.)
/opt/fboss/bin/rma-showtech --details fboss
/opt/fboss/bin/rma-showtech --details logs
/opt/fboss/bin/rma-showtech --details sensor

# Available options: all, fan, fanspinner, fboss, fwutil, gpio, host, i2c,
# i2cdump, logs, lspci, nvme, pem, port, powergood, psu, sensor, weutil
# Note: Some options like fwutil, i2c, i2cdump, pem, psu are disruptive
```

### SAI Diagnostic Shell

The SAI diagnostic shell provides low-level ASIC debugging capabilities. It requires the hardware agent (`fboss_hw_agent@N`) to be running.

**Note:** This is an advanced debugging tool. Commands vary by ASIC vendor (Broadcom, Tajo, etc.).

```bash
# Connect to the SAI diagnostic shell
/opt/fboss/bin/diag_shell_client

# Optionally specify host and port
/opt/fboss/bin/diag_shell_client --host ::1 --port 5931

# Provide reason for production environments
/opt/fboss/bin/diag_shell_client --reason "SEV12345"
```


### Other Diagnostic Utilities

```bash
# Rack monitoring
/opt/fboss/bin/rackmon

# Sensor service client
/opt/fboss/bin/sensor_service_client
```

## Important Runtime Files and Directories

### Configuration Files

```bash
# Agent configuration
/etc/coop/agent.conf

# QSFP service configuration
/etc/coop/qsfp.conf

# Running configuration
/var/facebook/fboss/running-agent.conf
```

### Platform Information

```bash
# Platform name
cat /var/facebook/fboss/platform_name

# FRU ID information (product name, serial, MAC addresses)
cat /var/facebook/fboss/fruid.json | jq .

# System information using dmidecode
dmidecode -s system-product-name
dmidecode -s system-serial-number
dmidecode -s system-manufacturer

# Full DMI information
dmidecode
```

Example FRUID output:
```json
{
  "Product Name": "MONTBLANC",
  "Product Serial Number": "XXXXXXXXXXXX",
  "Local MAC": "XX:XX:XX:XX:XX:XX",
  "Extended MAC Base": "XX:XX:XX:XX:XX:XX",
  "Extended MAC Address Size": "139"
}
```

### Warm Boot State

Warm boot state is stored in shared memory:

```bash
# Warm boot directory
ls -la /dev/shm/fboss/warm_boot/

# SAI adaptor state
ls -lh /dev/shm/fboss/warm_boot/sai_adaptor_state_0

# Switch state
ls -lh /dev/shm/fboss/warm_boot/switch_state_0
ls -lh /dev/shm/fboss/warm_boot/thrift_switch_state
```

### SDK Dumps

```bash
# SDK dump directories
ls -la /var/facebook/fboss/fboss_sdk_dump.*
```

## Debug Builds

### Building with Debug Symbols

Debug builds include full debug symbols and disable optimizations for easier debugging:

```bash
# Build FBOSS with Debug build type
./fboss/oss/scripts/run-getdeps.py build fboss --build-type Debug
```

For more information about the `--build-type` option and other build configurations, see [Build Type Options](../build/Building_FBOSS_on_containers.md#build-type-options).

Debug builds are located in the same output directory but with different optimization levels.

### Using Debug Builds

```bash
# Stop the service
systemctl stop fboss_sw_agent

# Run debug binary manually with verbose logging
/path/to/debug/fboss_sw_agent --minloglevel=0

# Or with gdb
gdb --args /path/to/debug/fboss_sw_agent --minloglevel=0
```

## Logging Control

FBOSS agents and tests support various logging flags to control verbosity and enable detailed debugging output.

### Agent Logging Flags

```bash
# General logging level (glog levels)
--minloglevel=0      # 0=INFO, 1=WARNING, 2=ERROR, 3=FATAL

# FBOSS-specific verbose logging
--logging DBG0       # Minimal debug logging
--logging DBG1       # Basic debug logging
--logging DBG2       # Moderate debug logging
--logging DBG5       # Detailed debug logging
--logging DBG9       # Maximum debug logging (very verbose)

# Example: Run agent with detailed logging
systemctl stop fboss_hw_agent@0
/opt/fboss/bin/fboss_hw_agent \
  --switchIndex=0 \
  --minloglevel=0 \
  --logging DBG5
```

### SAI Logging Control

For SAI-based platforms, you can enable SAI adapter logging:

```bash
# Enable SAI logging at different levels
--enable_sai_log NOTICE   # Basic SAI events
--enable_sai_log INFO     # Informational SAI messages
--enable_sai_log DEBUG    # Detailed SAI debugging (verbose)

# Combine with FBOSS logging for comprehensive debugging
/opt/fboss/bin/fboss_hw_agent \
  --switchIndex=0 \
  --minloglevel=0 \
  --logging DBG9 \
  --enable_sai_log DEBUG
```

**SAI Log Levels:**
- `CRITICAL`: Only critical errors
- `ERROR`: Error conditions
- `WARN`: Warning conditions
- `NOTICE`: Normal but significant conditions
- `INFO`: Informational messages
- `DEBUG`: Detailed debug information (generates significant log volume)

### Test Logging

When running hardware tests or unit tests:

```bash
# Run test with detailed logging
./sai_test-sai_impl-<version> \
  --gtest_filter=YourTestName \
  --logging DBG9 \
  --enable_sai_log DEBUG

# Redirect logs to file for analysis
./sai_test-sai_impl-<version> \
  --gtest_filter=YourTestName \
  --logging DBG9 \
  --enable_sai_log DEBUG \
  2>&1 | tee test_output.log
```

### SAI Logging via run_test.py

When running tests through `run_test.py`, SAI logging is controlled by two separate
flags. They accept the same level values but affect different things.

| Flag | Default | Affects |
| --- | --- | --- |
| `--sai_logging` | `WARN` | SAI SDK verbosity of the test run happening now |
| `--sai_replayer_sdk_log_level` | unset | SAI SDK verbosity baked into the generated SAI Replayer log, applied when that log is later replayed |

`--sai_logging` is passed to the test binary as `--enable_sai_log`, so it is the
`run_test.py` equivalent of the flag described above.

`--sai_replayer_sdk_log_level` does **not** change the verbosity of the current run.
The SAI Replayer records a C++ program that reproduces the run's SAI calls, and this
level is emitted into that program's `sai_log_set()` calls. It only takes effect when
the recorded log is compiled and replayed, and it is ignored unless
`--sai_replayer_logging` is also passed (`run_test.py` prints a warning in that case).

```bash
# Verbose SAI logging for the current run only
./bin/run_test.py sai_agent \
  --config $CONFIG_FILE \
  --filter AgentEmptyTest.CheckInit \
  --sai_logging DEBUG

# Record a replayer log, and make the *replay* log at DEBUG
./bin/run_test.py sai_agent \
  --config $CONFIG_FILE \
  --filter AgentEmptyTest.CheckInit \
  --sai_replayer_logging /tmp/sai_replayer_logs \
  --sai_replayer_sdk_log_level DEBUG

# Both: verbose now, and verbose on replay
./bin/run_test.py sai \
  --config $CONFIG_FILE \
  --sai_logging DEBUG \
  --sai_replayer_logging /tmp/sai_replayer_logs \
  --sai_replayer_sdk_log_level DEBUG
```

Both flags accept `DEBUG|INFO|NOTICE|WARN|ERROR|CRITICAL` and are available on the
`sai`, `sai_agent`, `sai_agent_scale`, `sai_invariant_agent`, and `link`
subcommands. `--sai_replayer_logging` must point at a path that does not yet exist;
`run_test.py` creates it and writes one log per test and boot type.

### Persistent Logging Configuration

To enable detailed logging permanently for a service, edit the systemd service file:

```bash
# Edit service file
systemctl edit fboss_hw_agent@0

# Add logging flags to ExecStart:
[Service]
ExecStart=
ExecStart=/opt/fboss/bin/fboss_hw_agent \
  --switchIndex=0 \
  --minloglevel=0 \
  --logging DBG5 \
  --enable_sai_log INFO

# Reload and restart
systemctl daemon-reload
systemctl restart fboss_hw_agent@0
```

**Note:** High logging levels (DBG9, SAI DEBUG) generate significant log volume and may impact performance. Use them only for active debugging and reduce verbosity for production use.

## GDB Debugging

### Attaching to Running Process

```bash
# Find process ID
pgrep fboss_sw_agent

# Attach gdb
gdb -p $(pgrep fboss_sw_agent)

# Common gdb commands:
# (gdb) bt              # backtrace
# (gdb) bt full         # backtrace with local variables
# (gdb) thread apply all bt  # backtrace all threads
# (gdb) info threads    # list all threads
# (gdb) frame N         # switch to frame N
# (gdb) print variable  # print variable value
# (gdb) continue        # continue execution
# (gdb) detach          # detach without killing process
```

### Debugging Core Dumps

```bash
# Debug core dump with gdb
gdb /opt/fboss/bin/fboss_sw_agent /tmp/fboss_sw_agent.core

# Or use coredumpctl
coredumpctl debug fboss_sw_agent

# Useful gdb commands for core dumps:
# (gdb) bt full
# (gdb) thread apply all bt full
# (gdb) info registers
# (gdb) disassemble
```

### Debugging Tests with GDB

When debugging unit tests or hardware tests with GDB, use these GTest flags for better debugging experience:

```bash
# Run test under gdb with break on failure
gdb --args /path/to/test_binary \
  --gtest_break_on_failure \
  --gtest_catch_exceptions=0 \
  --gtest_filter=YourTestName

# Inside gdb:
# (gdb) run
# Test will break at the exact point of failure
```

**GTest Debug Flags:**

- `--gtest_break_on_failure`: Automatically breaks into the debugger when a test assertion fails. This allows you to inspect the exact state at the point of failure without manually setting breakpoints.

- `--gtest_catch_exceptions=0`: Disables GTest's exception catching, allowing exceptions to propagate to the debugger. This is useful when debugging crashes or unexpected exceptions, as the debugger will stop at the throw point rather than GTest's exception handler.

**Example debugging a hardware test:**

```bash
# Debug a specific hardware test
gdb --args ./sai_test-sai_impl-<version> \
  --gtest_break_on_failure \
  --gtest_catch_exceptions=0 \
  --gtest_filter=HwVlanTest.VlanApplyConfig \
  --flexports \
  --fruid_filepath /path/to/fruid.json \
  --config /path/to/agent.conf

# Inside gdb, set breakpoints if needed:
# (gdb) break SomeFunction
# (gdb) run
# Test will break at assertion failure or exception
```

## Common Troubleshooting Scenarios

### Hardware Agent Won't Start

```bash
# 1. Check service status
systemctl status fboss_hw_agent@0

# 2. View recent logs
journalctl -u fboss_hw_agent@0 -n 100

# 3. Check dependencies
systemctl status platform_manager qsfp_service

# 4. Check for crash dumps
ls -la /var/facebook/fboss/crash/

# 5. Run diagnostic checks
/opt/fboss/bin/fixmyfboss --verbose

# 6. Try manual start with verbose logging
systemctl stop fboss_hw_agent@0
/opt/fboss/bin/fboss_hw_agent --switchIndex=0 --minloglevel=0
```

### Service Crashes Immediately

```bash
# 1. Check core dumps
coredumpctl list | grep fboss

# 2. View crash state
cat /var/facebook/fboss/crash/bad_update/old_state | jq .
cat /var/facebook/fboss/crash/bad_update/new_state | jq .

# 3. Check for bad state updates
ls -la /var/facebook/fboss/crash/bad_update/

# 4. Debug with gdb
coredumpctl debug fboss_sw_agent
```

### No Logs Available

```bash
# Check journald status
systemctl status systemd-journald

# Check disk space
df -h /var/log

# Manually check service output
systemctl status fboss_sw_agent -l --no-pager
```
