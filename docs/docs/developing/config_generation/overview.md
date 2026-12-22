---
sidebar_position: 1
---

# Overview

`fboss2 config gen` generates FBOSS service configurations from inputs
checked into the FBOSS repository. Each service has its own subcommand; the
FBOSS Agent is the first supported service:

```shell
fboss2 config gen agent --help
```

Meta engineers and platform vendors run the same command on the same public
inputs. Changes to source data and to generated outputs are reviewed together,
and CI checks that the checked-in outputs are current. A new platform's
configurations can be produced and fixed entirely from the public repository.

The pages in this section are reference material:

- [Agent](./agent.md): profiles, how inputs are resolved, command-line
  reference, and troubleshooting.
- [Schema Field Reference](./schema_field_reference.md): the
  `config_generation.json` manifest, link-topology CSV files, and shared
  feature defaults.

<!-- Diagram source: static/img/developing/config_generation/agent_config_generation_workflow.mmd
     (Mermaid). Edit it at https://mermaid.live, then export the PNG. -->
![Platform mapping, ASIC config v3, manifest, link-topology, and shared policy inputs are assembled by fboss2 into four Agent configuration profiles.](/img/developing/config_generation/agent_config_generation_workflow.png)

## Ownership boundaries

`fboss2 config gen` assembles service configurations. It does not replace the
generators of its inputs: Agent generation reads the outputs of
[platform mapping generation](/docs/developing/platform_mapping) and
[ASIC config v3](/docs/developing/asic_config_v3/overview) and does not
rebuild either.

Generated configurations are platform baselines. Deployment systems may still
add switch identity, role, site topology or other environment-specific
policy that a portable configuration intentionally leaves out.

## Platform directory contract

A platform with declared configurations has this layout. The example is
`accton/wedge800bact`:

```text
fboss/configs/platforms/accton/wedge800bact/
├── platform_mapping/
│   ├── wedge800bact_*.csv
│   └── generated/
│       ├── platform_descriptor.json
│       ├── platform_mapping.json
│       ├── port_id_to_port_assignment.json
│       └── raw_platform_mapping.json
├── asic_config/
│   ├── asic_config.json
│   └── generated/
│       └── default.yml, hw_test.yml, benchmark.yml
├── platform_stack/            (platform services configs; not covered here)
└── forwarding_stack/
    ├── config_generation.json
    ├── link_topology/
    │   └── link_test_default.csv, link_test_stress_test.csv
    └── generated/
        └── agent/
            └── default.conf, hw_test.conf, benchmark.conf,
                link_test.conf, link_test_stress_test.conf
```

Files under any `generated/` directory are tool-owned. Don't edit them by
hand: change the source input and regenerate.

## Running fboss2

`fboss2 config gen` only reads and writes files in your FBOSS checkout. It
doesn't need a switch, an ASIC SDK or a running Agent: run it on any Linux
build host or in the FBOSS build container.

Changing platform inputs doesn't require rebuilding `fboss2`. Build the latest
`fboss2` once, then run the binary against your checkout.

### External (OSS)

1. Set up and enter the build container as described in
   [Building FBOSS on Containers](../../build/Building_FBOSS_on_containers.md).
   Your checkout is mounted at `/var/FBOSS/fboss`.
2. Build only the `fboss2` target from your checkout:

   ```bash
   cd /var/FBOSS/fboss
   ./fboss/oss/scripts/run-getdeps.py build \
     --allow-system-packages \
     --build-type MinSizeRel \
     --extra-cmake-defines='{"CMAKE_CXX_STANDARD": "20", "RANGE_V3_TESTS": "OFF", "RANGE_V3_PERF": "OFF"}' \
     --scratch-path /var/FBOSS/tmp_bld_dir \
     --src-dir . \
     --cmake-target fboss2 \
     fboss
   ```

3. Put the binary on your `PATH` and go to the repository root:

   ```bash
   export PATH=/var/FBOSS/tmp_bld_dir/build/fboss:$PATH
   cd /var/FBOSS/fboss
   ```

4. Generate and verify a platform's configurations, with `FBOSS_DIR_PATH` set
   to `fboss` (the checkout's `fboss/` directory, relative to the repository
   root):

   ```bash file=./static/code_snips/gen_agent_config_oss.sh
   ```

### Internal (Meta)

From an internal checkout, where `FBOSS_DIR_PATH` is the path to its `fboss/`
directory:

```bash file=./static/code_snips/gen_agent_config_internal.sh
```

The rest of this section's examples use `fboss2 config gen agent ...`. With
Buck, put the same arguments after `buck2 run fbcode//fboss/cli/fboss2:fboss2 --`.

## Generate and verify

`fboss2 config gen agent` has three manifest operations:

| Command | Effect |
|---|---|
| `--platform wedge800bact` | Generate every output declared in that platform's `config_generation.json`. |
| no `--platform` | Generate the declared outputs of every platform that has a manifest. |
| `--verify` (with or without `--platform`) | Report missing, stale and obsolete outputs without changing any file. |

Generation is all-or-nothing. Every declared configuration is built in memory
first; if any declaration fails, no file is changed. Then each output is
written atomically, and any file in `generated/agent/` that is no longer
declared is deleted. Renaming or removing a manifest entry therefore deletes
its old output; commit the deletion with the manifest change.

On success the command prints `Generated Agent configurations:` followed by
the written paths.

`--verify` regenerates every output in memory and compares it byte for byte
with the checked-in file. When everything matches it prints
`Agent generated configurations are up to date.` Otherwise it fails and lists
the paths under `Missing:`, `Stale:` and `Obsolete:`, followed by the command
that regenerates them.

The public GitHub check **Verify Generated Agent Configs** runs
`fboss2 config gen agent --verify` for every platform on pull requests that
change platform inputs, generated outputs or the generator, and twice a day.
A pull request with stale generated configurations fails this check.

See the [command-line reference](./agent.md#cli-reference) for every option,
including the single-profile mode used while developing.

For step-by-step recipes for the most common changes after bring-up (platform
mapping variants, ASIC features, command-line arguments and link topologies),
see [Common Changes](./common_changes.md).
