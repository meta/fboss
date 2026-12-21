---
slug: /qsfp/precoding
---

# Precoding in FBOSS

## Current FBOSS Requirement

FBOSS currently requires precoding to be enabled everywhere on ports that run
at 200G per lane, in both directions on every segment of the link:

| Device | Directions | Where it is set |
|--------|------------|-----------------|
| Switch ASIC | Tx and Rx | `TX_PRECODING` and `RX_PRECODING` in the platform mapping, and `txPrecoding` and `rxPrecoding` in the `wedge_agent` config |
| Transceiver, system (host) side | Tx and Rx | `systemTx` and `systemRx` in the `qsfp_service` config |
| Transceiver, line (media) side | Tx and Rx | `lineTx` and `lineRx` in the `qsfp_service` config |

With precoding on at both ends of every segment, each transmitter and receiver
pair matches, including the far-end transceiver on the line side, which
follows the same requirement. Precoding at 100G per lane is handled
differently; see [Lane Rates](#lane-rates).

## Scope

This document explains what precoding is and the config changes a switch
vendor makes to enable it on an FBOSS platform. It covers:

- which lane rates precoding is expected on;
- the precoding settings in the platform mapping;
- the `wedge_agent` config that turns precoding on in the switch ASIC SerDes;
- the `qsfp_service` config that turns it on in the transceiver;
- how to check that precoding is applied.

## What is Precoding

At high lane rates, PAM4 receivers use a decision feedback equalizer (DFE).
When the DFE makes a wrong decision, that error feeds back into the next
decisions, so one error can turn into a burst of errors. A burst can be longer
than the FEC can correct.

Precoding (the `1/(1+D) mod 4` precoder in IEEE 802.3) limits this. The
transmitter encodes each PAM4 symbol relative to the one before it, and the
receiver decodes it the same way. A burst of DFE errors then turns into about
two symbol errors, one at the start of the burst and one at the end, which the
FEC can correct.

Both ends of a link segment have to agree: if the transmitter precodes, the
receiver has to decode, and if the transmitter doesn't precode, the receiver
must not decode. If the two ends disagree, the link doesn't come up, or it
comes up with a high error rate.

A port with an optical transceiver has three segments, and each one is set up
on its own:

```
 Switch ASIC                Transceiver                  Far end
+-----------+  host side   +-------------+  line side
| SerDes Tx |------------->| system Rx   |  (media)
|           |              |        line Tx |-------------> far-end line Rx
| SerDes Rx |<-------------| system Tx   |
+-----------+              |        line Rx |<------------- far-end line Tx
                           +-------------+
```

| Segment | Transmitter | Receiver |
|---------|-------------|----------|
| ASIC to transceiver | ASIC SerDes Tx (`wedge_agent`) | Transceiver system (host) Rx (`qsfp_service`) |
| Transceiver to ASIC | Transceiver system (host) Tx (`qsfp_service`) | ASIC SerDes Rx (`wedge_agent`) |
| Line | Transceiver line (media) Tx | Far-end transceiver line Rx |

Each device names Tx and Rx from its own point of view. So the transceiver's
system Rx pairs with the ASIC's Tx, and the transceiver's system Tx pairs with
the ASIC's Rx.

FBOSS sets precoding explicitly on both sides of the host side link:
`wedge_agent` programs the ASIC SerDes, and `qsfp_service` programs the
transceiver.

## Lane Rates

| Lane rate | Precoding |
|-----------|-----------|
| 200G per lane (for example 200G-1, 400G-2, 800G-4, 1.6T-8) | Expected to be enabled. |
| 100G per lane (for example 100G-1, 400G-4, 800G-8) | Expected to be disabled. |

Enable precoding on the ports and lanes that run at 200G per lane, and leave it
disabled on the ones that run at 100G per lane.

Enabling precoding at 100G per lane needs Meta approval. If a setup needs it
at 100G per lane, reach out to Meta before changing the configs.

## Meta Software Pieces

| Piece | Role in precoding |
|-------|-------------------|
| **Platform mapping** | Per-platform JSON, generated from CSV files, that describes the ports, lanes and SerDes signal integrity (SI) settings. The SI settings carry the per-lane precoding values that `wedge_agent` programs into the ASIC. See [Platform Mapping Config Generation](../../developing/platform_mapping.md). |
| **`wedge_agent`** | The switch agent. It programs the switch ASIC through SAI. For each port, its config says whether to apply the platform mapping's Tx and Rx precoding values to the ASIC SerDes. Config: `/etc/coop/agent.conf`. |
| **`qsfp_service`** | Manages the transceivers. For each port, its config says which precoding directions to enable in the transceiver. It applies them when it programs the port, and publishes the configured and operational state. Config: `/etc/coop/qsfp.conf`. |
| **FSDB** | The FBOSS state database. `qsfp_service` publishes the transceiver state, including precoding, to FSDB. |

The agent and `qsfp_service` configs are set separately. Nothing keeps the two
in sync, so the vendor has to set them so that each segment's two ends match.

## Transceiver Requirements

- The transceiver must be CMIS managed and support precoding override on the
  side to be configured. `qsfp_service` detects the support when it discovers
  the module, and only sets the sides the module reports as supported.
- `qsfp_service` doesn't support precoding on modules with more than 8 lanes.

## Platform Mapping Settings

The ASIC side precoding values come from the platform mapping. They are
columns of the platform's SI settings CSV
(`fboss/configs/platforms/<vendor>/<platform>/platform_mapping/<platform>_si_settings.csv`).
See [Platform Mapping Config Generation](../../developing/platform_mapping.md) for
the full file format.

| Column | Description |
|--------|-------------|
| **TX_PRECODING** | `1` to enable precoding on the ASIC SerDes Tx of this lane, `0` to disable it. Empty leaves it at the SDK default. |
| **RX_PRECODING** | `1` to enable precoding (the decoder) on the ASIC SerDes Rx of this lane, `0` to disable it. Empty leaves it at the SDK default. |
| **RX_REACH** | Receiver reach of the lane: `0` for normal reach, `1` for extended reach. `wedge_agent` only programs it on ports with Rx precoding enabled. |

`LANE_SPEED(mbps)` and `MEDIA_TYPE` select which port profiles a row applies
to, as for any other SI setting. Set `TX_PRECODING` and `RX_PRECODING` to `1`
on the rows with `LANE_SPEED(mbps)` `200000`, and leave them empty (or `0`) on
the rows with `100000`. The rows below are an example for the first two lanes
of core 0; the `TX_*` values are placeholders for the platform's own SI
settings:

```csv
SLOT_ID,CHIP_ID,CHIP_TYPE,CORE_ID,CORE_TYPE,CORE_LANE,LANE_SPEED(mbps),MEDIA_TYPE,TCVR_VENDOR,NIC_VENDOR,CABLE_LENGTH(m),TX_PRE3,TX_PRE2,TX_PRE1,TX_MAIN,TX_POST1,TX_POST2,TX_POST3,RX_CTLE_CODE,RX_DSP_MODE,RX_AFE_TRIM,TX_PRECODING,RX_PRECODING,RX_REACH
1,1,NPU,0,TH6_NIF,0,200000,BACKPLANE,,,,0,0,0,148,0,0,0,,,,1,1,1
1,1,NPU,0,TH6_NIF,1,200000,BACKPLANE,,,,0,0,0,148,0,0,0,,,,1,1,1
1,1,NPU,0,TH6_NIF,0,100000,BACKPLANE,,,,0,0,0,148,0,0,0,,,,,,
1,1,NPU,0,TH6_NIF,1,100000,BACKPLANE,,,,0,0,0,148,0,0,0,,,,,,
```

After editing the CSV, regenerate the platform mapping with
`fboss/lib/platform_mapping_v2/run-helper.sh --platform-name <platform>`. The
values end up in the `tx` and `rx` settings of each `iphy` pin of the port
profile:

```json
"pins": {
  "iphy": [
    {
      "id": {"chip": "NPU-TH6_NIF-slot1/chip1/core0", "lane": 0},
      "tx": {"pre": 0, "pre2": 0, "main": 148, "post": 0, "post2": 0, "post3": 0, "pre3": 0, "precoding": 1},
      "rx": {"rxReach": 1, "precoding": 1}
    },
    ...
  ]
}
```

The platform mapping only holds the values. `wedge_agent` doesn't program them
until the port's agent config enables precoding.

## wedge_agent Config

Enable precoding per port in the agent config (`/etc/coop/agent.conf` on the
switch), with these fields of the port's entry in `sw.ports`:

| Field | Description |
|-------|-------------|
| `txPrecoding` | `true` to program the platform mapping's `TX_PRECODING` values into this port's SerDes Tx lanes. |
| `rxPrecoding` | `true` to program the platform mapping's `RX_PRECODING` (and `RX_REACH`) values into this port's SerDes Rx lanes. |

Set both to `true` on the ports that run at 200G per lane:

```json
{
  "sw": {
    "ports": [
      {
        "logicalID": 1,
        "name": "eth1/1/1",
        "txPrecoding": true,
        "rxPrecoding": true,
        ...
      }
    ]
  }
}
```

Notes:

- If a field is `false` or not set, `wedge_agent` doesn't program that
  attribute, and the SerDes keeps the SDK default.
- `wedge_agent` rejects a config that enables both `linkTraining` and
  precoding on the same port.
- The ASIC has to support SAI SerDes precoding (the `SAI_SERDES_PRECODING`
  feature in the ASIC's `HwAsic` class). Today this is Tomahawk5 and
  Tomahawk6. On other ASICs the fields have no effect.
- Changing either field reprograms the port's SerDes, which flaps the link.

## qsfp_service Config

Enable precoding per port in the `qsfp_service` config (`/etc/coop/qsfp.conf`
on the switch), in `precodingConfig`. Ports are keyed by their software port
name, as in the platform mapping and the agent config. For each port,
`tcvrPrecoding` sets the transceiver's four precoding directions:

| Field | Direction | Must match |
|-------|-----------|------------|
| `systemRx` | Host side, ASIC to transceiver | The agent's `txPrecoding` |
| `systemTx` | Host side, transceiver to ASIC | The agent's `rxPrecoding` |
| `lineTx` | Line side, transceiver to fiber | The far-end transceiver's `lineRx` |
| `lineRx` | Line side, fiber to transceiver | The far-end transceiver's `lineTx` |

The example below enables precoding in all four directions on `eth1/1/1`, as
the [current FBOSS requirement](#current-fboss-requirement) asks, to match the
agent config above:

```json
{
  "precodingConfig": {
    "portPrecodingMap": {
      "eth1/1/1": {
        "tcvrPrecoding": {
          "systemTx": true,
          "systemRx": true,
          "lineTx": true,
          "lineRx": true
        }
      }
    }
  }
}
```

Notes:

- A direction that isn't set is off, and a port that isn't listed has all four
  directions off. `qsfp_service` disables precoding on those lanes of a module
  that supports it.
- On a module that doesn't support precoding override, the config has no
  effect.
- `qsfp_service` applies the config when it programs the port, for example
  when the module is inserted or the port speed changes. A config change needs
  a `qsfp_service` restart, and takes effect the next time the port is
  programmed.
- If several ports share the same line side lanes of a module, they must ask
  for the same line side precoding. Otherwise, the line side lanes are enabled
  if any of the ports asks for it, and `qsfp_service` logs a warning.
- `xphyPrecoding` is reserved for external PHYs and is not implemented yet: it
  is ignored in the config.

## Verifying Precoding

`qsfp_service` publishes precoding in each transceiver's state, for modules
that support precoding override:

| Field | Content |
|-------|---------|
| `diagCapability.precodingSupport` | Whether the system and line side support precoding override, as read from the module. |
| `settings.precodingConfig` | The precoding that the config asks for, for each port of the module. |
| `settings.precodingOperationalState` | The precoding that the module reports. A port is listed once its precoding has been read back and all its lanes agree. A port that isn't listed has an unknown state. Sides that don't support precoding override are `false`. |

`settings.precodingOperationalState` should match `settings.precodingConfig`
for every port. On the ASIC side, check that the SerDes Tx and Rx precoding of
the port's lanes match `systemRx` and `systemTx` respectively (for example,
with the SDK diag shell).

## Checklist for Enabling Precoding on a Platform

1. Find the ports and lanes that run at 200G per lane in the setup. Precoding
   at 100G per lane needs Meta approval; see [Lane Rates](#lane-rates).
2. Confirm the transceivers meet the
   [transceiver requirements](#transceiver-requirements), and the ASIC supports
   SAI SerDes precoding.
3. Set `TX_PRECODING` and `RX_PRECODING` (and `RX_REACH`) to `1` on the
   200G per lane rows of the platform's SI CSV, and regenerate the platform
   mapping.
4. Set `txPrecoding` and `rxPrecoding` to `true` on those ports in the agent
   config.
5. Add those ports to `precodingConfig` in the `qsfp_service` config, with
   `systemTx`, `systemRx`, `lineTx` and `lineRx` all set to `true`.
6. Restart `qsfp_service` and `wedge_agent` so they pick up the new configs
   and platform mapping.
7. Verify that each port's `precodingOperationalState` matches its
   `precodingConfig`, and that the links come up error free.
