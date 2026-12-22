---
id: platform_onboarding
title: New Platform Onboarding
description: How to onboard a new platform to FBOSS using OSS
keywords:
    - FBOSS
    - OSS
    - platform
    - onboard
oncall: fboss_oss
---
# New Platform Onboarding

## Overview

This page is the starting point for bringing up a new switch platform on FBOSS.
It splits the work into milestones. For each milestone it lists what you
deliver, how you know you are done, and the pages that explain the tools and
tests in detail.

For common problems and their solutions, see the
[troubleshooting guide](./troubleshooting.md).

## Preparation Steps

1. Request access to the [FBOSS OSS New Platform Onboarding Tracker Template](https://docs.google.com/spreadsheets/d/1jZiAA9cBWnQml0frf4mC5cnWqsJRL4EK7w3qiYwl5Fo/edit?usp=sharing).
2. Make a copy of the template for your new platform.
3. Fill in the project details in your copy and share it with the Meta FBOSS team.
4. Update the tracker regularly as development and testing progress.

## Milestones

<!-- Diagram source: static/img/onboarding/platform_onboarding_milestones.mmd
     (Mermaid). Edit it at https://mermaid.live, then export the PNG. -->
![Onboarding milestones from left to right: M1 platform stack; config inputs M2 platform mapping and M3 ASIC config; service bring-up M4 Agent, M5 QSFP and M6 LED; integration validation M7 link and M8 system bring-up; M9 full test pass.](/img/onboarding/platform_onboarding_milestones.png)

Bring up the platform stack (M1) first, then the config inputs (M2, M3). The
milestones stacked in one column can run in parallel: Agent, QSFP and LED
bring-up (M4, M5, M6) under Service bring-up, then link tests (M7) and system
bring-up (M8) under Integration Validation, which both need the Agent and QSFP
Service working. The full test pass (M9) comes last.

All platform inputs live in one directory in the FBOSS repository,
`fboss/configs/platforms/<vendor>/<platform>/`. You write the inputs, run the
generators, and commit the inputs together with the generated files:

```text
fboss/configs/platforms/<vendor>/<platform>/
├── platform_stack/*.json                         M1  (platform_manager.json, bsp_tests.json, ...)
├── platform_mapping/*.csv                        M2  → platform_mapping/generated/
├── asic_config/asic_config.json                  M3  → asic_config/generated/<variant>.yml
└── forwarding_stack/
    ├── config_generation.json                    M4, M7, M8, M9
    ├── link_topology/<name>.csv                  M7
    └── generated/agent/<profile>.conf            ← fboss2 config gen agent
```

Three tools produce the forwarding-stack configuration:

| Step | You write | Tool | Output |
|---|---|---|---|
| Platform mapping (M2) | Platform mapping and platform descriptor CSVs | `platform_mapping_v2` | `platform_mapping/generated/` |
| ASIC config (M3) | `asic_config.json` with one variant per Agent profile | `asic_config_v3` | `asic_config/generated/<variant>.yml` |
| Agent configs (M4, M7, M8, M9) | `config_generation.json`, plus `link_topology/*.csv` for link tests | `fboss2 config gen agent` | `forwarding_stack/generated/agent/<profile>.conf` |

You do not write Agent configuration files by hand. Each Agent profile is
generated when its milestone needs it, and you use the generated file to run
the matching tests:

| Profile | Milestone | Used by |
|---|---|---|
| `hw_test.conf` | M4 Agent bring-up | Agent HW tests and SAI tests |
| `link_test.conf` | M7 Link | Link tests |
| `default.conf` | M8 System bring-up | Running FBOSS Agent on the switch (ping test, distro image) |
| `benchmark.conf` | M9 Full test pass | Agent benchmark tests |

## M1: Platform stack {#m1-platform-stack}

Bring up platform services (PlatformManager, BSP, firmware) so the forwarding
stack has working hardware access.

**Supporting pages:**

- Develop: [Add Initial Support for Platform Services](../developing/add_initial_support_for_platform_services.md)
- Requirements: [Platform SW Requirements](../architecture/platform/platform_sw_requirements.md),
  [BSP API Specification](../architecture/platform/bsp_api_specification.md),
  [BSP Development Requirements](../architecture/platform/bsp_development_requirements.md),
  [Platform Testing Requirements](../architecture/platform/platform_testing_requirements.md)
- Design: [PlatformManager](../architecture/platform/platform_manager/overview.md)
- Test: [BSP Tests](../testing/bsp_tests.md), [Testing Platform Services](../architecture/platform/Testing_Platform_Services.md)

**Work Items:**

- [ ] Add platform manager support
- [ ] Add BSP support
- [ ] Provide the firmware onboarding spec (`spec.json`)
- [ ] Deliver the platform firmware binaries to the BSP repository
- [ ] Build FBOSS Platform Stack
- [ ] Ensure PlatformManager can start successfully
- [ ] Run HW tests for platform services

**Outcomes:**

- [ ] `platform_manager.json` is committed to the FBOSS repository
- [ ] `platform_manager.json` abides by the specification
- [ ] `spec.json` is committed to `fboss/platform/firmware_onboarding/configs/<platform>/` in the FBOSS repository
- [ ] `spec.json` abides by the [platform spec schema](https://github.com/meta/fboss/blob/main/fboss/platform/firmware_onboarding/references/vendor-spec-schema.md), using [configs/icecube800bc/spec.json](https://github.com/meta/fboss/blob/main/fboss/platform/firmware_onboarding/configs/icecube800bc/spec.json) as the worked example
- [ ] `spec.json` lists every firmware-bearing component on the platform, with its location, field-replaceability and upgrade priority
- [ ] `spec.json` passes the [pre-flight validator](https://github.com/meta/fboss/blob/main/fboss/platform/firmware_onboarding/README.md) with no errors
- [ ] The BSP repository is setup
- [ ] The BSP repository is accessible by Meta and linked in the summary page of the onboarding tracker
- [ ] The BSP abides by the API specification and development requirements
- [ ] The BSP is compiled as out-of-tree kernel modules and deployed in FBOSS to unblock FBOSS development
- [ ] The platform firmware binaries are delivered to the BSP repository at `https://github.com/facebookexternal/fboss.bsp.<vendor_name>/<platform_name>/firmware/`
- [ ] The firmware package abides by the [Firmware Repository Specification](https://github.com/meta/fboss/blob/main/fboss/docs/firmware_deliverables_requirements.md) — directory layout, at least `package_0` and `package_1`, the `P_<Platform>_F_<fw_target_name>_V_<Version>.<extension>` naming convention, `README.md` and `testsPlanPerformed.md`
- [ ] Each firmware file's `<fw_target_name>` matches the target name in `fw_util.json` and the corresponding component name in `spec.json`, and its `<Version>` matches what `fw_util` reads back from the device
- [ ] `bsp_tests.json` is modified as needed based on guidance in `bsp_tests_config.thrift`
- [ ] 100% of BSP tests pass
- [ ] Expected errors are defined in the test config if and only if the hardware has a valid reason and this is agreed to by Meta
- [ ] Platform services can be built successfully
- [ ] Platform manager can start successfully
- [ ] 100% of platform service hardware tests pass

## M2: Platform mapping {#m2-platform-mapping}

Describe the ports, lanes, port profiles and signal integrity (SI) settings of
the platform in CSV files, and generate the platform mapping from them. A
platform descriptor CSV lets FBOSS detect the platform from configuration, so a
platform on a supported ASIC needs no per-platform mapping code.

**Supporting pages:**

- Develop: [Platform Mapping Config Generation](../developing/platform_mapping.md),
  including [Registering a new platform](../developing/platform_mapping.md#registering-a-new-platform)

**Work Items:**

- [ ] Add the platform mapping CSV files: static mapping, SI settings, port profile mapping and profile settings
- [ ] Add the platform descriptor CSV
- [ ] Register the platform in the platform mapping generator
- [ ] Generate the platform mapping

**Outcomes:**

- [ ] The CSV files and `platform_mapping/generated/` are submitted together to the FBOSS OSS repository
- [ ] Re-running the generator produces no changes
- [ ] SI settings are updated to tuned values that meet signal integrity expectations

## M3: ASIC config {#m3-asic-config}

Write one `asic_config.json` for the platform. It names the ASIC family
defaults to start from, the platform overrides, and the variants the Agent
profiles use (typically `default`, `hw_test` and `benchmark`; link tests reuse
`hw_test`). `asic_config_v3` generates one ASIC configuration file per
variant, and `fboss2 config gen agent` embeds the matching file into each
Agent configuration.

**Supporting pages:**

- Develop: [ASIC Config Generation v3 overview](../developing/asic_config_v3/overview.md),
  per-family pages for [Broadcom XGS](../developing/asic_config_v3/broadcom_xgs.md),
  [Broadcom DNX](../developing/asic_config_v3/broadcom_dnx.md) and
  [NVIDIA Spectrum](../developing/asic_config_v3/nvidia_spectrum.md),
  [Examples](../developing/asic_config_v3/examples.md) and the
  [Schema Field Reference](../developing/asic_config_v3/schema_field_reference.md)

**Work Items:**

- [ ] Add `asic_config/asic_config.json` with the variants the Agent profiles use (typically `default`, `hw_test` and `benchmark`; link tests reuse `hw_test`)
- [ ] Generate the ASIC configuration
- [ ] Onboard a new NPU [optional: only if the ASIC family is not supported yet; contact the FBOSS OSS and Agent teams]

**Outcomes:**

- [ ] `asic_config.json` and `asic_config/generated/` are submitted together to the FBOSS OSS repository
- [ ] Re-running the generator produces no changes

## M4: Agent bring-up {#m4-agent-bring-up}

Add the Agent support for the platform, generate `hw_test.conf`, and pass the
T0 Agent HW and SAI tests with it. Bring up FBOSS Agent in split-agent mode,
the recommended mode, which runs two services: `sw_agent`, the control plane,
and `hw_agent`, which programs the ASIC through the vendor SAI SDK.

**Supporting pages:**

- Develop: [Agent Development](../developing/agent_development.md),
  [New Platform Support](../developing/new_platform_support.md),
  [Config Generation overview](../developing/config_generation/overview.md),
  [Agent profiles](../developing/config_generation/agent.md) and the
  [`config_generation.json` reference](../developing/config_generation/schema_field_reference.md)
- Build: [Building FBOSS on Docker Containers](../build/Building_FBOSS_on_containers.md)
- Test: [Agent HW Test](../testing/agent_hw_test.md),
  [T0 Agent tests](../testing/test_categories.md#agent-hw-tests) and
  [T0 SAI tests](../testing/test_categories.md#sai-tests)

**Work Items:**

- [ ] Add the platform to the Agent: the `PlatformType` entry, and ASIC support only if the ASIC is new
  - No `XXXPlatformMapping.cpp` is needed: with the platform descriptor from M2, the Agent detects the platform and loads its generated platform mapping at runtime. See [Platform Descriptor](../developing/platform_mapping.md#platform-descriptor-config-driven-platform-detection).
- [ ] Build the `sw_agent`, `hw_agent`, Agent HW test and SAI test binaries
- [ ] Add `forwarding_stack/config_generation.json` with a `HW_TEST` entry
- [ ] Generate `hw_test.conf` with `fboss2 config gen agent` and check it with `--verify`
- [ ] Pass the T0 Agent HW tests and T0 SAI tests with the generated `hw_test.conf`

**Outcomes:**

- [ ] `sw_agent`, `hw_agent`, Agent HW test and SAI test binaries can be built, with `hw_agent` and the test binaries linking to the appropriate vendor SDK
- [ ] `config_generation.json` and `generated/agent/hw_test.conf` are submitted to the FBOSS OSS repository
- [ ] 100% Pass T0 Agent HW tests (include multi-switch binary)
- [ ] 100% Pass T0 SAI tests

## M5: QSFP bring-up {#m5-qsfp-bring-up}

Add `qsfp_service` support for the platform, build a test setup with the QSFP
team approved topology, and pass the T0 QSFP tests.

**Supporting pages:**

- Develop: [QSFP Service Development](../developing/qsfp_service_development.md),
  [BSP Mapping](../developing/bsp_mapping.md),
  [QSFP Hardware Test Config](../developing/qsfp_test_config.md)
- Requirements: [External PHY](../architecture/qsfp/xphy_requirements.md),
  [LPO](../architecture/qsfp/lpo_requirements.md),
  [NPO](../architecture/qsfp/npo_requirements.md) and
  [CPO](../architecture/qsfp/cpo_requirements.md), where they apply
- Test: [QSFP / Link Test Topology](../testing/qsfp_and_link_test_topology.md),
  [QSFP Hardware Tests](../testing/qsfp_hw_test.md),
  [T0 QSFP tests](../testing/test_categories.md#qsfp-hw-tests)

**Work Items:**

- [ ] Add the BSP mapping and the per-platform `qsfp_service` support
- [ ] Build QSFP Service and the QSFP HW test binaries
- [ ] [Build a QSFP/Link test setup with the QSFP team approved topology](../testing/qsfp_and_link_test_topology.md)
- [ ] [Write the QSFP HW test config](../developing/qsfp_test_config.md)
- [ ] Pass the T0 QSFP tests
- [ ] Onboard a new transceiver or PHY [optional: contact the FBOSS OSS and QSFP teams]

**Outcomes:**

- [ ] Generate BSP mapping JSON files and the corresponding C++ files
- [ ] Add all necessary FBOSS QSFP C++ files
- [ ] QSFP Service and QSFP HW test binaries can be built
- [ ] The test setup uses Meta-recommended transceivers and matches the QSFP team approved topology
- [ ] The BSP mapping, QSFP code changes and QSFP test config are submitted to the FBOSS OSS repository
- [ ] 100% Pass T0 QSFP tests

## M6: LED bring-up {#m6-led-bring-up}

Add `led_service` support for the platform and pass the LED HW tests.

**Supporting pages:**

- Test: [LED Service HW Test](../testing/led_service_test.md)

**Work Items:**

- [ ] Add the per-platform `led_service` support
- [ ] Pass the LED HW tests

**Outcomes:**

- [ ] Add all necessary FBOSS LED C++ files
- [ ] The LED code changes are submitted to the FBOSS OSS repository
- [ ] 100% Pass LED HW tests

## M7: Link {#m7-link}

Describe the cabling of your QSFP team approved topology in a link topology
CSV, generate `link_test.conf`, and pass the T0 link tests with it. When the
cabling changes, edit the CSV and regenerate.

**Supporting pages:**

- Develop: [Link topology and addresses](../developing/config_generation/agent.md#link-topology-and-addresses),
  [Link-topology CSV reference](../developing/config_generation/schema_field_reference.md#link-topology-csv)
- Test: [Link Test](../testing/link_test.md),
  [T0 Link tests](../testing/test_categories.md#link-tests)

**Work Items:**

- [ ] Build the Link test binary
- [ ] Add `forwarding_stack/link_topology/<name>.csv` for the QSFP team approved topology
- [ ] Add a `LINK_TEST` entry to `config_generation.json` that references the CSV as `linkTopologyVariant`
- [ ] Generate `link_test.conf` with `fboss2 config gen agent` and check it with `--verify`
- [ ] Pass the T0 Link tests with the generated `link_test.conf`

**Outcomes:**

- [ ] Link test binary can be built linking to the appropriate vendor SDK
- [ ] The link topology CSV and `generated/agent/link_test.conf` are submitted to the FBOSS OSS repository
- [ ] 100% Pass T0 Link tests

## M8: System bring-up {#m8-system-bring-up}

Generate `default.conf`, the configuration FBOSS Agent runs with on the
switch, bring up FBOSS Agent and QSFP Service on two connected switches, and
show that they can ping each other.

**Supporting pages:**

- Develop: [Agent profiles](../developing/config_generation/agent.md#profiles)
- Test: [Ping Test](../testing/ping_test.md),
  [Perform a Ping Test](../testing/perform_a_ping_test.md)

**Work Items:**

- [ ] Add a `DEFAULT` entry to `config_generation.json`
- [ ] Generate `default.conf` with `fboss2 config gen agent` and check it with `--verify`
- [ ] [Build a ping test setup](../testing/perform_a_ping_test.md)
- [ ] Pass the ping test

**Outcomes:**

- [ ] `generated/agent/default.conf` is submitted to the FBOSS OSS repository
- [ ] FBOSS Agent and QSFP Service are brought up with systemd on two connected switches
- [ ] The two switches can ping each other, and FBOSS learns ARP/NDP entries

## M9: 100% test pass {#m9-full-test-pass}

Generate `benchmark.conf` and stabilize every remaining test suite.

**Supporting pages:**

- Test: [T0/T1/T2 Tests](../testing/test_categories.md),
  [Benchmark Test](../testing/benchmark_test.md),
  [Run Agent Benchmark Tests](../testing/run_agent_benchmarks.md)

**Work Items:**

- [ ] Add a `BENCHMARK` entry to `config_generation.json` and generate `benchmark.conf`
- [ ] Stabilize remaining tests

**Outcomes:**

- [ ] `generated/agent/benchmark.conf` is submitted to the FBOSS OSS repository
- [ ] 100% Pass Agent HW tests
- [ ] 100% Pass Agent SAI tests
- [ ] 100% Pass Agent Benchmark tests
- [ ] 100% Pass QSFP HW tests
- [ ] 100% Pass Link Tests
- [ ] 100% Pass Data Corral Service HW tests
- [ ] 100% Pass Fan Service HW tests
- [ ] 100% Pass Sensor Service HW tests
- [ ] 100% Pass Weutil HW tests
- [ ] 100% Pass Platform Manager HW tests
- [ ] 100% Pass FW Util HW tests

## After bring-up

Platform configuration keeps changing after onboarding: new ASIC features,
recabled test setups, new test variants. Make each change in the inputs, rerun
the generator, and commit inputs and outputs together. Pull requests run the
**Verify Generated Agent Configs** check, which fails if a generated Agent
configuration is missing or out of date. See
[Generate and verify](../developing/config_generation/overview.md#generate-and-verify),
and [Common Changes](../developing/config_generation/common_changes.md) for
recipes for the most common changes.
