---
sidebar_position: 2
---

# Agent

`fboss2 config gen agent` builds an FBOSS Agent configuration (`AgentConfig`)
for each entry in a platform's `config_generation.json`. This page describes
what each profile produces, which files an entry reads, the command-line
options, and common errors. Field-level details of the manifest, the
link-topology CSV, and the shared feature defaults are in the
[Schema Field Reference](./schema_field_reference.md).

## Profiles

| Profile | Used by | What the generated config contains |
|---|---|---|
| `HW_TEST` | Agent HW tests and SAI tests | Switch settings, ACL table groups, ASIC config, platform mapping and command-line defaults. No ports, VLANs, interfaces or CPU queues: each test builds the state it needs. |
| `BENCHMARK` | Agent HW benchmarks | Same shape as `HW_TEST`, usually with the `benchmark` ASIC config variant. |
| `LINK_TEST` | Link tests on a cabled setup | Everything in `DEFAULT`, plus the selected link topology and one IPv4 and one IPv6 subnet per interface. |
| `DEFAULT` | Running the Agent standalone on the platform | Every front-panel and management port enabled with a safe port profile, one routed VLAN and interface per port, a loopback interface, CPU queues and the control-plane (CoPP) policy, and the ASIC's default L2 learning mode. |

A `HW_TEST` or `BENCHMARK` config is much smaller than a `DEFAULT` config.
That is expected, not a sign that generation failed.

### All profiles

Every profile contains:

- `sw.switchSettings`, built from the platform descriptor.
- The default ACL table groups.
- The `platform` section: the ASIC config and the port-ID-to-port-assignment
  map.
