## acl

### fboss2-dev config acl

Configure ACL settings

```text
Usage: fboss2-dev config acl [OPTIONS] [SUBCOMMAND]

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev delete acl

Delete (clear) ACL settings

```text
Usage: fboss2-dev delete acl [OPTIONS] [SUBCOMMAND]

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev config acl rule

Configure an ACL rule (e.g. match fields on an AclEntry)

```text
Usage: fboss2-dev config acl rule [OPTIONS] acl_rule_config(4x)

Positionals:
  acl_rule_config TEXT x 4 REQUIRED
                              <table-name> <rule-name> <attr> <value> [<extra>] creates the rule if missing; <attr> is one of: source-ip, destination-ip, protocol, source-port, destination-port, dscp, tcp-flags, icmp-type, icmp-code, ip-fragment, ttl, destination-mac, ethertype, vlan, ip-type, packet-lookup-result, lookup-class-l2, lookup-class-neighbor, lookup-class-route, action. The lookup-class-* attrs take a class id or name, as `config interface <intf> lookup-class` does. For 'action', <value> is one of: permit, deny, deny-data-and-control-plane (all take no further value). Richer actions (send-to-queue, set-dscp, set-tc, mirror, counter, to-cpu, redirect, ...) are set with `config copp traffic-policy` or `config data-plane traffic-policy`, which name the policy the action belongs to.

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev delete acl rule

Delete an ACL rule (and any associated MatchAction) from an AclTable

```text
Usage: fboss2-dev delete acl rule [OPTIONS] acl_rule_delete(2x)

Positionals:
  acl_rule_delete TEXT x 2 REQUIRED
                              <table-name> <rule-name>: removes the AclEntry from the table

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev config acl table

Create or configure an ACL table within a table-group

```text
Usage: fboss2-dev config acl table [OPTIONS] acl_table_config(5x)

Positionals:
  acl_table_config TEXT x 5 REQUIRED
                              <table-name> group <group-name> priority <value>

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev delete acl table

Delete an ACL table, its rules, and their traffic-policy actions

```text
Usage: fboss2-dev delete acl table [OPTIONS] acl_table_delete

Positionals:
  acl_table_delete TEXT REQUIRED
                              <table-name>: removes the AclTable, its entries, and any traffic-policy actions attached to those entries

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev config acl table-group

Create or configure an ACL table-group and its stage

```text
Usage: fboss2-dev config acl table-group [OPTIONS] acl_table_group_config(3x)

Positionals:
  acl_table_group_config TEXT x 3 REQUIRED
                              <group-name> stage <stage-value> where <stage-value> is one of: ingress, ingress-macsec, egress-macsec, ingress-post-lookup

Options:
  -h,--help                   Print this help message and exit
```

## aggregate-port

### fboss2-dev config aggregate-port

Create or update an aggregate port

```text
Usage: fboss2-dev config aggregate-port [OPTIONS] [aggregate_port_config...] [SUBCOMMAND]

Positionals:
  aggregate_port_config TEXT ...
                              <name> [<attribute> <value> ...]; attributes: key, description, type, minimum-capacity-link-count, minimum-capacity-to-up-link-count

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev delete aggregate-port

Delete an aggregate port or one of its settings

```text
Usage: fboss2-dev delete aggregate-port [OPTIONS] aggregate_port_name [SUBCOMMAND]

Positionals:
  aggregate_port_name TEXT REQUIRED
                              <name> - aggregate port to delete

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev config aggregate-port member

Add or update aggregate-port members

```text
Usage: fboss2-dev config aggregate-port member [OPTIONS] [aggregate_port_member_config...]

Positionals:
  aggregate_port_member_config TEXT ...
                              <port> [<port> ...] [<attribute> <value> ...]; attributes: activity, rate, priority, hold-timer-multiplier

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev delete aggregate-port member

Remove aggregate-port members

```text
Usage: fboss2-dev delete aggregate-port member [OPTIONS] aggregate_port_members...

Positionals:
  aggregate_port_members TEXT ... REQUIRED
                              <port> [<port> ...] to remove

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev delete aggregate-port minimum-capacity-to-up

Remove the aggregate-port recovery threshold

```text
Usage: fboss2-dev delete aggregate-port minimum-capacity-to-up [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
```

## applied-info

### fboss2-dev config applied-info

Show config applied information

```text
Usage: fboss2-dev config applied-info [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
```

## arp

### fboss2-dev config arp

Configure ARP settings

```text
Usage: fboss2-dev config arp [OPTIONS] [arp_attr_value...]

Positionals:
  arp_attr_value TEXT ...     <attr> <value> where <attr> is one of: timeout, age-interval, max-probes, stale-interval

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev delete arp

Reset ARP/NDP timer settings to their defaults

```text
Usage: fboss2-dev delete arp [OPTIONS] [arp_delete_attrs...]

Positionals:
  arp_delete_attrs TEXT ...   <attr> [<attr> ...] where <attr> is one of: age-interval, max-probes, stale-interval, timeout

Options:
  -h,--help                   Print this help message and exit
