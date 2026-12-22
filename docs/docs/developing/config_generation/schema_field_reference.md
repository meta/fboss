---
sidebar_position: 3
---

# Schema Field Reference

This page lists every field of the files that `fboss2 config gen` reads:

- [`config_generation.json`](#config_generationjson): one per platform, which
  outputs to generate.
- [Link-topology CSV](#link-topology-csv): one per link-test setup, which
  ports are cabled together.
- [Feature defaults](#feature-defaults): one shared file, which Agent
  command-line arguments each profile, ASIC type and platform gets.

Schemas are defined in Thrift under
`fboss/configs/platforms/generic/forwarding_stack/`
(`config_generation.thrift` and `feature_default_command_args.thrift`).
Unknown JSON fields are rejected.

## `config_generation.json`

Location: `fboss/configs/platforms/<vendor>/<platform>/forwarding_stack/config_generation.json`.
The platform directory name must be the lowercase form of the platform's
`PlatformType` enum entry (`wedge800bact` for `PLATFORM_WEDGE800BACT`).

```json
{
  "serviceToOptions": {
    "AGENT": [
      {"profile": "DEFAULT"},
      {"profile": "HW_TEST"},
      {"profile": "BENCHMARK", "asicConfigVariant": "benchmark"},
      {
        "profile": "LINK_TEST",
        "asicConfigVariant": "hw_test",
        "linkTopologyVariant": "link_test_default"
      },
      {
        "profile": "LINK_TEST",
        "variant": "stress_test",
        "asicConfigVariant": "hw_test",
        "linkTopologyVariant": "link_test_stress_test"
      }
    ]
  }
}
```

This is `accton/wedge800bact`'s manifest. It produces `default.conf`,
`hw_test.conf`, `benchmark.conf`, `link_test.conf` and
`link_test_stress_test.conf` under `forwarding_stack/generated/agent/`.

### Top-level fields

| Field | Type | Description |
|---|---|---|
| `serviceToOptions` | map of service → list of options | `AGENT` is the only service. Each option produces one output file. At least one service with at least one option is required. |

### Option fields

Enum values are case-sensitive Thrift names. String selectors must be a
single non-empty path component.

| Field | Type | Default | Description |
|---|---|---|---|
| `profile` | `DEFAULT`, `HW_TEST`, `BENCHMARK`, `LINK_TEST` | Required | Generation behavior (see [Profiles](./agent.md#profiles)) and the base of the output filename. |
| `variant` | string | none | Suffix that distinguishes several outputs with the same profile: the output is `<profile>_<variant>.conf`. It doesn't change how the config is generated. Each (`profile`, `variant`) pair must be unique. |
| `asicConfigVariant` | string | lowercase profile name | Variant in `asic_config/asic_config.json`. Link tests commonly reuse `hw_test`. Can't be combined with `asicConfigOverride`. |
| `linkTopologyVariant` | string | none | Name of a CSV file, without `.csv`, in `forwarding_stack/link_topology/`. |
| `platformMappingVariant` | string | base platform mapping | Directory under `variants/` whose `platform_mapping/generated/` files to use. |
| `asicConfigOverride` | object | none | Use an existing ASIC config file instead of a generated variant (fields below). |
| `features` | list of strings | none | [Feature](#feature-defaults) names to enable regardless of their `autoEnableWhen` conditions. Auto-enabled features still apply. Must not be empty when set. |
| `platformCPUType` | `INTEL`, `AMD` | none | Selects CPU-specific settings, such as the switch connection handles. |

`variant` and `linkTopologyVariant` are independent: in the example,
`variant: "stress_test"` names the output file, and
`linkTopologyVariant: "link_test_stress_test"` selects the topology inside it.

### `asicConfigOverride` fields

This provides the alternative solution to allow users skip asic_config_v3 generated configs but use Asic Vendor provided asic config to generate agent.conf.

| Field | Type | Default | Description |
|---|---|---|---|
| `asicConfigFile` | string | Required | Path to the ASIC config file. |
| `asicConfigType` | `KEY_VALUE_CONFIG`, `JSON_CONFIG`, `YAML_CONFIG` | Required | Format of the file. |
| `relativeToFbossRoot` | bool | `true` | When `true`, the path is relative to `--fboss-root` and must not contain `..`. When `false`, it must be absolute. |

## Link-topology CSV

Location: `fboss/configs/platforms/<vendor>/<platform>/forwarding_stack/link_topology/<name>.csv`,
selected by `linkTopologyVariant: "<name>"`.

```csv
portA,portB,profile,hasTransceiver
eth1/1/1,eth1/2/1,PROFILE_800G_8_PAM4_RS544X2N_OPTICAL,true
eth1/33/1,eth1/33/1,PROFILE_100G_4_NRZ_RS528_OPTICAL,true
eth1/34/1,,PROFILE_100G_4_NRZ_RS528_OPTICAL,false
```

| Column | Required | Description |
|---|---|---|
| `portA` | Yes | A port name from the platform mapping. |
| `portB` | No | Empty: the peer is outside the switch (no expected LLDP peer). Same as `portA`: a loopback. Another port: the two ports are cabled to each other. |
| `profile` | Yes | A concrete `PortProfileID` name, applied to both ports. `PROFILE_DEFAULT` isn't allowed. |
| `hasTransceiver` | Yes | `true` or `false` (lowercase). |

Rules:

- The header row must be exactly `portA,portB,profile,hasTransceiver`.
- Every row has exactly four columns. Cells are trimmed; blank lines are
  skipped. The file must contain at least one row.
- A port can appear in only one row, except in a loopback row, where it
  appears as both `portA` and `portB`.
- Ports not listed stay in the generated config, disabled. See
  [`LINK_TEST` topology and addresses](./agent.md#link_test-topology-and-addresses).

Errors name the file and row, for example
`link_test_default.csv row 4: portB appears in more than one link`.

## Feature defaults

Location: `fboss/configs/platforms/generic/forwarding_stack/agent/feature_default_command_args_config.json`.

This one file decides the Agent command-line arguments
(`defaultCommandLineArgs`) in every generated config. It's shared by all
platforms; vendors and Meta both edit it, so everyone generates from the same
rules. A new ASIC type or platform that needs a feature must be added here.

```json
{
  "profileDefaultArgs": {
    "hw_test": {
      "check_wb_handles": "true",
      "counter_refresh_interval": "0"
    }
  },
  "features": {
    "sai_user_defined_trap": {
      "args": {"sai_user_defined_trap": "true"},
      "autoEnableWhen": [
        {
          "configProfiles": {"included": ["default", "link_test"]},
          "asicTypes": {
            "included": ["ASIC_TYPE_TOMAHAWK5", "ASIC_TYPE_CHENAB"]
          }
        }
      ]
    }
  }
}
```

(Shortened from the real file.)

### Top-level fields

| Field | Type | Description |
|---|---|---|
| `profileDefaultArgs` | map of lowercase profile name → map of argument → value | Arguments every config of that profile gets. |
| `features` | map of feature name → feature | Named groups of arguments, enabled by conditions or explicitly. |

### Feature fields

| Field | Type | Description |
|---|---|---|
| `args` | map of argument → value | Arguments the feature sets. Must not be empty. |
| `autoEnableWhen` | list of conditions | Optional. The feature is enabled automatically when any condition matches. If omitted, the feature is enabled only when named in a manifest `features` list or in `--features`. |

### Condition fields

Each condition has one or more of these dimensions. All dimensions present in
a condition must match.

| Field | Values | Description |
|---|---|---|
| `configProfiles` | lowercase profile names: `default`, `hw_test`, `benchmark`, `link_test` | Profiles the condition applies to. |
| `asicTypes` | `cfg::AsicType` names, such as `ASIC_TYPE_TOMAHAWK5` | ASIC types the condition applies to. |
| `platforms` | `PlatformType` names, such as `PLATFORM_WEDGE800BACT` | Platforms the condition applies to. |
| `comment` | string | Free text; ignored. |

Each dimension takes `included` and/or `excluded` lists:

- A value in `excluded` never matches.
- If `included` is set, only its values match; if it's omitted, every value
  not in `excluded` matches.
- A value can't be in both lists, and a list that is present must not be
  empty.

### How arguments are combined

1. Start with `profileDefaultArgs` for the profile.
2. Add the `args` of each enabled feature, in alphabetical order of feature
   name. A feature is enabled if any of its conditions match, or if it's
   named in the manifest's `features` or in `--features`.
3. Setting one argument twice to the same value is fine. Setting it to two
   different values is an error:
   `Command-line argument '<a>' has conflicting values '<old>' and '<new>' from <source>`.

Naming a feature that doesn't exist is an error:
`Unknown feature '<f>'; explicit features must name an entry in the features map of the feature default command-args config`.

### Adding a new ASIC type

When a platform brings an ASIC type that isn't in this file yet, review each
feature whose `asicTypes.included` list contains a similar ASIC, and add the
new type where the feature applies. For example, to enable
`sai_user_defined_trap` for a new ASIC, add its `ASIC_TYPE_*` name to that
feature's `asicTypes.included` list. Then regenerate every affected platform
(`fboss2 config gen agent --fboss-root FBOSS_DIR_PATH` without `--platform`) and commit
the changed outputs with the edit.
