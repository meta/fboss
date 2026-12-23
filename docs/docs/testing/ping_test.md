---
sidebar_position: 12
---

# Ping Test

## Overview

The ping test verifies the forwarding path end to end on a switch running FBOSS:
a port links up with another host, its interface gets IP addresses, the switch
learns the neighbor's ARP/NDP entries, and the two can ping each other.

The test starts from the platform's generated `default.conf`, which enables
every front-panel port with a routed interface, and assigns IP addresses to the
connected port with the `fboss2-dev config` CLI. No hand-written Agent config is
needed.

## Overall Outcomes

- the DUT is connected to another host
- FBOSS runs with the generated `default.conf` as `/etc/coop/agent.conf`
- the port connected to the other host has IPv4 and IPv6 addresses
- the link to the other host is up
- ping works between the DUT and the other host

## Step 1: Connect the DUT to Another Host

Connect a front-panel port of the DUT to another host with at least one link.
The other host can be any device; it does not have to be an FBOSS device.

Note the DUT port name, for example `eth1/1/1`. The examples on this page use
that port.

## Step 2: Run FBOSS with the Generated Default Config

`fboss2-dev config` edits `/etc/coop/agent.conf`, so the Agent must run from the
platform's generated `default.conf` installed at that path. The file is in your
FBOSS checkout at
`fboss/configs/platforms/<vendor>/<platform>/forwarding_stack/generated/agent/default.conf`,
and in the FBOSS package under
`share/configs/platforms/<vendor>/<platform>/forwarding_stack/generated/agent/`.
If your platform has no generated configs yet, see
[Config Generation](/docs/developing/config_generation/overview).

Use option A on a switch running the FBOSS distro image, or option B on a switch
where you run FBOSS from a package you built.

### Option A: FBOSS Distro

Copy `default.conf` to the switch, install it as the Agent config, and restart
the FBOSS services:

```bash
cp default.conf /etc/coop/agent.conf
systemctl restart fsdb qsfp_service fboss_hw_agents.target fboss_sw_agent
systemctl list-units 'fboss*' 'qsfp*' 'fsdb*'
```

`fboss_sw_agent`, every `fboss_hw_agent@N`, `qsfp_service` and `fsdb` should be
`active running`.

### Option B: FBOSS Package

1. Build FBOSS against your vendor SDK as described in
   [Building FBOSS on Docker Containers](/docs/build/building_fboss_on_docker_containers/),
   then [package it](/docs/build/packaging_and_running_fboss_hw_tests_on_switch/#package-fboss)
   and [copy it to the switch](/docs/build/packaging_and_running_fboss_hw_tests_on_switch/#copy-the-directory-or-tarball-to-the-switch).
   You will have `/opt/fboss` with `bin`, `lib` and `share` directories.

2. Prepare a QSFP config following
   [QSFP Hardware Test Config](/docs/developing/qsfp_test_config/).

3. Install the generated `default.conf` as the Agent config:

   ```bash
   mkdir -p /etc/coop
   cp /opt/fboss/share/configs/platforms/<vendor>/<platform>/forwarding_stack/generated/agent/default.conf \
     /etc/coop/agent.conf
   ```

4. Start QSFP Service and the Agent in split-agent mode, both reading
   `/etc/coop/agent.conf`:

   ```bash
   cd /opt/fboss
   source ./bin/setup_fboss_env

   ./bin/qsfp_service --qsfp-config <$qsfp_config> &
   ./bin/fboss_hw_agent-sai_impl --config /etc/coop/agent.conf --switchIndex 0 &
   ./bin/fboss_sw_agent --config /etc/coop/agent.conf &
   ```

## Step 3: Assign IP Addresses to the Connected Port

Add an IPv4 and an IPv6 address to the interface of the connected port, review
the staged change, then apply it:

```bash
fboss2-dev config interface eth1/1/1 ip-address 10.0.0.1/24 ipv6-address 2400::1/64
fboss2-dev config session diff      # review staged change
fboss2-dev config session commit    # apply
```

The change is applied with a hitless config reload. See
[fboss2-dev config](/docs/debugging/fboss2_dev_config) for how config sessions
work and how to roll back.

On the other host, assign addresses in the same subnets, for example
`10.0.0.2/24` and `2400::2/64`.

## Step 4: Perform the Ping Test

### Step 4.1: Verify the Link to the Other Host

```bash
# Verify that the port is up
fboss2 show port

# Verify that the IP addresses are assigned
fboss2 show interface
```

### Step 4.2: Verify that Ping Works

From the other host, ping the DUT, and from the DUT, ping the other host:

```bash
ping 10.0.0.2
ping -6 2400::2
```

Commands for debugging:

```bash
# Verify that the MAC entry of the other host is learned
fboss2 show mac details

# Verify that the NDP and ARP entries of the other host are learned
fboss2 show ndp
fboss2 show arp

# Start and stop capturing all control packets sent to/received by the FBOSS control plane
fboss2 start|stop pcap
```

### Outcomes

- the link to the other host is up
- ping works between the DUT and the other host
