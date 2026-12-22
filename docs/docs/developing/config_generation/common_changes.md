---
sidebar_position: 4
---

# Common Changes

import Tabs from '@theme/Tabs';
import TabItem from '@theme/TabItem';

Platform configuration keeps changing after bring-up. This page walks through
the four most common changes, from the inputs to the generated Agent
configurations:

1. [Add a platform mapping variant](#add-a-platform-mapping-variant)
2. [Enable an ASIC feature with a new ASIC config variant](#enable-an-asic-feature-with-a-new-asic-config-variant)
3. [Change the Agent command-line arguments](#change-the-agent-command-line-arguments)
4. [Change the link topology](#change-the-link-topology)

Every change follows the same rules:

- Edit only the inputs. Never edit a file under a `generated/` directory by
  hand.
- Rerun every generator downstream of the input you changed: platform mapping,
  then ASIC config, then `fboss2 config gen agent`.
- Check the result with `fboss2 config gen agent --fboss-root FBOSS_DIR_PATH --verify`.
- Commit the inputs and all regenerated outputs in the same pull request.

In the examples, `<vendor>` and `<platform>` are the platform's directory
names under `fboss/configs/platforms/`, and paths are relative to
`fboss/configs/platforms/<vendor>/<platform>/` unless they start with
`fboss/`. Run the commands from the root of the FBOSS repository.

Each command is shown for external (OSS) checkouts and for internal (Meta)
checkouts; pick the tab that matches yours. In the commands, replace
`PLATFORM_NAME` with your platform's directory name and `FBOSS_DIR_PATH` with
the path to the `fboss/` directory of your checkout. See
[Running fboss2](./overview.md#running-fboss2) for how to build or run
`fboss2`.

Pull requests run these GitHub checks, each of which fails when a generated
output is missing or out of date:

| Check | Covers |
|---|---|
| **Build & Run Platform Mapping Generation Verification** | `platform_mapping/generated/` and `variants/<variant>/platform_mapping/generated/` |
| **Verify Generated ASIC Configs** | `asic_config/generated/` |
| **Verify Generated Agent Configs** | `forwarding_stack/generated/agent/` |

## Add a platform mapping variant

Add a platform mapping variant when a platform ships in more than one hardware
configuration, such as a test fixture or a different tray, and the
configurations differ in their lane mapping or signal integrity settings. In
this example the variant is named `<platform>_<variant>`.

1. **Add the variant inputs** under
   `variants/<platform>_<variant>/platform_mapping/`. Add only the CSVs that
   differ from the base platform; the others are inherited. Variant CSVs keep
   the base platform's filename prefix:

   ```text
   variants/<platform>_<variant>/platform_mapping/
   ├── <platform>_si_settings.csv
   ├── <platform>_static_mapping.csv
   └── <platform>_<variant>_platform_descriptor.csv
   ```

2. **Add a platform descriptor for the variant**, named with the variant's
   own prefix. Its last column, `Variant_Attributes`, lists boolean Agent
   flags as `flag=value` pairs separated by `;`. At runtime, the Agent selects
   this variant's platform mapping only when every listed flag has the listed
   value. For example, a test fixture variant:

   ```csv
   System_Vendor,Platform_Type,Product_Name_Prefixes,Mode_Names,Asic_Type,Variant_Attributes
   <vendor>,PLATFORM_<PLATFORM>,<PRODUCT_NAME_PREFIX>,<platform>,ASIC_TYPE_<ASIC>,test_fixture=true
   ```

   The flag itself is set in the generated config through the feature
   defaults; see [Add a platform to an existing feature](#add-a-platform-to-an-existing-feature).

3. **Register the variant** in `fboss/lib/platform_mapping_v2/gen.py`, in
   `OSS_MULTI_NPU_SUPPORTED_PLATFORMS` and `_RAW_PLATFORM_MAPPING_FAMILIES`.
   See [Registering a new platform](../platform_mapping.md#registering-a-new-platform).

4. **Generate the platform mapping** for the variant, which writes
   `variants/<platform>_<variant>/platform_mapping/generated/`:

   Set `PLATFORM_NAME` to the variant name, `<platform>_<variant>`:

   <Tabs groupId="fboss-checkout">
   <TabItem value="oss" label="External (OSS)">

   ```bash file=./static/code_snips/gen_platform_mapping_oss.sh
   ```

   </TabItem>
   <TabItem value="internal" label="Internal (Meta)">

   ```bash file=./static/code_snips/gen_platform_mapping_internal.sh
   ```

   </TabItem>
   </Tabs>

5. **Add an ASIC config variant** that reads the new platform mapping, in
   `asic_config/asic_config.json`:

   ```json
   "variants": {
     "<variant>": {
       "platform_mapping_name": "<platform>_<variant>",
       "asic_config_params": {
         "config_gen_type": "HW_TEST"
       }
     }
   }
   ```

   Then generate the ASIC config, which writes
   `asic_config/generated/<variant>.<extension>`:

   <Tabs groupId="fboss-checkout">
   <TabItem value="oss" label="External (OSS)">

   ```bash file=./static/code_snips/gen_asic_config_oss.sh
   ```

   </TabItem>
   <TabItem value="internal" label="Internal (Meta)">

   ```bash file=./static/code_snips/gen_asic_config_internal.sh
   ```

   </TabItem>
   </Tabs>

6. **Select both variants** in the Agent entry in
   `forwarding_stack/config_generation.json`:

   ```json
   {
     "profile": "HW_TEST",
     "asicConfigVariant": "<variant>",
     "platformMappingVariant": "<platform>_<variant>"
   }
   ```

7. **Generate and verify** the Agent configurations:

   <Tabs groupId="fboss-checkout">
   <TabItem value="oss" label="External (OSS)">

   ```bash file=./static/code_snips/gen_agent_config_oss.sh
   ```

   </TabItem>
   <TabItem value="internal" label="Internal (Meta)">

   ```bash file=./static/code_snips/gen_agent_config_internal.sh
   ```

   </TabItem>
   </Tabs>

Commit the variant inputs, the `gen.py` change, `asic_config.json`,
`config_generation.json` and every regenerated file.

## Enable an ASIC feature with a new ASIC config variant

Add an ASIC config variant when a platform needs an ASIC feature that its
existing configurations don't turn on, without changing those configurations.
The example adds VXLAN tunnel support.

ASIC features are defined once per ASIC and turned on per variant. The ASIC
file, `fboss/configs/asic_vendors/<vendor>/<family>/asics/<asic>.json`,
defines a feature's settings in a defaults block and applies them through a
[conditional setting](../asic_config_v3/overview.md#conditional-settings)
when a variant turns on the feature. For VXLAN, the settings are in
`vxlan_defaults` and the feature is `enable_vxlan`. If your ASIC doesn't
define the feature yet, add it to the ASIC file first.

1. **Add the ASIC config variant** in `asic_config/asic_config.json`:

   ```json
   "variants": {
     "default": {},
     "default_vxlan": {
       "features": {
         "enable_vxlan": true
       }
     }
   }
   ```

   Everything the new variant doesn't declare is inherited from `defaults`, so
   `default_vxlan` matches `default` apart from the VXLAN settings.

2. **Generate the ASIC config**, which writes
   `asic_config/generated/default_vxlan.<extension>`:

   <Tabs groupId="fboss-checkout">
   <TabItem value="oss" label="External (OSS)">

   ```bash file=./static/code_snips/gen_asic_config_oss.sh
   ```

   </TabItem>
   <TabItem value="internal" label="Internal (Meta)">

   ```bash file=./static/code_snips/gen_asic_config_internal.sh
   ```

   </TabItem>
   </Tabs>

3. **Add an Agent entry** that uses the new variant, in
   `forwarding_stack/config_generation.json`:

   ```json
   {
     "profile": "DEFAULT",
     "variant": "vxlan",
     "asicConfigVariant": "default_vxlan"
   }
   ```

   `variant` names the output file, `default_vxlan.conf`, so it doesn't
   replace the existing `default.conf`.

4. **Generate and verify**:

   <Tabs groupId="fboss-checkout">
   <TabItem value="oss" label="External (OSS)">

   ```bash file=./static/code_snips/gen_agent_config_oss.sh
   ```

   </TabItem>
   <TabItem value="internal" label="Internal (Meta)">

   ```bash file=./static/code_snips/gen_agent_config_internal.sh
   ```

   </TabItem>
   </Tabs>

An ASIC file can also apply a feature's settings to every `HW_TEST` variant,
with a conditional setting on `config_gen_type`. Check the ASIC file: if it
does, Agent HW tests already have the feature and need no new variant.

## Change the Agent command-line arguments

The `defaultCommandLineArgs` of every generated configuration come from one
shared file,
`fboss/configs/platforms/generic/forwarding_stack/agent/feature_default_command_args_config.json`.
Its format is described in
[Feature defaults](./schema_field_reference.md#feature-defaults).

Because the file is shared, a change can affect every platform. Regenerate all
platforms by running these commands without `--platform`, and commit every
changed output:

<Tabs groupId="fboss-checkout">
<TabItem value="oss" label="External (OSS)">

```bash file=./static/code_snips/gen_agent_config_oss.sh
```

</TabItem>
<TabItem value="internal" label="Internal (Meta)">

```bash file=./static/code_snips/gen_agent_config_internal.sh
```

</TabItem>
</Tabs>

### Add a platform to an existing feature

To give a platform a feature that other platforms already use, add the
platform's `PlatformType` to the feature's `platforms.included` list. For
example, the `test_fixture` feature sets `--test_fixture=true` in `HW_TEST`
configs, which makes the Agent select a test fixture platform mapping variant
(see [Add a platform mapping variant](#add-a-platform-mapping-variant)):

```json
"test_fixture": {
  "args": {"test_fixture": "true"},
  "autoEnableWhen": [
    {
      "configProfiles": {"included": ["hw_test"]},
      "platforms": {"included": ["PLATFORM_<EXISTING>", "PLATFORM_<PLATFORM>"]}
    }
  ]
}
```

A feature that depends on the ASIC rather than the platform lists ASIC types
in `asicTypes.included` instead. See
[Adding a new ASIC type](./schema_field_reference.md#adding-a-new-asic-type).

### Add a feature for one platform

To set arguments that only one platform needs, add a feature whose condition
names that platform and the profiles it applies to. For example, a feature
that runs the platform's benchmark configs in a platform-specific mode:

```json
"<platform>_mode": {
  "args": {"mode": "<platform>"},
  "autoEnableWhen": [
    {
      "configProfiles": {"included": ["benchmark"]},
      "platforms": {"included": ["PLATFORM_<PLATFORM>"]}
    }
  ]
}
```

### Enable a feature for one configuration

To enable a feature in one generated configuration only, define it without
`autoEnableWhen` and name it in that entry's `features` list in
`config_generation.json`. For example, `srv6` has no `autoEnableWhen`, so this
entry generates a `default_srv6.conf` with `--srv6=true`:

```json
{
  "profile": "DEFAULT",
  "variant": "srv6",
  "features": ["srv6"]
}
```

A feature that sets an argument already set to a different value by the
profile defaults or another enabled feature fails generation with
`Command-line argument '<a>' has conflicting values`. Change the conditions so
that only one applies.

## Change the link topology

A link test setup's cabling is described by a CSV in
`forwarding_stack/link_topology/`, selected by an entry's
`linkTopologyVariant`. The format is described in
[Link-topology CSV](./schema_field_reference.md#link-topology-csv).

### Remove or add a link

When a cable breaks, delete its row from the CSV. Both ports stay in the
generated config, disabled:

```diff
 portA,portB,profile,hasTransceiver
 eth1/1/1,eth1/2/1,PROFILE_400G_4_PAM4_RS544X2N_OPTICAL,true
-eth1/3/1,eth1/4/1,PROFILE_400G_4_PAM4_RS544X2N_OPTICAL,true
 eth1/5/1,eth1/6/1,PROFILE_400G_4_PAM4_RS544X2N_OPTICAL,true
```

When the cable is repaired, or a new one is added, add the row back. Only the
configurations that use this CSV change.

### Change a link's speed

Change the row's `profile` to another `PortProfileID`. The profile applies to
both ports. When the new profile uses more lanes, the breakout ports it
subsumes are removed from the generated config, together with their VLANs and
interfaces.

### Add a new test setup

To describe a second setup, add a CSV, for example
`link_topology/link_test_stress_test.csv`, and a `LINK_TEST` entry with its
own `variant`:

```json
{
  "profile": "LINK_TEST",
  "variant": "stress_test",
  "asicConfigVariant": "hw_test",
  "linkTopologyVariant": "link_test_stress_test"
}
```

This generates `link_test_stress_test.conf` next to the existing
`link_test.conf`.

After any topology change, generate and verify the platform:

<Tabs groupId="fboss-checkout">
<TabItem value="oss" label="External (OSS)">

```bash file=./static/code_snips/gen_agent_config_oss.sh
```

</TabItem>
<TabItem value="internal" label="Internal (Meta)">

```bash file=./static/code_snips/gen_agent_config_internal.sh
```

</TabItem>
</Tabs>