- `defaultCommandLineArgs`, resolved from the
  [feature defaults](./schema_field_reference.md#feature-defaults) for this
  profile, ASIC type and platform.

### `DEFAULT` and `LINK_TEST` port graph

- Each controlling front-panel (`INTERFACE`) and `MANAGEMENT` port is enabled
  with a safe port profile chosen for the platform (optical profiles are
  preferred when available). Other port types are skipped.
- Each port is a routed port on its own VLAN. Front-panel VLANs count up from
  the lowest interface VLAN ID; management VLANs count down from the highest
  management VLAN ID. Management interfaces are virtual and excluded from
  state sync.
- A default VLAN and a loopback interface are added.

### Link topology and addresses

When the entry sets `linkTopologyVariant`:

1. Each topology row's port profile is applied to both of its ports. Breakout
   ports that the new profile subsumes are removed, together with their VLANs
   and interfaces.
2. Every port is disabled, then only the ports named in the topology are
   enabled, each with its expected LLDP peer. A self-loop row expects the
   port itself as its peer.
3. Ports that are not in the topology stay in the config, disabled.

Interface `i` gets `<2400+i>::/64` and `<10 + i % 214>.<i / 214>.0.0/24`. At
most 7600 interfaces are supported.

`linkTopologyVariant` is ignored for `HW_TEST` and `BENCHMARK`, which have no
port graph.

## Shared config utilities

The generator has no ASIC- or platform-specific config logic of its own. Each
part of the `AgentConfig` that depends on the ASIC or platform is built by a
library in `fboss/lib/config/`. Agent HW tests and SAI tests use the same
libraries to build their test configs, through `fboss/agent/test/utils/` and
`fboss/agent/hw/test/ConfigFactory`.

| Library | What it builds | Also used by |
|---|---|---|
| `fboss/lib/config/agent/PortConfigUtils` | Safe port profiles, port and VLAN-port entries, routed ports, port profile changes for link topologies | `agent/test/utils/ConfigUtils` |
| `fboss/lib/config/agent/SwitchSettingsConfigUtils` | Switch settings per ASIC and platform, including the connection handle for the CPU type | `agent/test/utils/ConfigUtils` |
| `fboss/lib/config/agent/AclConfigUtils` | Default ACL table groups per ASIC | `agent/test/utils/ConfigUtils`, `agent/test/utils/AclTestUtils` |
| `fboss/lib/config/agent/CoppConfigUtils` | CPU queues and control-plane (CoPP) ACLs per ASIC | `agent/test/utils/CoppTestUtils` |
| `fboss/lib/config/agent/InterfaceConfigUtils`, `VlanConfigUtils` | Routed interfaces, the loopback interface and the default VLAN | `agent/test/utils/ConfigUtils` |
| `fboss/lib/config/PlatformConfigUtils` | Platform-mapping lookups, such as lanes and subsidiary ports | `agent/test/utils/ConfigUtils` |

This is a core design choice:

- The per-ASIC and per-platform logic is the same code that the Agent HW and
  SAI tests run every day, so it is already verified on hardware.
- A fix lands once and applies to both the tests and the generated configs.
- When a new ASIC or platform passes its HW tests, the configs generated for
  it use the same verified logic.

To change how a part of the config is built, change the library in
`fboss/lib/config/` (each has unit tests under `tests/`), then regenerate the
affected platforms.

## How inputs are resolved

Paths are relative to the platform directory,
`fboss/configs/platforms/<vendor>/<platform>/`. The platform is found by name
under any vendor directory; the name must be unique.

| Input | File | Selected by |
|---|---|---|
| Platform descriptor | `platform_mapping/generated/platform_descriptor.json` | Default. With `platformMappingVariant: "<v>"`: `variants/<v>/platform_mapping/generated/platform_descriptor.json`. |
| Platform mapping | `raw_platform_mapping.json` and `port_id_to_port_assignment.json` in the same directory as the selected descriptor | Follows the descriptor. |
| ASIC config metadata | `asic_config/asic_config.json` | Its `platform_name` must match and its `variants` must contain the selected variant. The variant's `config_type` (from `defaults.asic_config_params`, overridable per variant) decides the file type. |
| ASIC config | `asic_config/generated/<variant>.yml` for YAML, `<variant>.json` for JSON and key-value | `asicConfigVariant`; defaults to the lowercase profile name (`default`, `hw_test`, `benchmark`, `link_test`). |
| Raw ASIC config | `asic_config/<file>` or `asic_config/facebook/<file>` | The variant's `raw_asic_config` in `asic_config.json` (from `defaults`, overridable per variant; `null` selects the generated file). Used instead of the generated file for vendor-provided configs such as an NVIDIA SDK XML. Key-value configs become one entry keyed by the file name; JSON and YAML load like an override. |
| ASIC config override | Any file | `asicConfigOverride` in the manifest, or `--asic-config-file` on the command line. Replaces the generated or raw ASIC config and skips the metadata check. |
| Link topology | `forwarding_stack/link_topology/<variant>.csv` | `linkTopologyVariant`; no topology when omitted. |
| Feature defaults | `fboss/configs/platforms/generic/forwarding_stack/agent/feature_default_command_args_config.json` | Shared by all platforms. |

If the platform has no `platform_mapping/generated/platform_descriptor.json`
and no `platformMappingVariant` is set, the generator searches the platform
directory for descriptors whose mode names include the platform. All matches
must agree on ASIC type and number of switch ASICs.

## Limits

- **Multi-NPU platforms.** The generated switch settings must contain one
  switch per ASIC in the platform descriptor, but the ASIC config is written
  only to `asicConfig.common`. Per-NPU ASIC payloads (`asicConfig.npuEntries`)
  are not generated, so platforms that need a different ASIC config per NPU
  aren't supported yet.
- **One ASIC type per platform.** All switches on a platform must share one
  ASIC type.
- **Single-profile mode** can't select a link topology, a platform-mapping
  variant or a CPU type. Declare those in the manifest.

## CLI reference

```shell
fboss2 config gen agent --fboss-root FBOSS_DIR_PATH [options]
```

`FBOSS_DIR_PATH` is the path to the `fboss/` directory of your checkout. See
[Running fboss2](./overview.md#running-fboss2) for how to build `fboss2`, or
how to run it with Buck at Meta.

### Modes

| `--platform` | `--profile` | Mode |
|---|---|---|
| omitted | omitted | Manifest mode for every platform with a `config_generation.json`. |
| set | omitted | Manifest mode for one platform. |
| set | set | Single-profile mode: write one `agent.conf` from command-line options. Manifest outputs aren't touched. |
| omitted | set | Invalid. |

### Options

| Option | Mode | Description |
|---|---|---|
| `--fboss-root <path>` | All | Path to the `fboss/` source directory. Required. |
| `--platform <name>` | All | Platform directory name, for example `wedge800bact`. |
| `--verify` | Manifest | Compare expected outputs with the checked-in files without changing them. Can't be combined with `--profile`. |
| `--profile <name>` | Single | `default`, `hw_test`, `benchmark` or `link_test`. Requires `--platform`. |
| `--asic-config-variant <name>` | Single | ASIC config variant from `asic_config.json`. Defaults to the profile name. Can't be combined with `--asic-config-file`. |
| `--asic-config-file <path>` | Single | Use this ASIC config file instead of the generated one. Requires `--asic-config-type`. |
| `--asic-config-type <type>` | Single | `key_value`, `json` or `yaml`. JSON accepts raw vendor JSON or a `{"common": {"jsonConfig": ...}}` wrapper. Requires `--asic-config-file`. |
| `--features <a,b>` | Single | Comma-separated feature names to enable in addition to the auto-enabled ones. Names must exist in the [feature defaults](./schema_field_reference.md#feature-defaults). |
| `--reference-config-file <path>` | Single | Compare the generated config with an existing one (see below). |
| `--output-dir <path>` | Single | Directory for `agent.conf`; created if needed. Defaults to a new directory under `/tmp/fboss2/config-gen/`. |

Options marked Single are rejected in manifest mode.

### Single-profile mode

Use single-profile mode to iterate before changing the manifest, for example
to try an ASIC config file that isn't checked in yet:

```shell
fboss2 config gen agent --fboss-root FBOSS_DIR_PATH --platform wedge800bact \
  --profile hw_test --asic-config-file /tmp/hw_test.yml --asic-config-type yaml \
  --output-dir /tmp/wedge800bact-hw-test
```

The command always writes a file named `agent.conf` and never overwrites one:
if `agent.conf` already exists in the output directory, the command fails.
Use a new directory for each run.

### Comparing with a reference config

`--reference-config-file` compares the generated config with an existing one,
for example a config being migrated to generation. The result is one of:

- `BYTE_MATCH`: the files are identical.
- `SEMANTIC_MATCH`: the configs are equal after both are read with the current
  `AgentConfig` schema, embedded YAML and JSON ASIC payloads are compared
  structurally, and these paths are ignored:
  `defaultCommandLineArgs.platform_descriptor_config_path`,
  `defaultCommandLineArgs.use_raw_platform_mapping`,
  `platform.portIdToPortAssignment`, `sw.sdkVersion` and
  `sw.switchSettings.needL2EntryForNeighbor`. The output lists the ignored
  paths and the formatting-only differences.
- `CONTENT_MISMATCH`: the command fails and lists the differing paths.

## Troubleshooting

| Error | Cause and fix |
|---|---|
| `Agent generated configurations ... are out of date:` | A checked-in output differs from what the inputs produce. Run the regenerate command printed after the `Missing:` / `Stale:` / `Obsolete:` lists and commit the result. Build `fboss2` from the same checkout. |
| `ASIC config variant '<v>' does not exist for platform '<p>'` | The entry's `asicConfigVariant` (or the default, the lowercase profile name) isn't in `asic_config.json`. Add the variant, or set `asicConfigVariant` to an existing one. |
| `Generated ASIC config does not exist: <path>` | The variant is declared, but its output wasn't generated. Run the [ASIC config v3](/docs/developing/asic_config_v3/overview) generator for the platform. |
| `Generated platform descriptor does not exist for platform '<p>'` | Platform mapping outputs are missing. Add `<platform>_platform_descriptor.csv` and run [platform mapping generation](/docs/developing/platform_mapping). |
| `Link topology variant '<v>' does not exist for platform '<p>': <path>` | Add `forwarding_stack/link_topology/<v>.csv`, or fix `linkTopologyVariant`. |
| `<file> row N: ...` | A link-topology row is invalid. See the [CSV rules](./schema_field_reference.md#link-topology-csv). |
| `Unknown feature '<f>'; ...` | A manifest `features` entry or `--features` name isn't in the feature defaults file. |
| `Command-line argument '<a>' has conflicting values ...` | Two enabled features, or a profile default and a feature, set one argument to different values. Change the conditions so only one applies. |
| `Duplicate config option for <SERVICE>, and <PROFILE>` | Two entries share a profile and `variant`. Give one a distinct `variant`. |
| `profile must use a Thrift enum name` or `Unknown profile enum name: <n>` | Manifest enum values are case-sensitive Thrift names: `DEFAULT`, `HW_TEST`, `BENCHMARK`, `LINK_TEST`. (The `--profile` option uses lowercase names.) |
| `Unknown field '<name>' at $.<path>` | The manifest has a misspelled or unsupported field. |
| A previously generated file disappeared | Manifest mode deletes outputs that are no longer declared. Restore the entry if the file is still needed. |
| `Generated <n> NPU switch settings for a platform descriptor with <m> switch ASICs` | The platform descriptor's `numSwitchAsics` doesn't match the generated switch settings. Check the descriptor CSV. See also [Limits](#limits). |
