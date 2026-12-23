---
sidebar_position: 1
id: test_categories
title: T0/T1/T2 Tests
description: Tests listed by priority and category
keywords:
    - FBOSS
    - OSS
    - onboard
    - test
    - T0
    - T1
    - T2
oncall: fboss_oss
---

import TestConfigs from './_test_configs.md';

<TestConfigs />

## Overview

We have many tests to verify platforms and it can be overwhelming to know which
ones to prioritize. This page outlines different tests categorized by type and
priority.

The different priorities are as follows:
- T0 - Test cases that check simple yet critical functionality and are very
important to enable other tests to pass.
- T1 - Test cases that are a little more complicated and will help verify
overall functionality.
- T2 - Test cases that are either for complicated features or related to
performance tuning. Normally, they will not block FBOSS bring up on new
platforms at early stages, but they will block platform qualification before
deploying in production networks.

T0/T1/T2 tests are only a subset of all tests. This will help you work through
and debug issues to eventually achieve a 100% pass rate. We recommend passing
all T0 test cases first, **especially for New Platform Onboarding EVT exit**,
then T1, then T2 to make this process more organized. Then, you can run all
tests to work on achieving a 100% pass rate. This means not specifying
T0/T1/T2, a filter file, or a gtest filter so that the binary runs all tests.

Even though we recommend following this process to make testing more organized,
feel free to run all tests and work through them however you please.

:::note Test Configuration Variables

When running tests with `run_test.py`, you may need to specify the following variables:

- **$CONFIG**: Path to the hardware test configuration file for your platform
- **$QSFP_CONFIG**: Path to the QSFP test configuration file for your platform
- **$ASIC**: ASIC identifier for production features filtering. Available ASICs can be found in `./share/production_features/asic_production_features.materialized_JSON` under the `asicToFeatureNames` key.
- **$KEY**: Test configuration key for skipping known bad or unsupported tests, used with `--skip-known-bad-tests`. The key format is: `vendor/coldboot-sai/warmboot-sai/asic` (e.g., `brcm/8.2.0.0_odp/8.2.0.0_odp/tomahawk`). Each test runner uses default known-bad and unsupported test files for the lookup, but these can be overridden with `--known-bad-tests-file` and `--unsupported-tests-file` if needed. Available keys can be found in:
  - For SAI Agent tests: `./share/sai_hw_unsupported_tests/sai_hw_unsupported_tests.materialized_JSON`
  - For SAI tests: `./share/sai_hw_unsupported_tests/sai_hw_unsupported_tests.materialized_JSON`
  - For QSFP tests: `./share/qsfp_unsupported_tests/fboss_qsfp_unsupported_tests.materialized_JSON`
  - For Link tests: `./share/link_known_bad_tests/agent_ensemble_link_known_bad_tests.materialized_JSON` and `./share/link_known_bad_tests/agent_ensemble_link_unsupported_tests.materialized_JSON`

:::

## T0 Tests

### Platform Services

- all tests in `platform_hw_test`
- all tests in `data_corral_service_hw_test`
- all tests in `fan_service_hw_test`
- all tests in `fw_util_hw_test`
- all tests in `platform_manager_hw_test`
- all tests in `sensor_service_hw_test`
- all tests in `weutil_hw_test`

`run_test.py`:
```bash
./bin/run_test.py platform
```

### Agent HW Tests

`run_test.py`:
```bash
./bin/run_test.py sai_agent \
--filter_file=./share/hw_sanity_tests/t0_agent_hw_tests.conf \
--config ./share/hw_test_configs/$CONFIG \
--enable-production-features $ASIC \
--skip-known-bad-tests $KEY
```

```bash file=../fboss/oss/hw_sanity_tests/t0_agent_hw_tests.conf
```

### SAI Tests

`run_test.py`:
```bash
./bin/run_test.py sai \
--filter_file=./share/hw_sanity_tests/t0_sai_tests.conf \
--config ./share/hw_test_configs/$CONFIG \
--skip-known-bad-tests $KEY
```

```bash file=../fboss/oss/hw_sanity_tests/t0_sai_tests.conf
```

### QSFP HW Tests

`run_test.py`:
```bash
./bin/run_test.py qsfp \
--filter_file=./share/hw_sanity_tests/t0_qsfp_hw_tests.conf \
--qsfp-config ./share/qsfp_test_configs/$CONFIG \
--skip-known-bad-tests $KEY
```

```bash file=../fboss/oss/hw_sanity_tests/t0_qsfp_hw_tests.conf
```


**Use the qsfp hw test list below for any platform that do not support Transceivers.**

`run_test.py`:
```bash
./bin/run_test.py qsfp \
--filter_file=./share/hw_sanity_tests/t0_qsfp_hw_tests_without_transceivers.conf \
--qsfp-config ./share/qsfp_test_configs/$CONFIG \
--skip-known-bad-tests $KEY
```

```bash file=../fboss/oss/hw_sanity_tests/t0_qsfp_hw_tests_without_transceivers.conf
```

### Link Tests

