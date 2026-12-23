---
sidebar_position: 13
---

# Benchmark Test

import TestConfigs from './_test_configs.md';

<TestConfigs />

## Overview

FBOSS Benchmark Tests measure the performance of agent operations on real hardware — for example route add/delete at scale, ECMP group shrink, init-and-exit time, and control-plane RX rates. They are used to catch performance regressions and to qualify a platform's performance characteristics before production.

All benchmarks are consolidated into two binaries:

- `sai_all_benchmarks-sai_impl` (mono)
- `sai_multi_switch_all_benchmarks-sai_impl` (multi-switch)

The runner discovers benchmarks from the binary via `--bm_list`, optionally pre-filters known-bad tests, and runs each benchmark in its own process for full setup → run → teardown isolation.

If you run into issues, see the [troubleshooting guide](/docs/onboarding/troubleshooting/).

## Setup

Benchmarks run on a standalone DUT, with no cabling required, using the platform's benchmark config (see "Which test config to use" above). Results are written to a CSV that includes timing (`benchmark_time_ps`) and, when a platform key is supplied, threshold validation (`threshold_status`).

## Test Cases

All benchmark registrations can be found at:

https://github.com/meta/fboss/tree/main/fboss/agent/hw/benchmarks

To list the benchmarks present in a binary:

```bash
./bin/sai_all_benchmarks-sai_impl --bm_list
```

## Run Modes

Benchmarks can run in either agent run mode:

- **multi_switch (recommended)** — runs `sai_multi_switch_all_benchmarks-sai_impl`; the runner passes `--multi_switch --hw_agent_for_testing` and manages the `hw_agent` service lifecycle automatically, mirroring production.
- **mono (deprecated)** — runs `sai_all_benchmarks-sai_impl` in a single process.

**Prefer `multi_switch`** — it mirrors the production process model. `mono` is deprecated and will be removed in the future. (Note: for the `benchmark` subcommand the historical default is `mono`; pass `--agent-run-mode multi_switch` explicitly to use the recommended mode.)

## Build and Package the Benchmark Binaries

Set up and enter the forwarding stack build container as described in
[Building FBOSS on Docker Containers](/docs/build/building_fboss_on_docker_containers/),
then build with the `--benchmark-install` flag, which is required to install
the benchmark binaries. Run `./fboss/oss/scripts/run-getdeps.py -h` to see the
SAI implementation and SDK version options.

```bash file=./static/code_snips/build_benchmark_binaries.sh
```

Package the build:

```bash file=./static/code_snips/package_fboss.sh
```

Copy the package to the switch and set it up:

```bash file=./static/code_snips/copy_and_set_up_package.sh
```

## Run Benchmark Tests

Run the tests from `/opt/fboss` on the switch.

### Using run_test.py (Recommended)

```bash
cd /opt/fboss
source ./bin/setup_fboss_env

# Run all benchmarks in multi_switch mode (recommended)
./bin/run_test.py benchmark \
    --agent-run-mode multi_switch \
    --config ./share/hw_test_configs/$CONFIG \
    --skip-known-bad-tests "brcm/13.3.0.0_odp/tomahawk5" \
    --test-run-timeout 1800

# Run all benchmarks in mono mode (deprecated)
./bin/run_test.py benchmark \
    --agent-run-mode mono \
    --config ./share/hw_test_configs/$CONFIG \
    --skip-known-bad-tests "brcm/13.3.0.0_odp/tomahawk5" \
    --test-run-timeout 1800

# Run only the benchmarks listed in a file (one test name per line)
./bin/run_test.py benchmark \
    --agent-run-mode multi_switch \
    --config ./share/hw_test_configs/$CONFIG \
    --filter_file /path/to/my_benchmarks.conf

# Run the benchmarks whose names match a regex, for example all route scale benchmarks
./bin/run_test.py benchmark \
    --agent-run-mode multi_switch \
    --config ./share/hw_test_configs/$CONFIG \
    --filter ".*Route.*Benchmark"

# List the available benchmarks without running them
./bin/run_test.py benchmark \
    --config ./share/hw_test_configs/$CONFIG \
    --list_tests
```

By default (no `--filter`/`--filter_file`) `run_test.py` discovers and runs **all** benchmarks in the binary. Benchmark names vary by platform, so use `--list_tests` or `--bm_list` to find a valid name before filtering on it.

### Running the Binary Directly

```bash
cd /opt/fboss
source ./bin/setup_fboss_env

# List all available benchmarks (no hardware init)
./bin/sai_multi_switch_all_benchmarks-sai_impl --bm_list

# Run a single benchmark (multi-switch)
./bin/sai_multi_switch_all_benchmarks-sai_impl --json \
    --multi_switch --hw_agent_for_testing \
    --bm_regex "^HwEcmpGroupShrink$" \
    --config ./share/hw_test_configs/$CONFIG [--logging <level>]

# Run a single benchmark (mono)
./bin/sai_all_benchmarks-sai_impl --json \
    --bm_regex "^HwEcmpGroupShrink$" \
    --config ./share/hw_test_configs/$CONFIG [--logging <level>]
```

### Flags

| Flag | Description |
|------|-------------|
| `--sai` / `--qsfp` | Mutually exclusive benchmark-family selector. `--sai` (the default) runs the SAI agent benchmarks on this page; `--qsfp` runs QSFP benchmarks (see the "Benchmark tests" section of [Packaging and Running FBOSS HW Tests](/docs/build/packaging_and_running_fboss_hw_tests_on_switch/#benchmark-tests)). |
| `--agent-run-mode` | `mono` (the default) or `multi_switch`. Selects the mono or multi-switch benchmark binary; `multi_switch` passes `--multi_switch --hw_agent_for_testing` and manages the `hw_agent` service lifecycle automatically. |
| `--num-npus` | Number of NPUs for multi-switch mode (1 or 2, default 1). With 2, `--multi_npu_platform_mapping` is passed to the binary. |
| `--filter` | Regex matched against discovered benchmark names to narrow which benchmarks run. |
| `--filter_file` | File with one registered `BENCHMARK()` name per line. |
| `--skip-known-bad-tests` | Platform key (`vendor/sdk/asic`, for example `brcm/13.3.0.0_odp/tomahawk5` — a single SDK segment, unlike agent tests) used both to pre-filter known-bad benchmarks *before* running and to load per-platform thresholds. Without it, all discovered benchmarks run and threshold validation is skipped (results show `NO_THRESHOLD`). |
| `--test-run-timeout` | Per-benchmark timeout in seconds (default 1200). |
| `--list_tests` | List the benchmarks that would run, without running them. |

## Results

Threshold validation looks up entries by benchmark name in `share/hw_benchmark_tests/sai_bench.materialized_JSON`, preferring the matching mode (mono vs multi-switch) and falling back to the other if only one is configured. When no threshold is configured, the runner prints a `WILL ALWAYS PASS` warning so missing entries are visible.

Results are written to a timestamped CSV file (for example `benchmark_results_20260119_143022.csv`) with these columns:

```
benchmark_binary_name, benchmark_test_name, benchmark_time_ps,
test_status, cpu_time_usec, max_rss, cpu_rx_pps, cpu_tx_pps,
threshold_status, threshold_details
```
