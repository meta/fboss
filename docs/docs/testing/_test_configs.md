:::tip Which test config to use

If your platform has a `forwarding_stack/config_generation.json`, use the Agent
configs generated from it. In the FBOSS package they are under
`share/configs/platforms/<vendor>/<platform>/forwarding_stack/generated/agent/`:

| Test | Generated config |
|---|---|
| Agent HW tests, SAI tests, invariant and scale tests | `hw_test.conf` |
| Agent benchmarks | `benchmark.conf` |
| Link tests | `link_test.conf`, or `link_test_<variant>.conf` for another test setup |

In the commands on this page, use that file in place of
`./share/hw_test_configs/$CONFIG`, `./share/hw_bench_configs/$CONFIG` or
`./share/link_test_configs/$CONFIG`. Platforms without a
`config_generation.json` keep using those directories until they are migrated.
QSFP test configs are not generated yet, so QSFP tests keep using
`./share/qsfp_test_configs/$CONFIG`.

See [Config Generation](/docs/developing/config_generation/overview) for how
the configs are generated.

:::