`run_test.py`:
```bash
./bin/run_test.py link \
--agent-run-mode mono \
--filter_file ./share/hw_sanity_tests/t0_ensemble_link_tests.conf \
--config ./share/link_test_configs/$CONFIG \
--qsfp-config /opt/fboss/share/qsfp_test_configs/$QSFP_CONFIG \
--known-bad-tests-file ./share/link_known_bad_tests/agent_ensemble_link_known_bad_tests.materialized_JSON \
--unsupported-tests-file ./share/link_known_bad_tests/agent_ensemble_link_unsupported_tests.materialized_JSON \
--skip-known-bad-tests $KEY
```

```bash file=../fboss/oss/hw_sanity_tests/t0_ensemble_link_tests.conf
```


**Use the link test list below for any platform that do not support Transceivers.**

`run_test.py`:
```bash
./bin/run_test.py link \
--agent-run-mode mono \
--filter_file ./share/hw_sanity_tests/t0_ensemble_link_tests_without_transceivers.conf \
--config ./share/link_test_configs/$CONFIG \
--qsfp-config /opt/fboss/share/qsfp_test_configs/$QSFP_CONFIG \
--known-bad-tests-file ./share/link_known_bad_tests/agent_ensemble_link_known_bad_tests.materialized_JSON \
--unsupported-tests-file ./share/link_known_bad_tests/agent_ensemble_link_unsupported_tests.materialized_JSON \
--skip-known-bad-tests $KEY
```

```bash file=../fboss/oss/hw_sanity_tests/t0_ensemble_link_tests_without_transceivers.conf
```

### BSP Tests

- All BSP tests are T0

## T1 Tests

### Agent HW Tests

`run_test.py`:
```bash
./bin/run_test.py sai_agent \
--filter_file=./share/hw_sanity_tests/t1_agent_hw_tests.conf \
--config ./share/hw_test_configs/$CONFIG \
--enable-production-features $ASIC \
--skip-known-bad-tests $KEY
```

```bash file=../fboss/oss/hw_sanity_tests/t1_agent_hw_tests.conf
```

### QSFP HW Tests

:::note
T1 QSFP HW tests scope is controlled by the known-bad and unsupported test files, so do not need a dedicated test list via `--filter_file`.
:::

`run_test.py`:
```bash
./bin/run_test.py qsfp \
--qsfp-config ./share/qsfp_test_configs/$CONFIG \
--skip-known-bad-tests $KEY
```

### Link Tests

:::note
T1 Link tests scope is controlled by the known-bad and unsupported test files, so do not need a dedicated test list via `--filter_file`.
:::

`run_test.py`:
```bash
./bin/run_test.py link \
--agent-run-mode mono \
--config ./share/link_test_configs/$CONFIG \
--qsfp-config /opt/fboss/share/qsfp_test_configs/$QSFP_CONFIG \
--known-bad-tests-file ./share/link_known_bad_tests/agent_ensemble_link_known_bad_tests.materialized_JSON \
--unsupported-tests-file ./share/link_known_bad_tests/agent_ensemble_link_unsupported_tests.materialized_JSON \
--skip-known-bad-tests $KEY
```

### Agent Benchmark Tests

`run_test.py` discovers all benchmarks from the binary via `--bm_list` and runs each one.

```bash
./bin/run_test.py benchmark \
--config ./share/hw_test_configs/$CONFIG \
--skip-known-bad-tests $KEY
```

### SAI Tests

`run_test.py`:
```bash
./bin/run_test.py sai \
--filter_file=./share/hw_sanity_tests/t1_sai_tests.conf \
--config ./share/hw_test_configs/$CONFIG \
--skip-known-bad-tests $KEY
```

```bash file=../fboss/oss/hw_sanity_tests/t1_sai_tests.conf
```

## T2 Tests

### Agent HW Tests

`run_test.py`:
```bash
./bin/run_test.py sai_agent \
--filter_file=./share/hw_sanity_tests/t2_agent_hw_tests.conf \
--config ./share/hw_test_configs/$CONFIG \
--enable-production-features $ASIC \
--skip-known-bad-tests $KEY
```

```bash file=../fboss/oss/hw_sanity_tests/t2_agent_hw_tests.conf
```

### Agent Benchmark Tests

`run_test.py`:
```bash
./bin/run_test.py benchmark \
--filter ".*Scale.*"
```

### SAI Tests

`run_test.py`:
```bash
./bin/run_test.py sai \
--filter_file=./share/hw_sanity_tests/t2_sai_tests.conf \
--config ./share/hw_test_configs/$CONFIG \
--skip-known-bad-tests $KEY
```

```bash file=../fboss/oss/hw_sanity_tests/t2_sai_tests.conf
```

## Scale-Up Tests

Scale-up specific tests belonging to each T0/T1/T2 tier can be run by
adding `--profile=s` to the standard `run_test.py` command.

### Agent HW Tests

```bash
./bin/run_test.py sai_agent \
--filter_file=./share/hw_sanity_tests/t0_agent_hw_tests.conf \
--profile=s \
--config ./share/hw_test_configs/$CONFIG \
--enable-production-features \
--production-features ./share/production_features/asic_production_features.materialized_JSON \
--known-bad-tests-file ./share/hw_known_bad_tests/sai_agent_known_bad_tests.materialized_JSON \
--unsupported-tests-file $UNSUPPORTED_TESTS \
--asic $ASIC \
--skip-known-bad-tests $KEY
```

Replace `t0` with `t1` or `t2` to run the corresponding tier.