```

## config

### fboss2-dev delete config

Delete config objects

```text
Usage: fboss2-dev delete config [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
```

## copp

### fboss2-dev config copp

Configure CoPP (control-plane policing) settings

```text
Usage: fboss2-dev config copp [OPTIONS] [SUBCOMMAND]

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev delete copp

Delete COPP (Control Plane Policing) configuration

```text
Usage: fboss2-dev delete copp [OPTIONS] [SUBCOMMAND]

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev config copp queue

Configure a CPU queue (bandwidth shaping)

```text
Usage: fboss2-dev config copp queue [OPTIONS] copp_queue_config(1x)

Positionals:
  copp_queue_config TEXT REQUIRED
                              <id> [<attr> <value> ...] where <attr> is one of: name <string>, rate-limit <kbps|pps> <max>, name, reserved-bytes, shared-bytes, max-dynamic-shared-bytes, weight, scaling-factor, scheduling, stream-type, buffer-pool-name, rate-limit, active-queue-management

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev delete copp queue

Delete a CPU queue entry

```text
Usage: fboss2-dev delete copp queue [OPTIONS] [copp_queue_delete...]

Positionals:
  copp_queue_delete TEXT ...  <id> of the CPU queue entry to delete

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev config copp reason

Map a packet-rx reason to a CPU queue

```text
Usage: fboss2-dev config copp reason [OPTIONS] copp_reason_config(3x)

Positionals:
  copp_reason_config TEXT x 3 REQUIRED
                              <reason-name> queue <id> [order <n>] where <reason-name> is a cfg::PacketRxReason (e.g. arp, ndp, bgp, bgpv6, lacp, lldp, dhcp, dhcpv6, ttl_1, ...) and <n> is the 0-based position in rxReasonToQueueOrderedList

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev delete copp reason

Delete a packet-rx reason to CPU queue mapping

```text
Usage: fboss2-dev delete copp reason [OPTIONS] copp_reason_delete

Positionals:
  copp_reason_delete TEXT REQUIRED
                              <reason-name> where <reason-name> is a cfg::PacketRxReason (e.g. arp, ndp, bgp, bgpv6, lacp, lldp, dhcp, dhcpv6, ttl_1, ...)

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev config copp traffic-policy

Set a CPU-plane action on a named ACL rule

```text
Usage: fboss2-dev config copp traffic-policy [OPTIONS] copp_traffic_policy_config(4x)

Positionals:
  copp_traffic_policy_config TEXT x 4 REQUIRED
                              match <rule-name> action <action-type> [<value>] where <action-type> is one of: send-to-queue, set-dscp, set-tc, mirror-ingress, mirror-egress, counter, trap-to-cpu, copy-to-cpu, redirect, user-defined-trap, flowlet, ecmp-hash. trap-to-cpu and copy-to-cpu take no value; 'redirect' takes 'nexthop <ip>'.

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev delete copp traffic-policy

Delete CPU traffic policy configuration

```text
Usage: fboss2-dev delete copp traffic-policy [OPTIONS] [SUBCOMMAND]

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev delete copp traffic-policy match

Target a named ACL matcher entry in cpuTrafficPolicy.trafficPolicy.matchToAction

```text
Usage: fboss2-dev delete copp traffic-policy match [OPTIONS] matcher_name [SUBCOMMAND]

Positionals:
  matcher_name TEXT REQUIRED  Name of the ACL matcher entry to target in cpuTrafficPolicy.trafficPolicy.matchToAction

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev delete copp traffic-policy match action

Delete a CPU-plane action (send-to-queue, counter, set-tc, user-defined-trap) from the matcher

```text
Usage: fboss2-dev delete copp traffic-policy match action [OPTIONS] action_type

Positionals:
  action_type TEXT REQUIRED   CPU-plane action to delete from the matcher entry; see `config copp traffic-policy` for the list

Options:
  -h,--help                   Print this help message and exit
```

## data-plane

### fboss2-dev config data-plane

Configure dataplane settings

```text
Usage: fboss2-dev config data-plane [OPTIONS] [SUBCOMMAND]

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev delete data-plane

Delete dataplane configuration

```text
Usage: fboss2-dev delete data-plane [OPTIONS] [SUBCOMMAND]

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev config data-plane traffic-policy

Set a dataplane action on a named ACL rule

```text
Usage: fboss2-dev config data-plane traffic-policy [OPTIONS] data_plane_traffic_policy_config(4x)

Positionals:
  data_plane_traffic_policy_config TEXT x 4 REQUIRED
                              match <rule-name> action <action-type> [<value>] where <action-type> is one of: send-to-queue, set-dscp, set-tc, mirror-ingress, mirror-egress, counter, trap-to-cpu, copy-to-cpu, redirect, user-defined-trap, flowlet, ecmp-hash. trap-to-cpu and copy-to-cpu take no value; 'redirect' takes 'nexthop <ip>'.

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev delete data-plane traffic-policy

Delete dataplane traffic policy configuration

```text
Usage: fboss2-dev delete data-plane traffic-policy [OPTIONS] [SUBCOMMAND]

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev delete data-plane traffic-policy match

Target a named ACL matcher entry in dataPlaneTrafficPolicy.matchToAction

```text
Usage: fboss2-dev delete data-plane traffic-policy match [OPTIONS] matcher_name [SUBCOMMAND]

Positionals:
  matcher_name TEXT REQUIRED  Name of the ACL matcher entry to target in dataPlaneTrafficPolicy.matchToAction

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev delete data-plane traffic-policy match action

Delete a dataplane action (send-to-queue, set-dscp, set-tc, mirror-ingress, mirror-egress, counter, trap-to-cpu, copy-to-cpu, redirect, user-defined-trap, flowlet, ecmp-hash) from the matcher

```text
Usage: fboss2-dev delete data-plane traffic-policy match action [OPTIONS] action_type

Positionals:
  action_type TEXT REQUIRED   Data-plane action to delete from the matcher entry; see `config data-plane traffic-policy` for the list

Options:
  -h,--help                   Print this help message and exit
```

## dhcp

### fboss2-dev config dhcp

Configure DHCP settings

```text
Usage: fboss2-dev config dhcp [OPTIONS] [SUBCOMMAND]

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev delete dhcp

Remove DHCP source-override settings

```text
Usage: fboss2-dev delete dhcp [OPTIONS] [SUBCOMMAND]

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev config dhcp relay-source-override

Override source IP for DHCP relay packets to the DHCP server (ipv4|ipv6 &lt;IP&gt;)

```text
Usage: fboss2-dev config dhcp relay-source-override [OPTIONS] family_ip(2x)

Positionals:
  family_ip TEXT x 2 REQUIRED <family> <ip> where <family> is one of: ipv4, ipv6

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev delete dhcp relay-source-override

Remove source IP override for DHCP relay packets (ipv4|ipv6)

```text
Usage: fboss2-dev delete dhcp relay-source-override [OPTIONS] family

Positionals:
  family TEXT REQUIRED        <family> is one of: ipv4, ipv6

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev config dhcp reply-source-override

Override source IP for DHCP reply packets to the client (ipv4|ipv6 &lt;IP&gt;)

```text
Usage: fboss2-dev config dhcp reply-source-override [OPTIONS] family_ip(2x)

Positionals:
  family_ip TEXT x 2 REQUIRED <family> <ip> where <family> is one of: ipv4, ipv6

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev delete dhcp reply-source-override

Remove source IP override for DHCP reply packets (ipv4|ipv6)

```text
Usage: fboss2-dev delete dhcp reply-source-override [OPTIONS] family

Positionals:
  family TEXT REQUIRED        <family> is one of: ipv4, ipv6

Options:
  -h,--help                   Print this help message and exit
```

## gen

### fboss2-dev config gen agent

Generate an Agent configuration file

```text
Usage: fboss2-dev config gen agent [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
  --platform TEXT             Target platform; omit to generate every platform declaration
  --profile TEXT              Generate one profile; omit to generate the platform declaration
  --fboss-root TEXT           Path to the fboss source root [required]
  --asic-config-variant TEXT  ASIC configuration variant; defaults to --profile
  --asic-config-file TEXT     ASIC configuration file overriding the generated profile artifact; requires --asic-config-type
  --asic-config-type TEXT     Type of --asic-config-file: key_value, json, or yaml; json accepts raw vendor JSON or a materialized common.jsonConfig wrapper; requires --asic-config-file
  --features TEXT             Comma-separated feature names to enable regardless of their autoEnableWhen conditions, from the features map in configs/platforms/generic/forwarding_stack/agent/feature_default_command_args_config.json
  --reference-config-file TEXT
                              Agent configuration to compare with the generated output
  --output-dir TEXT           Directory in which to create agent.conf
  --verify                    Verify declaration-generated configs without modifying them
```

## history

### fboss2-dev config history

Show history of committed config revisions

```text
Usage: fboss2-dev config history [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
```

## interface

### fboss2-dev config interface

Configure interface settings

```text
Usage: fboss2-dev config interface [OPTIONS] [interface_config...] [SUBCOMMAND]

Positionals:
  interface_config TEXT ...   <port-list> [<attr> <value> ...] where <attr> is one of: description, mtu, ip-address, ipv6-address, mirror-ingress, mirror-egress, ... A loopback name (loopback0, loopback1, ...) creates the virtual loopback interface on first use.

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev delete interface

Delete an interface/port, or reset interface settings (e.g. ipv6 ndp, ip-address)

```text
Usage: fboss2-dev delete interface [OPTIONS] [interface_delete_config...] [SUBCOMMAND]

Positionals:
  interface_delete_config TEXT ...
                              <port-list> [description|loopback-mode|lookup-class|mtu|mirror-ingress|mirror-egress|lldp-expected-*|ip-address <cidr>|ipv6-address <cidr>]

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev config interface dhcp

Configure DHCP settings for interface

```text
Usage: fboss2-dev config interface dhcp [OPTIONS] [SUBCOMMAND]

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev delete interface dhcp

Delete (reset to default) DHCP settings for interface

```text
Usage: fboss2-dev delete interface dhcp [OPTIONS] [SUBCOMMAND]

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev config interface dhcp relay

Set the DHCP relay (helper) destination: &lt;ip-address|ipv6-address&gt; &lt;address&gt;

```text
Usage: fboss2-dev config interface dhcp relay [OPTIONS] [dhcp_relay_config_attrs...]

Positionals:
  dhcp_relay_config_attrs TEXT ...
                              <attr> <address> [<attr> <address>]

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev delete interface dhcp relay

Clear the DHCP relay (helper) destination: &lt;ip-address|ipv6-address&gt; [&lt;address&gt;]

```text
Usage: fboss2-dev delete interface dhcp relay [OPTIONS] [dhcp_relay_delete_attrs...]

Positionals:
  dhcp_relay_delete_attrs TEXT ...
                              <attr> [<address>] [<attr> ...]

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev config interface ipv6

Configure IPv6 settings for interface

```text
Usage: fboss2-dev config interface ipv6 [OPTIONS] [SUBCOMMAND]

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev delete interface ipv6

Delete (reset to default) IPv6 settings for interface

```text
Usage: fboss2-dev delete interface ipv6 [OPTIONS] [SUBCOMMAND]

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev config interface ipv6 ndp

Configure IPv6 Neighbor Discovery (NDP/RA) settings

```text
Usage: fboss2-dev config interface ipv6 ndp [OPTIONS] [ndp_config_attrs...]

Positionals:
  ndp_config_attrs TEXT ...   <attr> <value> [<attr> <value> ...]

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev delete interface ipv6 ndp

Reset IPv6 Neighbor Discovery (NDP/RA) settings to defaults

```text
Usage: fboss2-dev delete interface ipv6 ndp [OPTIONS] [ndp_delete_attrs...]

Positionals:
  ndp_delete_attrs TEXT ...   <attr> [<attr> ...]

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev config interface mirror

Bind the interface to a mirror: ingress &lt;mirror-name&gt;, egress &lt;mirror-name&gt;

```text
Usage: fboss2-dev config interface mirror [OPTIONS] [mirror_attrs...]

Positionals:
  mirror_attrs TEXT ...       <direction> <mirror-name> [<direction> <mirror-name>] where <direction> is one of: ingress, egress

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev delete interface mirror

Remove the interface's mirror binding: ingress, egress

```text
Usage: fboss2-dev delete interface mirror [OPTIONS] [mirror_attrs...]

Positionals:
  mirror_attrs TEXT ...       <direction> [<direction>] where <direction> is one of: ingress, egress

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev config interface pfc-config

Configure PFC settings for interface

```text
Usage: fboss2-dev config interface pfc-config [OPTIONS] [pfc_config_attrs...]

Positionals:
  pfc_config_attrs TEXT ...   <attr> <value> [<attr> <value> ...] where <attr> is one of: rx, tx, rx-duration, tx-duration, priority-group-policy, watchdog-detection-time, watchdog-recovery-action, watchdog-recovery-time

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev delete interface pfc-config

Remove the interface's PFC config, or reset one of its optional fields: watchdog, rx-duration, tx-duration

```text
Usage: fboss2-dev delete interface pfc-config [OPTIONS] [pfc_config_attrs...]

Positionals:
  pfc_config_attrs TEXT ...   [<attr> ...] - omit to remove the whole PFC config, or name the optional field(s) to reset: watchdog, rx-duration, tx-duration

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev config interface sflow

Configure sFlow settings: sample-dest &lt;cpu|mirror&gt;, ingress-rate &lt;N&gt;, egress-rate &lt;N&gt;

```text
Usage: fboss2-dev config interface sflow [OPTIONS] [sflow_attrs...]

Positionals:
  sflow_attrs TEXT ...        <attr> <value> [<attr> <value> ...] where <attr> is one of: sample-dest, ingress-rate, egress-rate

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev delete interface sflow

Delete (reset to default) sFlow settings for interface: sample-dest, ingress-rate, egress-rate

```text
Usage: fboss2-dev delete interface sflow [OPTIONS] [sflow_attrs...]

Positionals:
  sflow_attrs TEXT ...        <attr> [<attr> ...] - which sflow attribute(s) to reset: sample-dest, ingress-rate, egress-rate

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev config interface switchport

Configure switchport settings

```text
Usage: fboss2-dev config interface switchport [OPTIONS] [SUBCOMMAND]

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev config interface switchport access

Configure access mode settings

```text
Usage: fboss2-dev config interface switchport access [OPTIONS] [SUBCOMMAND]

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev config interface switchport access vlan

Set access VLAN (ingressVlan) for the interface

```text
Usage: fboss2-dev config interface switchport access vlan [OPTIONS] [vlan_id...]

Positionals:
  vlan_id TEXT ...            VLAN ID (1-4094)

Options:
  -h,--help                   Print this help message and exit
```

## l2

### fboss2-dev config l2

Configure L2 settings

```text
Usage: fboss2-dev config l2 [OPTIONS] [SUBCOMMAND]

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev config l2 learning-mode

Set L2 learning mode (hardware, software, or disabled)

```text
Usage: fboss2-dev config l2 learning-mode [OPTIONS] [learning_mode...]

Positionals:
  learning_mode TEXT ...      L2 learning mode (hardware|software|disabled)

Options:
  -h,--help                   Print this help message and exit
```

## load-balancing

### fboss2-dev config load-balancing ecmp

Configure ECMP hash fields, algorithm, and seed

```text
Usage: fboss2-dev config load-balancing ecmp [OPTIONS] [load_balancing_attr_value...]

Positionals:
  load_balancing_attr_value TEXT ...
                              <attr> <value> where <attr> is one of: hash-fields-ipv4 (src-ip,dst-ip or none), hash-fields-ipv6 (src-ip,dst-ip,flow-label or none), hash-fields-transport (src-port,dst-port or none), hash-fields-mpls (top,second,third or none), hash-algorithm (crc16-ccitt|crc32-lo|crc32-hi|crc32-ethernet-lo|crc32-ethernet-hi|crc32-koopman-lo|crc32-koopman-hi|crc), hash-seed (integer or 'default' to unset)

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev delete load-balancing ecmp

Delete the ECMP load-balancer configuration

```text
Usage: fboss2-dev delete load-balancing ecmp [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev config load-balancing lag

Configure LAG hash fields, algorithm, and seed

```text
Usage: fboss2-dev config load-balancing lag [OPTIONS] [load_balancing_attr_value...]

Positionals:
  load_balancing_attr_value TEXT ...
                              <attr> <value> where <attr> is one of: hash-fields-ipv4 (src-ip,dst-ip or none), hash-fields-ipv6 (src-ip,dst-ip,flow-label or none), hash-fields-transport (src-port,dst-port or none), hash-fields-mpls (top,second,third or none), hash-algorithm (crc16-ccitt|crc32-lo|crc32-hi|crc32-ethernet-lo|crc32-ethernet-hi|crc32-koopman-lo|crc32-koopman-hi|crc), hash-seed (integer or 'default' to unset)

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev delete load-balancing lag

Delete the LAG load-balancer configuration

```text
Usage: fboss2-dev delete load-balancing lag [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev delete load-balancing

Delete load-balancing (ECMP/LAG) configuration

```text
Usage: fboss2-dev delete load-balancing [OPTIONS] [SUBCOMMAND]

Options:
  -h,--help                   Print this help message and exit
```

## mac

### fboss2-dev config mac

Configure MAC settings

```text
Usage: fboss2-dev config mac [OPTIONS] [SUBCOMMAND]

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev config mac aging-time

Set MAC address aging time in seconds

```text
Usage: fboss2-dev config mac aging-time [OPTIONS] [seconds...]

Positionals:
  seconds TEXT ...            MAC aging time in seconds

Options:
  -h,--help                   Print this help message and exit
```

## mirror

### fboss2-dev config mirror

Create or update a SPAN or sFlow mirror

```text
Usage: fboss2-dev config mirror [OPTIONS] [mirror_config...]

Positionals:
  mirror_config TEXT ...      <name> <attr> <value> ...; egress-port accepts a port name or logical ID; attributes: egress-port, destination-ip, source-ip, udp-src-port, udp-dst-port, dscp, truncate

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev delete mirror

Delete an unreferenced mirror: &lt;name&gt;

```text
Usage: fboss2-dev delete mirror [OPTIONS] [mirror_name]

Positionals:
  mirror_name TEXT            <name> - mirror name to delete

Options:
  -h,--help                   Print this help message and exit
```

## protocol

### fboss2-dev config protocol

Configure protocol settings

```text
Usage: fboss2-dev config protocol [OPTIONS] [SUBCOMMAND]

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev delete protocol

Delete protocol objects

```text
Usage: fboss2-dev delete protocol [OPTIONS] [SUBCOMMAND]

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev config protocol bgp

Configure BGP protocol

```text
Usage: fboss2-dev config protocol bgp [OPTIONS] [SUBCOMMAND]

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev delete protocol bgp

Delete BGP configuration objects

```text
Usage: fboss2-dev delete protocol bgp [OPTIONS] [SUBCOMMAND]

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev config protocol bgp global

Configure BGP global settings: &lt;attribute&gt; &lt;value&gt; (router-id, local-asn, hold-time, confed-asn, count-confeds-in-as-path-len, graceful-restart-time, rib-allocated-path-ids, network6, switch-limit[-total-path|-max-golden-vips|-overload-protection-mode])

```text
Usage: fboss2-dev config protocol bgp global [OPTIONS] [args...]

Positionals:
  args TEXT ...               <attribute> <value> [value ...]

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev config protocol bgp neighbor

Configure BGP neighbor: &lt;ip-address&gt; [&lt;attribute&gt; &lt;value&gt; ...]; `neighbor --help` lists the attributes

```text
Usage: fboss2-dev config protocol bgp neighbor [OPTIONS] [args...]

Positionals:
  args TEXT ...               <ip-address> [<attribute> <value> ...]

Options:
  -h,--help                   Print this help message and exit

Attributes (<attribute> <value>):
  add-path receive                  <true|false>
  add-path send                     <true|false>
  advertise-lbw                     <DISABLE|BEST_PATH|SET_LINK_BPS|AGGREGATE_RECEIVED|AGGREGATE_LOCAL|RIB_POLICY_LBW>
  afi disable-ipv4-afi              <true|false>
  afi disable-ipv6-afi              <true|false>
  afi ipv4-labeled-unicast          (not supported: bgp_config.thrift has no labeled-unicast field on BgpPeer)
  afi ipv4-over-ipv6-nh             <true|false>
  afi ipv6-labeled-unicast          (not supported: bgp_config.thrift has no labeled-unicast field on BgpPeer)
  bind-addr address                 <ip-address>
  bind-addr port                    (not supported: BgpPeer has no per-neighbor port field; the daemon listens on the global listen_port)
  confed-peer                       <true|false>
  description                       <text ...>
  egress-policy                     <policy-name>
  enforce-first-as                  <true|false>
  enhanced-route-refresh            <true|false>
  graceful-restart restart-time     <seconds: 0-4095>
  graceful-restart stateful-ha      <true|false>
  ingress-policy                    <policy-name>
  link-bandwidth                    <bits-per-second>[K|M|G] | auto
  local-asn                         <asn>
  max-route post-filter             <route-count>
  max-route post-warning-only       <true|false>
  max-route post-warning-threshold  <route-count>
  max-route pre-filter              <route-count>
  max-route pre-warning-only        <true|false>
  max-route pre-warning-threshold   <route-count>
  next-hop-self                     <true|false>
  next-hop4                         <ipv4-address>
  next-hop6                         <ipv6-address>
  passive                           <true|false>
  peer-group                        <name>
  peer-id                           <string>
  peer-port                         (not supported: BgpPeer has no per-neighbor port field; the daemon listens on the global listen_port)
  peer-tag                          <string>
  receive-lbw                       <DISABLE|ACCEPT|SET_LINK_BPS>
  redistribute-peer                 <true|false>
  remote-asn                        <asn>
  remove-private-as                 <true|false>
  route-refresh                     <true|false>
  rr-client                         <true|false>
  timers hold-time                  <seconds: 0 or 3-65535>
  timers keepalive                  <seconds>
  timers out-delay                  <seconds>
  timers withdraw-unprog-delay      <seconds>
  ttl-security-hops                 <hops: 1-255>
  type                              <string>
```

### fboss2-dev delete protocol bgp neighbor

Delete a BGP neighbor: &lt;ip-address&gt;

```text
Usage: fboss2-dev delete protocol bgp neighbor [OPTIONS] [args...]

Positionals:
  args TEXT ...               <ip-address>

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev config protocol bgp peer-group

Configure BGP peer-group: &lt;name&gt; [&lt;attribute&gt; &lt;value&gt; ...] (remote-asn, local-asn, description, peer-tag, ingress-policy, egress-policy, rr-client, confed-peer, redistribute-peer, enhanced-route-refresh, route-refresh, remove-private-as, enforce-first-as, passive, next-hop-self, ttl-security-hops, link-bandwidth, advertise-lbw, receive-lbw, add-path send|receive, afi disable-ipv4-afi|disable-ipv6-afi|ipv4-over-ipv6-nh, graceful-restart restart-time|stateful-ha, max-route pre-filter|post-filter|pre-warning-threshold|post-warning-threshold|pre-warning-only|post-warning-only, timers hold-time|keepalive|out-delay|withdraw-unprog-delay)

```text
Usage: fboss2-dev config protocol bgp peer-group [OPTIONS] [args...]

Positionals:
  args TEXT ...               <name> [<attribute> <value> ...]

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev delete protocol bgp peer-group

Delete a BGP peer-group: &lt;name&gt;

```text
Usage: fboss2-dev delete protocol bgp peer-group [OPTIONS] [args...]

Positionals:
  args TEXT ...               <name>

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev config protocol bgp policy

Configure BGP policy objects

```text
Usage: fboss2-dev config protocol bgp policy [OPTIONS] [SUBCOMMAND]

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev delete protocol bgp policy

Delete BGP policy objects

```text
Usage: fboss2-dev delete protocol bgp policy [OPTIONS] [SUBCOMMAND]

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev config protocol bgp policy as-path-list

Configure BGP AS-path list: &lt;name&gt; [&lt;attribute&gt; &lt;value&gt; ...] (description, regex, boolean-operator)

```text
Usage: fboss2-dev config protocol bgp policy as-path-list [OPTIONS] [args...]

Positionals:
  args TEXT ...               <name> [<attribute> <value> ...]

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev delete protocol bgp policy as-path-list

Delete a BGP AS-path list, or one of its regexes: &lt;name&gt; [regex &lt;regex&gt;]

```text
Usage: fboss2-dev delete protocol bgp policy as-path-list [OPTIONS] [args...]

Positionals:
  args TEXT ...               <name> [regex <regex>]

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev config protocol bgp policy community-list

Configure BGP community-list: &lt;name&gt; [&lt;attribute&gt; &lt;value&gt; ...] (boolean-operator, community, description, exact-match)

```text
Usage: fboss2-dev config protocol bgp policy community-list [OPTIONS] [args...]

Positionals:
  args TEXT ...               <name> [<attribute> <value> ...]

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev delete protocol bgp policy community-list

Delete a BGP community-list: &lt;name&gt;

```text
Usage: fboss2-dev delete protocol bgp policy community-list [OPTIONS] [args...]

Positionals:
  args TEXT ...               <name> [community <community>]

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev config protocol bgp policy prefix-list

Configure BGP prefix-list: &lt;name&gt; [&lt;attribute&gt; &lt;value&gt; ...] (boolean-operator, description, ip-version)

```text
Usage: fboss2-dev config protocol bgp policy prefix-list [OPTIONS] [args...] [SUBCOMMAND]

Positionals:
  args TEXT ...               <name> [<attribute> <value> ...]

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev delete protocol bgp policy prefix-list

Delete a BGP prefix-list, or one of its entries: &lt;name&gt; [prefix &lt;prefix/len&gt;]

```text
Usage: fboss2-dev delete protocol bgp policy prefix-list [OPTIONS] [args...]

Positionals:
  args TEXT ...               <name> [prefix <prefix/len>]

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev config protocol bgp policy prefix-list prefix

Configure a prefix-list entry: &lt;prefix/len&gt; [&lt;attribute&gt; &lt;value&gt; ...] (communities, description, match-logic, max-allowed-subnet-count, prefix-len-range, regex)

```text
Usage: fboss2-dev config protocol bgp policy prefix-list prefix [OPTIONS] [args...]

Positionals:
  args TEXT ...               <prefix/len> [<attribute> <value> ...]

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev config protocol bgp policy routing-policy

Configure BGP routing-policy: &lt;name&gt; [&lt;attribute&gt; &lt;value&gt; ...] (description)

```text
Usage: fboss2-dev config protocol bgp policy routing-policy [OPTIONS] [args...] [SUBCOMMAND]

Positionals:
  args TEXT ...               <name> [<attribute> <value> ...]

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev delete protocol bgp policy routing-policy

Delete a BGP routing-policy: &lt;name&gt;

```text
Usage: fboss2-dev delete protocol bgp policy routing-policy [OPTIONS] [args...] [SUBCOMMAND]

Positionals:
  args TEXT ...               <name>

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev config protocol bgp policy routing-policy term

Configure a routing-policy term: &lt;seq-num&gt; [&lt;attribute&gt; &lt;value&gt; ...] (description)

```text
Usage: fboss2-dev config protocol bgp policy routing-policy term [OPTIONS] [args...] [SUBCOMMAND]

Positionals:
  args TEXT ...               <seq-num> [<attribute> <value> ...]

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev delete protocol bgp policy routing-policy term

Delete a routing-policy term: &lt;seq-num&gt;

```text
Usage: fboss2-dev delete protocol bgp policy routing-policy term [OPTIONS] [args...]

Positionals:
  args TEXT ...               <seq-num>

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev config protocol bgp policy routing-policy term action result

Set the term result: &lt;ACCEPT|REJECT|CONTINUE&gt;

```text
Usage: fboss2-dev config protocol bgp policy routing-policy term action result [OPTIONS] [args...]

Positionals:
  args TEXT ...               <ACCEPT|REJECT|CONTINUE>

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev config protocol bgp policy routing-policy term action set

Set a route attribute: as-path prepend|community|local-pref|med|next-hop|origin|weight &lt;value&gt; ...

```text
Usage: fboss2-dev config protocol bgp policy routing-policy term action set [OPTIONS] [args...]

Positionals:
  args TEXT ...               <attribute> <value> ...

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev config protocol bgp policy routing-policy term match

Configure a term match: from as-path-list|origin|prefix-list &lt;value&gt;

```text
Usage: fboss2-dev config protocol bgp policy routing-policy term match [OPTIONS] [args...]

Positionals:
  args TEXT ...               from <attribute> <value> ...

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev config protocol static

Configure static routing

```text
Usage: fboss2-dev config protocol static [OPTIONS] [SUBCOMMAND]

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev delete protocol static

Delete static routing configuration

```text
Usage: fboss2-dev delete protocol static [OPTIONS] [SUBCOMMAND]

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev config protocol static ip route

Add an IPv4 static route

```text
Usage: fboss2-dev config protocol static ip route [OPTIONS] [static_route...]

Positionals:
  static_route TEXT ...       <prefix> <nexthop|null0|cpu> - Add an IPv4 static route

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev delete protocol static ip route

Delete IPv4 static route

```text
Usage: fboss2-dev delete protocol static ip route [OPTIONS] [prefix...]

Positionals:
  prefix TEXT ...             IPv4 route prefix in CIDR notation (e.g., 10.0.0.0/8)

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev config protocol static ipv6 route

Add an IPv6 static route

```text
Usage: fboss2-dev config protocol static ipv6 route [OPTIONS] [static_route...]

Positionals:
  static_route TEXT ...       <prefix> <nexthop|null0|cpu> - Add an IPv6 static route

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev delete protocol static ipv6 route

Delete IPv6 static route

```text
Usage: fboss2-dev delete protocol static ipv6 route [OPTIONS] [prefix...]

Positionals:
  prefix TEXT ...             IPv6 route prefix in CIDR notation (e.g., 2001:db8::/32)

Options:
  -h,--help                   Print this help message and exit
```

## ptp

### fboss2-dev config ptp

Configure PTP settings

```text
Usage: fboss2-dev config ptp [OPTIONS] [SUBCOMMAND]

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev config ptp transparent-clock

Enable or disable PTP transparent clock mode

```text
Usage: fboss2-dev config ptp transparent-clock [OPTIONS] [state...]

Positionals:
  state TEXT ...              PTP transparent clock state (enable|disable)

Options:
  -h,--help                   Print this help message and exit
```

## qos

### fboss2-dev config qos

Configure QoS settings

```text
Usage: fboss2-dev config qos [OPTIONS] [SUBCOMMAND]

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev delete qos

Delete (reset to default) QoS settings

```text
Usage: fboss2-dev delete qos [OPTIONS] [SUBCOMMAND]

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev config qos buffer-pool

Configure buffer pool settings

```text
Usage: fboss2-dev config qos buffer-pool [OPTIONS] [buffer_pool_config...]

Positionals:
  buffer_pool_config TEXT ... <name> <attr> <value> [<attr> <value> ...] where <attr> is one of: shared-bytes, headroom-bytes, reserved-bytes

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev delete qos buffer-pool

Remove a buffer pool (refused while a queue or priority group still names it)

```text
Usage: fboss2-dev delete qos buffer-pool [OPTIONS] buffer_pool_name

Positionals:
  buffer_pool_name TEXT REQUIRED
                              Buffer pool to remove

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev config qos default-policy

Set the default data-plane QoS policy for ports not in portIdToQosPolicy

```text
Usage: fboss2-dev config qos default-policy [OPTIONS] [policy_name...]

Positionals:
  policy_name TEXT ...        QoS policy name to set as default

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev delete qos default-policy

Clear the default data-plane QoS policy

```text
Usage: fboss2-dev delete qos default-policy [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev config qos policy

Configure QoS policy settings

```text
Usage: fboss2-dev config qos policy [OPTIONS] [qos_policy_name...] [SUBCOMMAND]

Positionals:
  qos_policy_name TEXT ...    QoS policy name

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev delete qos policy

Delete a QoS policy or one of its map entries

```text
Usage: fboss2-dev delete qos policy [OPTIONS] qos_policy_name [SUBCOMMAND]

Positionals:
  qos_policy_name TEXT REQUIRED
                              Name of the QoS policy to remove from qosPolicies

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev config qos policy map

Set QoS map entry (tc-to-queue, pfc-pri-to-queue, tc-to-pg, pfc-pri-to-pg)

```text
Usage: fboss2-dev config qos policy map [OPTIONS] [map_entry...]

Positionals:
  map_entry TEXT ...          <map-type> ... where map-type is one of:
                                tc-to-queue (traffic class to queue)
                                pfc-pri-to-queue (PFC priority to queue)
                                tc-to-pg (traffic class to priority group)
                                pfc-pri-to-pg (PFC priority to priority group)
                                dscp (DSCP marking)
                                mpls-exp (MPLS EXP bits)
                                dot1p (802.1p priority)
                                traffic-class

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev delete qos policy map

Remove a QoS map entry (dscp, tc-to-queue)

```text
Usage: fboss2-dev delete qos policy map [OPTIONS] map_entry(2x)

Positionals:
  map_entry TEXT x 2 REQUIRED <map-type> <value> where map-type is one of:
                                dscp <dscp-value>       remove a DSCP to traffic-class mapping
                                mpls-exp <exp>          remove an EXP to traffic-class mapping
                                dot1p <pcp>             remove a PCP to traffic-class mapping
                                tc-to-queue <tc>        remove a traffic-class to queue mapping
                                pfc-pri-to-queue <pri>  remove a PFC priority to queue mapping
                                tc-to-pg <tc>           remove a traffic-class to PG mapping
                                pfc-pri-to-pg <pri>     remove a PFC priority to PG mapping

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev config qos priority-group-policy

Configure priority group policy settings

```text
Usage: fboss2-dev config qos priority-group-policy [OPTIONS] [priority_group_policy_name...] [SUBCOMMAND]

Positionals:
  priority_group_policy_name TEXT ...
                              Priority group policy name

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev delete qos priority-group-policy

Remove a priority group policy (refused while an interface's pfc-config still binds it)

```text
Usage: fboss2-dev delete qos priority-group-policy [OPTIONS] priority_group_policy_name

Positionals:
  priority_group_policy_name TEXT REQUIRED
                              Priority group policy to remove

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev config qos priority-group-policy group-id

Specify priority group ID (0-7)

```text
Usage: fboss2-dev config qos priority-group-policy group-id [OPTIONS] [group_config...]

Positionals:
  group_config TEXT ...       <group-id> [min-limit-bytes <bytes>] [headroom-limit-bytes <bytes>] [resume-offset-bytes <bytes>] [static-limit-bytes <bytes>] [scaling-factor <factor>] [buffer-pool-name <name>]

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev config qos queue-config

Configure port queue settings for a named queue config, or for 'default' (the switch-wide default queues)

```text
Usage: fboss2-dev config qos queue-config [OPTIONS] [queue_config_name...] [SUBCOMMAND]

Positionals:
  queue_config_name TEXT ...  Queue config name, or 'default' for the switch-wide default queues

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev delete qos queue-config

Remove a queue config, or 'default' to clear the switch-wide default queues

```text
Usage: fboss2-dev delete qos queue-config [OPTIONS] queue_config_name [SUBCOMMAND]

Positionals:
  queue_config_name TEXT REQUIRED
                              Queue config to remove, or 'default' to clear the switch-wide default queues

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev config qos queue-config queue-id

Specify queue ID and attributes

```text
Usage: fboss2-dev config qos queue-config queue-id [OPTIONS] [queue_config...]

Positionals:
  queue_config TEXT ...       Queue ID followed by key-value pairs: <queue-id> <attr> <value> [<attr> <value> ...] where <attr> is one of: name, reserved-bytes, shared-bytes, max-dynamic-shared-bytes, weight, scaling-factor, scheduling, stream-type, buffer-pool-name, rate-limit, active-queue-management

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev delete qos queue-config queue-id

Remove only the given queue from the queue config

```text
Usage: fboss2-dev delete qos queue-config queue-id [OPTIONS] queue_id

Positionals:
  queue_id TEXT REQUIRED      ID of the queue entry to remove

Options:
  -h,--help                   Print this help message and exit
```

## reload

### fboss2-dev config reload

Reload agent configuration

```text
Usage: fboss2-dev config reload [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
```

## rollback

### fboss2-dev config rollback

Rollback to a previous config revision

```text
Usage: fboss2-dev config rollback [OPTIONS] [revisions...]

Positionals:
  revisions TEXT ...          Git revision(s) as sha1 or other git ref, or 'current'

Options:
  -h,--help                   Print this help message and exit
```

## session

### fboss2-dev config session clear

Clear the current config session

```text
Usage: fboss2-dev config session clear [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev config session commit

Commit the current config session

```text
Usage: fboss2-dev config session commit [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev config session diff

Show diff between configs (session vs live, session vs revision, or revision vs revision)

```text
Usage: fboss2-dev config session diff [OPTIONS] [revisions...]

Positionals:
  revisions TEXT ...          Git revision(s) as sha1 or other git ref, or 'current'

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev config session rebase

Rebase session changes onto current HEAD

```text
Usage: fboss2-dev config session rebase [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
```

## sflow-collector

### fboss2-dev config sflow-collector

Add an sFlow collector: &lt;ip&gt; &lt;port&gt;

```text
Usage: fboss2-dev config sflow-collector [OPTIONS] [ip_and_port(2x)]

Positionals:
  ip_and_port TEXT x 2        Collector IP address followed by UDP port (1-32767)

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev delete sflow-collector

Delete an sFlow collector: &lt;ip&gt; &lt;port&gt;

```text
Usage: fboss2-dev delete sflow-collector [OPTIONS] [ip_and_port(2x)]

Positionals:
  ip_and_port TEXT x 2        Collector IP address followed by UDP port (1-32767)

Options:
  -h,--help                   Print this help message and exit
```

## srv6

### fboss2-dev config srv6

Configure SRv6 MySID settings

```text
Usage: fboss2-dev config srv6 [OPTIONS] [SUBCOMMAND]

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev delete srv6

Delete SRv6 MySID configuration

```text
Usage: fboss2-dev delete srv6 [OPTIONS] [SUBCOMMAND]

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev config srv6 my-sid

Initialize or manage MySID entries under a locator prefix

```text
Usage: fboss2-dev config srv6 my-sid [OPTIONS] [prefix...] [SUBCOMMAND]

Positionals:
  prefix TEXT ...             SRv6 /32 locator prefix (e.g. fdad:ffff::/32)

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev delete srv6 my-sid

Remove an entire MySID config or one entry

```text
Usage: fboss2-dev delete srv6 my-sid [OPTIONS] [prefix...] [SUBCOMMAND]

Positionals:
  prefix TEXT ...             SRv6 /32 locator prefix (e.g. fdad:ffff::/32)

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev config srv6 my-sid entry

Configure uA/uN/uDT46 entry: &lt;fn&gt; type ...

```text
Usage: fboss2-dev config srv6 my-sid entry [OPTIONS] [entry_args...]

Positionals:
  entry_args TEXT ...         <function> type <adjacency|node|decap> [type-specific args]

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev delete srv6 my-sid entry

Remove one MySID function entry

```text
Usage: fboss2-dev delete srv6 my-sid entry [OPTIONS] function

Positionals:
  function TEXT REQUIRED      MySID function ID

Options:
  -h,--help                   Print this help message and exit
```

## switch

### fboss2-dev config switch

Configure switch-level settings

```text
Usage: fboss2-dev config switch [OPTIONS] [SUBCOMMAND]

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev delete switch

Delete switch-level settings

```text
Usage: fboss2-dev delete switch [OPTIONS] [SUBCOMMAND]

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev config switch admin-distance

Set administrative distance for a routing client

```text
Usage: fboss2-dev config switch admin-distance [OPTIONS] [client_distance...]

Positionals:
  client_distance TEXT ...    <client-id> <distance> - admin distance for a routing client (client-id: 0=BGP, 786=OpenR; distance: 0-255). Client-ids 1/2/3/4 are hardcoded and cannot be changed.

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev delete switch admin-distance

Remove the admin distance entry for a routing client: &lt;client-id&gt;

```text
Usage: fboss2-dev delete switch admin-distance [OPTIONS] [client_id...]

Positionals:
  client_id TEXT ...          <client-id> - routing client whose admin distance entry to remove (e.g. 0=BGP, 786=OpenR). Client-ids 1/2/3/4 are hardcoded and cannot be removed.

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev config switch hostname

Set switch hostname

```text
Usage: fboss2-dev config switch hostname [OPTIONS] hostname

Positionals:
  hostname TEXT REQUIRED      Switch hostname

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev config switch icmpv4-unavailable-src-addr

Set IPv4 source address for ICMP when no address is configured

```text
Usage: fboss2-dev config switch icmpv4-unavailable-src-addr [OPTIONS] ipv4-address

Positionals:
  ipv4-address TEXT REQUIRED  IPv4 source address for ICMP when no address is configured

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev delete switch icmpv4-unavailable-src-addr

Remove the ICMPv4 unavailable source address (agent falls back to the RFC 7600 default)

```text
Usage: fboss2-dev delete switch icmpv4-unavailable-src-addr [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev config switch resource-limit

Set a SW-agent resource-accountant limit (warmboot to apply)

```text
Usage: fboss2-dev config switch resource-limit [OPTIONS] resource_limit_attr_value(2x)

Positionals:
  resource_limit_attr_value TEXT x 2 REQUIRED
                              <attr> <value> where <attr> is one of: arp-max, hw-protection, l2-max, ndp-max. The *-max attrs take a non-negative integer and require hw-protection to be true; hw-protection takes true or false. The agent caps arp-max and ndp-max at the ASIC table size.

Options:
  -h,--help                   Print this help message and exit
```

## traffic-counter

### fboss2-dev config traffic-counter

Create or update a named traffic counter (PACKETS,BYTES)

```text
Usage: fboss2-dev config traffic-counter [OPTIONS] [name_and_types(2x)]

Positionals:
  name_and_types TEXT x 2     Counter name followed by a comma separated list of counter types (PACKETS,BYTES)

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev delete traffic-counter

Delete a traffic counter (refuses while a traffic-policy match action references it): &lt;name&gt;

```text
Usage: fboss2-dev delete traffic-counter [OPTIONS] [counter_name...]

Positionals:
  counter_name TEXT ...       <name> - name of the traffic counter to delete

Options:
  -h,--help                   Print this help message and exit
```

## tunnel

### fboss2-dev config tunnel

Configure tunnel settings

```text
Usage: fboss2-dev config tunnel [OPTIONS] [SUBCOMMAND]

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev delete tunnel

Delete (reset to default) tunnel settings

```text
Usage: fboss2-dev delete tunnel [OPTIONS] [SUBCOMMAND]

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev config tunnel ip-in-ip

Configure IP-in-IP tunnel (use 'encap' or 'decap')

```text
Usage: fboss2-dev config tunnel ip-in-ip [OPTIONS] [SUBCOMMAND]

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev delete tunnel ip-in-ip

Delete IP-in-IP tunnel or reset its attributes (use 'encap' or 'decap')

```text
Usage: fboss2-dev delete tunnel ip-in-ip [OPTIONS] [SUBCOMMAND]

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev config tunnel ip-in-ip decap

Configure IP-in-IP decap tunnel

```text
Usage: fboss2-dev config tunnel ip-in-ip decap [OPTIONS] [tunnel_config...]

Positionals:
  tunnel_config TEXT ...      <tunnel-id> [<attr> <value> ...] where <attr> is one of: destination, source, ttl-mode, dscp-mode, ecn-mode, termination-type, underlay-intf-id

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev delete tunnel ip-in-ip decap

Delete IP-in-IP decap tunnel or reset its attributes

```text
Usage: fboss2-dev delete tunnel ip-in-ip decap [OPTIONS] [tunnel_delete_args...]

Positionals:
  tunnel_delete_args TEXT ... <tunnel-id> [<attr> ...] — with no attrs, deletes the entire tunnel; otherwise resets the listed attrs. Resettable attrs: source, ttl-mode, dscp-mode, ecn-mode, termination-type

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev config tunnel ip-in-ip encap

Configure IP-in-IP encap tunnel

```text
Usage: fboss2-dev config tunnel ip-in-ip encap [OPTIONS] [tunnel_config...]

Positionals:
  tunnel_config TEXT ...      <tunnel-id> [<attr> <value> ...] where <attr> is one of: destination, source, ttl-mode, dscp-mode, ecn-mode, underlay-intf-id

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev delete tunnel ip-in-ip encap

Delete IP-in-IP encap tunnel or reset its attributes

```text
Usage: fboss2-dev delete tunnel ip-in-ip encap [OPTIONS] [tunnel_delete_args...]

Positionals:
  tunnel_delete_args TEXT ... <tunnel-id> [<attr> ...] — with no attrs, deletes the entire tunnel; otherwise resets the listed attrs. Resettable attrs: ttl-mode, dscp-mode, ecn-mode

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev config tunnel srv6

Configure SRv6 tunnel (use 'encap' or 'decap')

```text
Usage: fboss2-dev config tunnel srv6 [OPTIONS] [SUBCOMMAND]

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev delete tunnel srv6

Delete SRv6 tunnel or reset optional attributes

```text
Usage: fboss2-dev delete tunnel srv6 [OPTIONS] [SUBCOMMAND]

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev config tunnel srv6 decap

Configure SRv6 decap tunnel

```text
Usage: fboss2-dev config tunnel srv6 decap [OPTIONS] [tunnel_config...]

Positionals:
  tunnel_config TEXT ...      <tunnel-id> [ttl-mode uniform|pipe] [dscp-mode uniform|pipe] [ecn-mode uniform|pipe] [termination-type p2p|p2mp|mp2p|mp2mp]

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev delete tunnel srv6 decap

Delete SRv6 decap tunnel or reset optional attributes

```text
Usage: fboss2-dev delete tunnel srv6 decap [OPTIONS] [tunnel_delete_args...]

Positionals:
  tunnel_delete_args TEXT ... <tunnel-id> [ttl-mode|dscp-mode|ecn-mode|termination-type ...]; with no attributes, deletes the tunnel

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev config tunnel srv6 encap

Configure SRv6 encap tunnel

```text
Usage: fboss2-dev config tunnel srv6 encap [OPTIONS] [tunnel_config...]

Positionals:
  tunnel_config TEXT ...      <tunnel-id> underlay-intf-id <id> source <IPv6> [ttl-mode uniform|pipe] [dscp-mode uniform|pipe] [ecn-mode uniform|pipe] [termination-type p2p|p2mp|mp2p|mp2mp]

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev delete tunnel srv6 encap

Delete SRv6 encap tunnel or reset optional attributes

```text
Usage: fboss2-dev delete tunnel srv6 encap [OPTIONS] [tunnel_delete_args...]

Positionals:
  tunnel_delete_args TEXT ... <tunnel-id> [ttl-mode|dscp-mode|ecn-mode|termination-type ...]; with no attributes, deletes the tunnel

Options:
  -h,--help                   Print this help message and exit
```

## vlan

### fboss2-dev config vlan

Configure VLAN settings

```text
Usage: fboss2-dev config vlan [OPTIONS] [vlan_id...] [SUBCOMMAND]

Positionals:
  vlan_id TEXT ...            VLAN ID (1-4094)

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev delete vlan

Delete a VLAN and its interface (refuses while it is the default VLAN or a port's ingress VLAN)

```text
Usage: fboss2-dev delete vlan [OPTIONS] [vlan_id...]

Positionals:
  vlan_id TEXT ...            VLAN ID (1-4094)

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev config vlan default

Set global default VLAN ID for untagged traffic

```text
Usage: fboss2-dev config vlan default [OPTIONS] [vlan_id...]

Positionals:
  vlan_id TEXT ...            VLAN ID (1-4094)

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev config vlan port

Configure VLAN port settings

```text
Usage: fboss2-dev config vlan port [OPTIONS] [ports...] [SUBCOMMAND]

Positionals:
  ports TEXT ...              Port(s)

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev config vlan port taggingMode

Set VLAN port tagging mode (tagged, untagged, priority-tagged)

```text
Usage: fboss2-dev config vlan port taggingMode [OPTIONS] [port_and_tagging_mode...]

Positionals:
  port_and_tagging_mode TEXT ...
                              Port name and tagging mode (e.g., eth1/1/1 tagged|untagged|priority-tagged)

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev config vlan static-mac

Manage static MAC entries for VLANs

```text
Usage: fboss2-dev config vlan static-mac [OPTIONS] [SUBCOMMAND]

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev config vlan static-mac add

Add a static MAC entry to a VLAN

```text
Usage: fboss2-dev config vlan static-mac add [OPTIONS] [mac_and_port...]

Positionals:
  mac_and_port TEXT ...       MAC address and port name (e.g., AA:BB:CC:DD:EE:FF eth1/1/1)

Options:
  -h,--help                   Print this help message and exit
```

### fboss2-dev config vlan static-mac delete

Delete a static MAC entry from a VLAN

```text
Usage: fboss2-dev config vlan static-mac delete [OPTIONS] [msg...]

Positionals:
  msg TEXT ...                Message

Options:
  -h,--help                   Print this help message and exit
```
