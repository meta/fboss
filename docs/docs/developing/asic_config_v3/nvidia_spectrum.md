---
sidebar_position: 4
---

# NVIDIA Spectrum

NVIDIA Spectrum platforms use an SDK XML file, provided by NVIDIA or by the
system vendor, as their ASIC configuration. `asic_config_v3` does not generate
this file. Each platform registers its XML in `asic_config.json`, and the file
is used unchanged. The shared framework, including platform discovery,
variants, and schema validation, is described in the [Overview](./overview.md).

## Design

A generator adds value when a configuration is built from shared templates and
platform data. The Spectrum SDK XML is maintained by NVIDIA or the system
vendor as a complete file per platform and is rarely changed, so
`asic_config_v3` treats it as a raw, vendor-provided input:

- The platform's `asic_config.json` names the XML file with `raw_asic_config`.
- The generator skips variants with a raw ASIC config, so NVIDIA platforms need
  no registered generator and produce nothing under `generated/`.
- The schema validator checks `asic_config.json` against
  `nvidia_spectrum_platform_config.schema.json`, selected through
  `schemas/nvidia.schema_targets.json`.

## Platform input

Minipack3N's `asic_config.json`:

```json
{
  "platform_name": "minipack3n",
  "vendor": "nvidia",
  "asic": "spectrum4",
  "defaults": {
    "asic_config_params": {
      "config_type": "KEY_VALUE_CONFIG"
    },
    "raw_asic_config": "minipack3n.xml"
  },
  "variants": {
    "default": {}
  }
}
```

| Field | Description |
|---|---|
| `vendor` | Always `nvidia`. |
| `asic` | `spectrum4` or `spectrum6`. |
| `asic_config_params.config_type` | `KEY_VALUE_CONFIG` for an SDK XML file. |
| `raw_asic_config` | File name of the XML in the platform's `asic_config/` directory. Set in `defaults` and inherited by every variant; a variant can name a different file. |
| `variants` | At least one variant, usually only `default`. |

## Managing the XML files

- Store the XML beside `asic_config.json`, in
  `fboss/configs/platforms/<system_vendor>/<platform>/asic_config/`.
- Commit the file exactly as NVIDIA or the system vendor provides it. To update
  it, replace the whole file with the new version; do not edit it by hand.
- A variant that needs a different XML adds its own file and names it:

  ```json
  "variants": {
    "default": {},
    "<variant>": {"raw_asic_config": "<platform>_<variant>.xml"}
  }
  ```

- After adding or changing a platform, validate its input:

  ```shell
  python3 -m fboss.lib.asic_config_v3.test.validate_asic_configs_schemas \
    --fboss-root "$PWD/fboss"
  ```

## Supported platforms

| Platform | ASIC | Variants |
|---|---|---|
| Minipack3N | `spectrum4` | `default` |
