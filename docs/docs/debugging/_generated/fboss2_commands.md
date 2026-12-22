## Forwarding

### fboss2 show acl

Show ACL information

```text
Usage: fboss2 show acl [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
```

Displays the configured ACL tables and their entries: each ACL's name, priority, match fields (IP, DSCP, protocol, TTL, etc.), action, and whether it's enabled. Use it to review packet-classification and control-plane policing rules.

```text
ACL Table Name: AclTable1
Acl: cpuPolicing-high-NetworkControl-ff02::/16
   priority: 2
   dst ip: ff02::/16
   dscp: 48
   action: permit
   enabled: 1

Acl: mpls-dest-nomatch
   priority: 4
   lookup class port: Restricted
   action: permit
   enabled: 1

Acl: ttld-interconnect
   priority: 100004
   src ip: 2001:db8:1c00::/40
   proto: 6
   ttl: 128
   action: permit
   enabled: 1
```

### fboss2 show aggregate-port

Show aggregate port information

```text
Usage: fboss2 show aggregate-port [OPTIONS] [ports...]

Positionals:
  ports TEXT ...              Port(s)

Options:
  -h,--help                   Print this help message and exit
```

Displays each link-aggregation group (port-channel): its description, active/configured/min member counts, per-member link and forwarding state, and the routed interfaces (RIFs) with their addresses. Use it to verify LAG membership and health.

```text

Port name: Port-Channel5133
Description: aggregate to peer001
Active members/Configured members/Min members: 2/2/2
         Member:   eth5/1/1, id:  72, Link:    Up, Fwding:  True, Rate: Slow
         Member:   eth5/3/1, id:  91, Link:    Up, Fwding:  True, Rate: Slow
RIFs:
         OS Interface: fboss2049, ID: 2049
         Addresses:
                 2001:db8:c::1/127
                 fe80::200:11ff:fe22:33aa/64

Port name: Port-Channel5143
Description: aggregate to peer002
Active members/Configured members/Min members: 2/2/2
         Member:   eth5/5/1, id: 106, Link:    Up, Fwding:  True, Rate: Slow
         Member:   eth5/7/1, id: 123, Link:    Up, Fwding:  True, Rate: Slow
RIFs:
         OS Interface: fboss2053, ID: 2053
         Addresses:
                 2001:db8:c:2::1/127
                 fe80::200:11ff:fe22:33aa/64
```

### fboss2 show arp

Show ARP information

```text
Usage: fboss2 show arp [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
```

Displays the switch's ARP table: each resolved IPv4 neighbor, the interface or port it was learned on, its VLAN, and reachability state. Use it to confirm L3 next-hops are present before debugging routing.

```text
IP Address            MAC Address        Interface   VLAN               State         TTL      CLASSID     Voq Switch
10.0.0.1              02:90:fb:5e:00:01  eth1/1/1    downlinks (2000)   REACHABLE     45013    0           --
10.0.0.2              02:90:fb:5e:00:02  eth2/1/1    uplink_1 (4001)    REACHABLE     21045    0           --
```

### fboss2 show cpuport

Show cpu port information

```text
Usage: fboss2 show cpuport [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
```

Displays per-CPU-queue statistics for each switch: the queue ID and name, ingress packet count, and discarded packet count. Use it to see how CPU-bound traffic is classified and whether any CPU queue is dropping.

```text
 Switch ID  CPU Queue ID  Queue Name        Ingress Packets  Discard Packets
-----------------------------------------------------------------------------------
 0          0             cpuQueue-low      532819           431625
 0          1             cpuQueue-default  0                0
 0          2             cpuQueue-mid      93986419         0
 0          9             cpuQueue-high     182542535        0
```

### fboss2 show dsf

Show DSF device information

```text
Usage: fboss2 show dsf [OPTIONS] [SUBCOMMAND]

Options:
  -h,--help                   Print this help message and exit
```

Not yet documented.

### fboss2 show dsf subscription

Show DSF subscription status/path other other devices

```text
Usage: fboss2 show dsf subscription [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
```

Displays this switch's DSF FSDB subscriptions to its peer switches: each peer's name and address, the subscription state, how long it has been established, and the FSDB paths subscribed to. DSF-only — applies to DSF switches and returns data only in a DSF topology.

```text
Name                                                        State                    Est Since                Subscription Paths
edsw001::2001:db8:1::1                                      ESTABLISHED              66d 22h 52m 57s          agent/switchState/systemPortMaps; agent/switchState/interfaceMaps; agent/fsdbSubscriptions/rdsw010::2001:db8:2::1
edsw002::2001:db8:1::2                                      ESTABLISHED              66d 22h 52m 57s          agent/switchState/systemPortMaps; agent/switchState/interfaceMaps; agent/fsdbSubscriptions/rdsw010::2001:db8:2::1
edsw003::2001:db8:1::3                                      ESTABLISHED              65d 16h 21m 39s          agent/switchState/systemPortMaps; agent/switchState/interfaceMaps; agent/fsdbSubscriptions/rdsw010::2001:db8:2::1
```

### fboss2 show dsfnodes

Show DsfNodes cluster

```text
Usage: fboss2 show dsfnodes [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
```

Displays the DSF nodes known to the switch: each node's name, switch ID, type (interface node or fabric node), and system port ID ranges (interface nodes only). DSF-only — applies to DSF switches and returns data only in a DSF topology.

```text
 Name     Switch Id  Type         System port ranges
------------------------------------------------------------------
 rdsw001  0          Intf Node    (185, 212), (16569, 16596)
 rdsw002  4          Intf Node    (213, 240), (16597, 16624)
 fdsw001  2560       Fabric Node  --
 fdsw002  2564       Fabric Node  --
```

### fboss2 show fabric

Show Fabric connectivity

```text
Usage: fboss2 show fabric [OPTIONS] [SUBCOMMAND]

Options:
  -h,--help                   Print this help message and exit
```

Displays the switch's fabric links: for each local fabric port, the discovered and expected peer switch (with switch ID), peer port, and whether they match. DSF-only — applies to disaggregated scheduled fabric (DSF) switches and returns data only in a DSF topology.

```text
 Local Port  Peer Switch (Id)  Exp Peer Switch (Id)  Peer Port (Id)   Exp Peer Port (Id)  Match
-------------------------------------------------------------------------------------------------------
 fab1/1/1    fdsw001(2722)     fdsw001(2722)         fab1/103/5(63)   fab1/103/5(63)      Yes
 fab1/1/2    fdsw001(2720)     fdsw001(2720)         fab1/103/6(195)  fab1/103/6(195)     Yes
 fab1/1/5    fdsw002(2726)     fdsw002(2726)         fab1/103/5(63)   fab1/103/5(63)      Yes
```

### fboss2 show fabric inputBalance

Show Fabric input balanced given destination switch name(s)

```text
Usage: fboss2 show fabric inputBalance [OPTIONS] [switch_name_list...]

Positionals:
  switch_name_list TEXT ...   Switch Name(s)

Options:
  -h,--help                   Print this help message and exit
```

Displays fabric input/output capacity balance toward one or more destination switches: for each destination, source switch and virtual device, whether the path is balanced, its input and output capacity, and any input or output link failures. Takes one or more switch names as an argument. DSF-only — applies to fabric switches and returns data only in a DSF topology.

```text
 Destination  Source   VirtualDeviceID  Balanced  InputCapacity  OutputCapacity  InputLinkFailure  OutputLinkFailure
------------------------------------------------------------------------------------------------------------------------------
 rdsw015      sdsw124  0                True      1              1               0                 0
 rdsw015      sdsw124  1                True      1              1               0                 0
 rdsw015      sdsw124  2                True      1              1               0                 0
 rdsw015      sdsw124  3                True      1              1               0                 0
 rdsw015      sdsw125  0                True      1              1               0                 0
 rdsw015      sdsw125  1                True      1              1               0                 0
 rdsw015      sdsw125  2                True      1              1               0                 0
 rdsw015      sdsw125  3                True      1              1               0                 0
```

### fboss2 show fabric monitoring counters

Show Fabric link monitoring counters

```text
Usage: fboss2 show fabric monitoring counters [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
```

Not yet documented.

### fboss2 show fabric monitoring details

Show Fabric link monitoring details

```text
Usage: fboss2 show fabric monitoring details [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
```

Not yet documented.

### fboss2 show fabric reachability

Show Fabric ports that can reach the given switch name. Returns reachability data from SW cache by default.

```text
Usage: fboss2 show fabric reachability [OPTIONS] [switch_name_list...] [SUBCOMMAND]

Positionals:
  switch_name_list TEXT ...   Switch Name(s)

Options:
  -h,--help                   Print this help message and exit
```

Displays, per remote switch, how many and which local fabric ports can reach it. DSF-only — applies to DSF switches and returns data only in a DSF topology.

```text
 Switch Name  Reachable via # Ports  Reachable Via Ports
------------------------------------------------------------------------------
 rdsw018      4                      fab1/1/1 fab1/1/2 fab1/1/3 fab1/1/4
 rdsw019      4                      fab1/2/1 fab1/2/2 fab1/2/3 fab1/2/4
```

### fboss2 show fabric reachability uncached

Get reachability information directly from hardware

```text
Usage: fboss2 show fabric reachability uncached [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
```

Displays, per remote switch, how many and which local fabric ports can reach it, read directly from hardware instead of the agent's cached reachability data. Use it when the cached reachability information is suspected to be stale. DSF-only — applies to DSF switches and returns data only in a DSF topology.

```text
 Switch Name  Reachable via # Ports  Reachable Via Ports
--------------------------------------------------------------------------------------------------------------------------
 rdsw015      8                      fab1/33/1 fab1/33/2 fab1/33/3 fab1/33/4 fab1/34/1 fab1/34/2 fab1/34/3 fab1/34/4
```

### fboss2 show fabric topology

Show Fabric topology per virtual device

```text
Usage: fboss2 show fabric topology [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
```

Displays the fabric topology from a fabric switch's view: per virtual device, the number of connections and the remote interface switch reached, with the connecting fabric ports. DSF-only, and specifically FDSW-only — it works on fabric switches (FDSW), not on rack switches (RDSW).

```text
 Virtual device Id  Num connections  Remote Switch (Id)  Remote Switch  Connecting Ports
-----------------------------------------------------------------------------------------------
 0                  1                0                   rdsw001        fab1/1/4
 0                  1                4                   rdsw002        fab1/1/8
 0                  1                8                   rdsw003        fab1/9/4
```

### fboss2 show flowlet

Show Flowlet information

```text
Usage: fboss2 show flowlet [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
```

Not yet documented.

### fboss2 show host

Show Host Information

```text
Usage: fboss2 show host [OPTIONS] [ports...]

Positionals:
  ports TEXT ...              Port(s)

Options:
  -h,--help                   Print this help message and exit
```

Displays per-port host/link information: the connected hostname, admin and link state, speed, FEC mode, and error/discard counters. Use it to check per-port link health and connectivity.

```text
 Port      ID  Queue ID  Hostname                   Admin State  Link State  Speed  FEC       InErr  InDiscard  OutErr  OutDiscard
------------------------------------------------------------------------------------------------------------------------------------------------
 eth1/1/1  1   Olympic   eth1-64-1.peer001.example  Enabled      Up          400G   RS544_2N  0      7          0       12
 eth1/2/1  3   Olympic   eth1-64-1.peer002.example  Enabled      Up          400G   RS544_2N  0      5          0       9
```

### fboss2 show l2

Show L2 Table

```text
Usage: fboss2 show l2 [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
```

Displays the switch's L2/MAC forwarding entries. On NPU platforms this is a compatibility shim that redirects to `show mac details`; run that command to see the per-entry MAC address, port/trunk, VLAN, entry type and class ID.

```text
Please run "show mac details" for L2 entries.
```

### fboss2 show mac blocked

Show details of blocked MAC addresses

```text
Usage: fboss2 show mac blocked [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
```

Not yet documented.

### fboss2 show mac details

Show details of the MAC(L2) table

```text
Usage: fboss2 show mac details [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
```

Displays the switch's L2 MAC address table: each learned MAC, the port or trunk and VLAN it was learned on, the entry type, and any class ID. Use it to verify L2 learning and locate where a host is connected.

```text
MAC Address             Port/Trunk         VLAN          TYPE               CLASSID
02:00:11:22:33:01       eth1/37/5          2074          Validated          -
02:00:11:22:33:02       eth1/37/1          2073          Validated          -
02:00:11:22:33:03       eth1/25/1          2049          Validated          -
```

### fboss2 show mirror

Show mirror

```text
Usage: fboss2 show mirror [OPTIONS] [mirrors...]

Positionals:
  mirrors TEXT ...            Mirror(s)

Options:
  -h,--help                   Print this help message and exit
```

Displays configured traffic mirror / sFlow sessions: each mirror's resolution status, egress port, tunnel type (GRE or sFlow), tunnel source/destination MAC, IP and UDP ports, DSCP, and TTL. Use it to verify mirroring and sFlow export configuration.

```text
 Mirror                       Status  Egress Port  Egress Port Name  Tunnel Type  Src MAC            Src IP         Src UDP Port  Dst MAC            Dst IP         Dst UDP Port  DSCP  TTL
----------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------
 fboss_dcflow_traffic_mirror  Active  5            eth3/5/1          sFlow        02:00:11:22:33:01  2001:db8:a::1  12355         02:00:11:22:33:02  2001:db8:b::1  6343          42    127
```

### fboss2 show mpls route

Show details of MPLS routes

```text
Usage: fboss2 show mpls route [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
```

Not yet documented.

### fboss2 show my-mac

Show MY_MAC entries

```text
Usage: fboss2 show my-mac [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
```

Displays the additional router MACs (MY_MAC) configured in switchSettings.myMacs. Packets destined to one of these MACs on the given VLAN are routed, in addition to packets destined to the interface MAC. Prints a message when no entries are configured, including on ASICs that do not support MY_MAC.

```text
 VLAN  MAC Address
----------------------------
 2001  02:00:00:00:00:01
 2001  02:00:00:00:00:02
```

### fboss2 show mysid

Show MySid entries

```text
Usage: fboss2 show mysid [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
```

Displays the SRv6 MySID table: each locally-instantiated SID prefix, its behavior/type, and (when resolved) the nexthop link-local and egress interface. Use it to inspect SRv6 segment endpoints.

```text
MySid: fdad:ffff:0001::/48  Type: ADJACENCY_MICRO_SID
MySid: fdad:ffff:0002::/48  Type: ADJACENCY_MICRO_SID
        Resolved via:
                fe80::200:11ff:fe22:3301 via Port-Channel914, fboss2006
MySid: fdad:ffff:0003::/48  Type: BINDING_MICRO_SID
        Destination:
                fe80::200:11ff:fe22:3303@fboss2007 SRv6 SID List [fdad:ffff:7fff::]
        Resolved via:
                fe80::200:11ff:fe22:3303 via Port-Channel915, fboss2007 SRv6 SID List [fdad:ffff:7fff::]
        Backup resolved via:
                fe80::200:11ff:fe22:3304 via Port-Channel916, fboss2008 SRv6 SID List [fdad:ffff:7fff::]
MySid: fdad:ffff:7fff::/48  Type: DECAPSULATE_AND_LOOKUP
```

### fboss2 show namednexthopgroups

Show named next hop groups

```text
Usage: fboss2 show namednexthopgroups [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
```

Displays the switch's named nexthop groups (e.g. SRv6 LSP groups): each group's name and programming status, and its member nexthops with egress interface and SRv6 SID list. Unlike `show nexthopgroups`, only named groups are listed. Use it to inspect SRv6/named-LSP nexthop-group programming.

```text
NextHopGroup: lspgrp_dc1-dc2-t000-class  Id: 3  Programmed: no
  fe80::200:11ff:fe22:3302 dev fboss2002 SRv6 SID List [fdad:ffff:7fff::]
NextHopGroup: lspgrp_dc1-dc2-t001-class  Id: 4  Programmed: yes
  fe80::200:11ff:fe22:3301 dev fboss2001 SRv6 SID List [fdad:ffff:7fff::]
NextHopGroup: lspgrp_rb01-01_dc1-dc2-gold-class  Id: 5  Programmed: yes
  fe80::200:11ff:fe22:3308 dev fboss2008 SRv6 SID List [fdad:ffff:7fff::]
  fe80::200:11ff:fe22:3307 dev fboss2007 SRv6 SID List [fdad:ffff:7fff::]
  fe80::200:11ff:fe22:3302 dev fboss2002 SRv6 SID List [fdad:ffff:7fff::]
  fe80::200:11ff:fe22:3301 dev fboss2001 SRv6 SID List [fdad:ffff:7fff::]
```

### fboss2 show ndp

Show NDP information

```text
Usage: fboss2 show ndp [OPTIONS] [ipv6Addrs...]

Positionals:
  ipv6Addrs TEXT ...          IPv6 addr(s)

Options:
  -h,--help                   Print this help message and exit
```

Displays the switch's IPv6 NDP neighbor table: each resolved IPv6 neighbor, the interface it was learned on, its VLAN/interface ID, reachability state, and TTL. Use it to confirm IPv6 next-hops are present before debugging routing.

```text
 IP Address                MAC Address        Interface  VLAN/InterfaceID  State      TTL    CLASSID  Voq Switch  Resolved Since
-------------------------------------------------------------------------------------------------------------------------------------------
 fe80::200:11ff:fe22:3301  02:00:11:22:33:01  eth1/1/1   vlan2001 (2001)   REACHABLE  3814   0        --          --
 2001:db8:a::3e            02:00:11:22:33:01  eth1/1/1   vlan2001 (2001)   REACHABLE  36122  0        --          --
 fe80::200:11ff:fe22:3302  02:00:11:22:33:02  eth1/2/1   vlan2003 (2003)   REACHABLE  32225  0        --          --
```

### fboss2 show nexthopgroups

Show next hop groups

```text
Usage: fboss2 show nexthopgroups [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
```

Displays the switch's nexthop groups: each group's name and programming status, its member nexthops (address, egress interface, weight, cost), and any SRv6 SID list. Use it to inspect ECMP / nexthop-group programming.

```text
NextHopGroup: --  Id: 1  Programmed: yes
  fe80::200:11ff:fe22:3301 dev fboss2008 cost 202
  fe80::200:11ff:fe22:3302 dev fboss2002 cost 202
NextHopGroup: lspgrp_example  Id: 2  Programmed: yes
  fe80::200:11ff:fe22:3301 dev fboss2008 SRv6 SID List [fdad:ffff:7fff::]
```

### fboss2 show pbr

Show PBR policies

```text
Usage: fboss2 show pbr [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
```

Displays the switch's PBR (class-based forwarding) policies: each policy's default next hop group, the next hop group each traffic class is redirected to, the PbrAclTable entry that implements it with its packet and byte counters, and whether the policy is programmed. Policies that redirect the same traffic class to the same next hop group share a counter. Programmed means every traffic class has its PbrAclTable entry, which the agent installs once a route names the policy's default next hop group. Use it to check PBR policy installation.

```text
 Policy                             Default NHG                        Programmed  Class    Redirect NHG                         ACL Entry                              Packets  Bytes
----------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------
 lspgrp_rb01-01_dc1-dc2-gold-class  lspgrp_rb01-01_dc1-dc2-gold-class  yes         CLASS_2  lspgrp_rb01-01_dc1-dc2-silver-class  lspgrp_rb01-01_dc1-dc2-gold-class_tc2  1234567  987654321
```

### fboss2 show rif

Show RIF information

```text
Usage: fboss2 show rif [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
```

Displays the switch's router interfaces (RIFs): each RIF's ID, OS interface, VLAN, router ID, MAC, MTU, type, liveness, scope, member ports, and configured IP addresses. Use it to inspect L3 interface configuration.

```text
 RIF           RIFID  OS Intf    VlanID  RouterID  MAC                MTU   TYPE  Liveness  Scope  Ports     Addresses
------------------------------------------------------------------------------------------------------------------------------------------------------
 Interface 10  10     fboss10    10      0         02:00:11:22:33:01  9000  --    --        LOCAL            2001:db8:a::/128
                                                                                                             fe80::200:11ff:fe22:3301/64
 vlan2001      2001   fboss2001  2001    0         02:00:11:22:33:01  9000  --    --        LOCAL  eth1/1/1  2001:db8:b::63/127
                                                                                                             fe80::200:11ff:fe22:3301/64
```

### fboss2 show route

Show Route information

```text
Usage: fboss2 show route [OPTIONS] [SUBCOMMAND]

Options:
  -h,--help                   Print this help message and exit
  --clientID TEXT             Only show routes from this client (ClientID name, e.g. BGPD, STATIC_ROUTE, INTERFACE_ROUTE, or its numeric value)
```

Displays the switch's routing table: each destination prefix and its ECMP nexthops (via address, egress interface, and weight). Use it to inspect installed routes and their paths.

```text
Network Address: 100::/64
Network Address: 2001:db8:2215:f000::/52
        via 2001:db8:e22f:219::2a dev fboss2006 weight 1
        via 2001:db8:e22f:119::3a dev fboss2008 weight 1
```

### fboss2 show route counters

Show route counters

```text
Usage: fboss2 show route counters [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
```

Displays route counter values aggregated across all hardware switches, including byte and packet counts.

```text
 Counter ID             Bytes  Packets
-------------------------------------------
 route.counter.example  4096   32
```

### fboss2 show route details

Show details of the route table

```text
Usage: fboss2 show route details [OPTIONS] [ipAddrs...]

Positionals:
  ipAddrs TEXT ...            IPv4 or IPv6 addr(s)

Options:
  -h,--help                   Print this help message and exit
```

Displays the full routing-table entry for each prefix: the advertising client and admin distance, the ECMP nexthop set with weights, counter/class IDs, and the resolved forwarding nexthops with egress interfaces. Use it to inspect how a route is programmed and forwarded.

```text

Network Address: 2001:db8:101c::/47
> Client: BGPD (Admin Distance: 20)
      Nexthops:
        2001:db8:e03f:1af8::28 weight 8
        2001:db8:e03f:1af9::28 weight 7
        2001:db8:e03f:1afa::28 weight 8
      Counter Id: None
      Class Id: None
  Action: Nexthops
  Forwarding via:
    2001:db8:e03f:1af8::28 dev eth9/1/1 weight 8
    2001:db8:e03f:1af9::28 dev eth9/3/1 weight 7
    2001:db8:e03f:1afa::28 dev eth9/5/1 weight 8
  Overridden ECMP mode: None
```

### fboss2 show route summary

Print a summary of routing tables

```text
Usage: fboss2 show route summary [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
```

Displays a summary of the routing table: counts of IPv4 routes, IPv6 routes by prefix length, the total, and the approximate hardware route entries used. Use it for a quick capacity and scale check.

```text
Route Table Summary:

     10202 v4 routes
     15517 v6 routes (/64 or smaller)
      2476 v6 routes (bigger than /64)
     17993 v6 routes (total)
     51140 approximate hw entries used
```

### fboss2 show systemport

Show system port information

```text
Usage: fboss2 show systemport [OPTIONS] [sys_ports...]

Positionals:
  sys_ports TEXT ...          System port in the format switch:moduleNum/port/subport
                              e.g. rdsw001.pod01.zone01.dc1:eth1/5/3 will be parsed to five parts: rdsw001.pod01.zone01.dc1 (switch name), eth(module name)1(module number), 5(port number), 3(subport number)


Options:
  -h,--help                   Print this help message and exit
```

Displays the VOQ system ports: each port's ID, name, switch/core indices, speed, VOQ count, QoS policy, remote system-port type and liveness, and scope. Use it on DSF/VOQ switches to inspect system-port programming.

```text
 ID     Name               SwitchIndex  Speed  NumVoqs  QosPolicy           CoreIndex  CorePortIndex  RemoteSystemPortType  RemoteSystemPortLivenessStatus  Scope
-------------------------------------------------------------------------------------------------------------------------------------------------------------------------------
 30908  peer001:eth1/11/1  --           800G   3        ai-queue-policy-v2  1          1              DYNAMIC               LIVE                            GLOBAL
 14526  peer001:eth1/12/1  --           800G   3        ai-queue-policy-v2  1          4              DYNAMIC               LIVE                            GLOBAL
 14524  peer001:eth1/13/1  --           800G   3        ai-queue-policy-v2  1          0              DYNAMIC               LIVE                            GLOBAL
```

### fboss2 show teflow

Show teflow information

```text
Usage: fboss2 show teflow [OPTIONS] [ipv6Addrs...]

Positionals:
  ipv6Addrs TEXT ...          IPv6 addr(s)

Options:
  -h,--help                   Print this help message and exit
```

Not yet documented.

### fboss2 show vrf

Show VRFs and their ports

```text
Usage: fboss2 show vrf [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
```

Displays the VRFs on the switch. For each VRF it shows the VRF ID, the name, the VNI mapped to the VRF, and the ports of the interfaces in the VRF.

```text
 VRF  Name       VNI    Ports
-----------------------------------------------
 0    --         --     eth1/1/1 eth1/2/1
 100  tenant100  10100  eth1/3/1
```

## PHY

### fboss2 show interface

Show Interface information

```text
Usage: fboss2 show interface [OPTIONS] [ports...] [SUBCOMMAND]

Positionals:
  ports TEXT ...              Port(s)

Options:
  -h,--help                   Print this help message and exit
```

Displays each interface's operational status, speed, VLAN, MTU, configured IP addresses, and description. Use it for a quick overview of a port's configuration and addressing.

```text
+-----------+--------+-------+------+------+-----------------------------+------------------------------+
| Interface | Status | Speed | VLAN | MTU  | Addresses                   | Description                  |
---------------------------------------------------------------------------------------------------------
| eth1/1/1  | up     | 400G  | 2001 | 9000 | 2001:db8:a::3f/127          | neighbor peer001 on eth1/1/1 |
|           |        |       |      |      | fe80::200:11ff:fe22:3301/64 |                              |
+-----------+--------+-------+------+------+-----------------------------+------------------------------+
| eth1/2/1  | up     | 200G  | 2003 | 9000 | 2001:db8:b::1/127           | neighbor peer002 on eth1/2/1 |
|           |        |       |      |      | fe80::200:11ff:fe22:3302/64 |                              |
+-----------+--------+-------+------+------+-----------------------------+------------------------------+
```

### fboss2 show interface capabilities

Show Supported Port capabilities on the ports

```text
Usage: fboss2 show interface capabilities [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
```

Lists the port profiles each interface can run with the optics currently plugged in, one row per interface with each supported profile on its own line. Profiles the transceiver cannot support are left out. A profile name encodes speed, lane count, modulation, FEC and media; for example PROFILE_400G_4_PAM4_RS544X2N_OPTICAL is 400G over 4 PAM4 lanes with RS544 FEC on optics. Name interfaces before the command (for example 'show interface eth1/1/1 capabilities') to limit the output; with none, every interface is listed. Check this before changing an interface's speed or profile.

```text
 Interface  Profiles
-------------------------------------------------------------------
 eth1/1/1   PROFILE_100G_4_NRZ_RS528_OPTICAL
            PROFILE_200G_4_PAM4_RS544X2N_OPTICAL
            PROFILE_400G_4_PAM4_RS544X2N_OPTICAL
            PROFILE_800G_8_PAM4_RS544X2N_OPTICAL
```

### fboss2 show interface counters

Show Interface Counters

```text
Usage: fboss2 show interface counters [OPTIONS] [SUBCOMMAND]

Options:
  -h,--help                   Print this help message and exit
```

Displays per-interface traffic counters: inbound/outbound byte counts and unicast/multicast/broadcast packet counts. Use it to check traffic volumes and spot imbalances.

```text
 Interface Name  Bytes(in)        Unicast Pkts(in)  Multicast Pkts(in)  Broadcast Pkts(in)  Bytes(out)       Unicast Pkts(out)  Multicast Pkts(out)  Broadcast Pkts(out)
-----------------------------------------------------------------------------------------------------------------------------------------------------------------------------------
 eth1/1/1        673784998014233  203100360208      0                   0                   751980313621180  241044633532       0                    0
 eth1/2/1        460058508909866  130586642176      0                   0                   538242637301265  142109732536       0                    0
 eth1/11/1       0                0                 0                   0                   457110           5079               0                    0
```

### fboss2 show interface counters fec

Show Interface counters fec

```text
Usage: fboss2 show interface counters fec [OPTIONS] [direction...] [SUBCOMMAND]

Positionals:
  direction TEXT ...          Link direction (required): system|line


Options:
  -h,--help                   Print this help message and exit
```

Not yet documented.

### fboss2 show interface counters fec ber

Show Interface counters fec ber

```text
Usage: fboss2 show interface counters fec ber [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
```

Displays per-interface FEC pre-correction bit error rate (BER). Takes a system or line argument: system shows the XPHY (gearbox) system-side and transceiver-system BER; line shows the ASIC, XPHY line-side, and transceiver-line BER. Use it to gauge link error rates.

```text
 Interface Name  XPHY_SYSTEM  TRANSCEIVER_SYSTEM
-----------------------------------------------------
 eth2/1/1        3e-10        -
 eth2/2/1        4.95e-09     -
 eth2/5/1        4.14e-08     -
```

### fboss2 show interface counters fec histogram

Show Interface counters fec histogram

```text
Usage: fboss2 show interface counters fec histogram [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
```

Not yet documented.

### fboss2 show interface counters fec tail

Show Interface counters fec tail

```text
Usage: fboss2 show interface counters fec tail [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
```

Not yet documented.

### fboss2 show interface counters fec uncorrectable

Show Interface counters fec uncorrectable

```text
Usage: fboss2 show interface counters fec uncorrectable [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
```

Displays per-interface uncorrectable FEC codeword counts (total and over the last 10 minutes), by side. system shows XPHY-system and transceiver-system counts; line shows ASIC, XPHY-line, and transceiver-line counts. Use it to spot links taking uncorrectable FEC errors.

```text
 Interface Name  ASIC  ASIC_10min  XPHY_LINE  XPHY_LINE_10min  TRANSCEIVER_LINE  TRANSCEIVER_LINE_10min
----------------------------------------------------------------------------------------------------------------
 eth2/1/1        0     0           0          0                -                 -
 eth2/14/1       3     0           0          0                -                 -
```

### fboss2 show interface counters mka

Show Interface MKA counters

```text
Usage: fboss2 show interface counters mka [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
```

Not yet documented.

### fboss2 show interface errors

Show Interface Error Counters

```text
Usage: fboss2 show interface errors [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
```

Displays per-interface error and discard counters: input errors, input discards, output errors, and output discards. Use it to spot ports dropping or corrupting traffic.

```text
 Interface Name  Input Errors  Input Discards  Output Errors  Output Discards
------------------------------------------------------------------------------------
 eth1/1/1        0             7               0              2836
 eth1/2/1        0             164             0              84
 eth1/11/1       0             0               0              5079
```

### fboss2 show interface flaps

Show Interface Flap Counters

```text
Usage: fboss2 show interface flaps [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
```

Displays per-interface link-flap counts over the last 1, 10, and 60 minutes, plus the total since the last reboot. Use it to identify unstable links.

```text
 Interface Name  1 Min  10 Min  60 Min  Total (since last reboot)  Total Link Faults
--------------------------------------------------------------------------------------------
 eth1/1/1        0      0       0       13                         0
 eth1/2/1        0      0       0       1                          0
 eth1/11/1       0      0       0       0                          0
```

### fboss2 show interface phy

Show Phy info for asic and/or xphy

```text
Usage: fboss2 show interface phy [OPTIONS] [phyChipType...] [SUBCOMMAND]

Positionals:
  phyChipType TEXT ...        phy chip type(s), one or multiple of asic/xphy

Options:
  -h,--help                   Print this help message and exit
```

Shows PHY-level link state and error counters for each interface, or for the interfaces given on the command line. The ASIC's own serdes (IPHY) is read from wedge_agent; on platforms with external PHYs or retimers (XPHY), those are read from qsfp_service and shown as a second block per interface. Add asic or xphy to show only one of them. Each block starts with the link state, flap count, speed and when the data was collected, followed by, where the PHY reports them: PCS link status; RS FEC corrected and uncorrected codewords, pre-FEC BER and FEC tail (the highest symbol-error count seen in a codeword); a histogram of codewords by number of symbol errors; FEC alignment lock per FEC lane; interface type and link training; RX PMD signal detect, CDR lock, eye and SNR per serdes lane; TX PMD equalizer taps; and serdes receive parameters. The Live columns are the current state; the Changed columns show whether, or how many times, that state has changed. Rising uncorrected codewords or a FEC tail close to the code's correction limit point to a marginal link; N/A means the PHY does not report that value.

```text
 Interface            eth1/1/1
---------------------------------------
 PhyChipType          IPHY
 Link State           UP
 Link Flap Count      15
 Speed                FOURHUNDREDG
 IPHY Data Collected  0h 0m 10s ago
 IPHY-Line PCS
-----------------------------------------------
 IPHY-Line PCS RX Link Status Live     True
 IPHY-Line PCS RX Link Status Changed  0
 IPHY-Line RS FEC
----------------------------------------------------
 IPHY-Line Corrected codewords    180827939
 IPHY-Line Uncorrected codewords  83
 IPHY-Line Pre-FEC BER            5.8875e-10
 IPHY-Line Pre-FEC BER Source     CORRECTED_BITS
 IPHY-Line FEC Tail               2
 IPHY-Line Codeword stats  Symbol Errors  # of codewords
-------------------------------------------------------------
                           0              3718768377796
                           1              17403287
                           2              5421
                           3              10
                           4              0
                           5              0
                           6              0
                           7              0
                           8              0
                           9              0
                           10             0
                           11             0
                           12             0
                           13             0
                           14             0
                           15             0
 IPHY-Line RS FEC State  Lane  Alignment Lock Live  Alignment Lock Changed
--------------------------------------------------------------------------------
                         0     True                 0
                         1     True                 0
                         2     True                 0
                         3     True                 0
                         4     True                 0
                         5     True                 0
                         6     True                 0
                         7     True                 0
                         8     True                 0
                         9     True                 0
                         10    True                 0
                         11    True                 0
                         12    True                 0
                         13    True                 0
                         14    True                 0
                         15    True                 0
IPHY-Line Interface Type: SR4
IPHY-Line Link Training
  IPHY-Line Enabled                  False
 IPHY-Line RX PMD  Lane  RX Signal Detect Live  RX Signal Detect Changed  RX CDR Lock Live  RX CDR Lock Changed  Eye Heights  Eye Widths  Rx PPM  RX SNR
--------------------------------------------------------------------------------------------------------------------------------------------------------------------
                   0     True                   13                        True              0                                             N/A     N/A
                   1     True                   13                        True              0                                             N/A     N/A
                   2     True                   13                        True              0                                             N/A     N/A
                   3     True                   14                        True              0                                             N/A     N/A
 IPHY-Line TX PMD  Lane  Pre3  Pre2  Pre1  Main  Post1  Post2  Post3  Precoding
-------------------------------------------------------------------------------------------
                   0     N/A   0     0     0     0      0      0      N/A
                   1     N/A   0     0     0     0      0      0      N/A
                   2     N/A   0     0     0     0      0      0      N/A
                   3     N/A   0     0     0     0      0      0      N/A
 IPHY-Line Serdes Parameters  Lane  RVga  Dco  TpChn0  TpChn1  TpChn2  RxPf  RxPfLfq  RxPfHfq  RxFltM  RxFltS  RxTap1  RxTap2  RxEq3  RxEq2  RxEq1  RxEqM  RxEqP1  RxEqP2  RxReach  RxPrecoding
-----------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------
                              0     N/A   N/A  N/A     N/A     N/A     N/A   N/A      N/A      N/A     N/A     N/A     N/A     N/A    N/A    N/A    N/A    N/A     N/A     N/A      N/A
                              1     N/A   N/A  N/A     N/A     N/A     N/A   N/A      N/A      N/A     N/A     N/A     N/A     N/A    N/A    N/A    N/A    N/A     N/A     N/A      N/A
                              2     N/A   N/A  N/A     N/A     N/A     N/A   N/A      N/A      N/A     N/A     N/A     N/A     N/A    N/A    N/A    N/A    N/A     N/A     N/A      N/A
                              3     N/A   N/A  N/A     N/A     N/A     N/A   N/A      N/A      N/A     N/A     N/A     N/A     N/A    N/A    N/A    N/A    N/A     N/A     N/A      N/A
```

### fboss2 show interface phy rx-status

Read xphy RX signal detect, CDR lock and SNR per lane

```text
Usage: fboss2 show interface phy rx-status [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
```

Reads RX signal detect, CDR lock and SNR for each lane of the external PHY (xphy) on both the system and line side of the given interfaces. Values are read from the PHY when the command runs, not from the periodically collected PHY stats, so they are available even where periodic collection of these attributes is disabled. At least one interface is required. Values the PHY does not report show as N/A.

```text
 Interface  Side    Link Up  Lane  Signal Detect  SD Changed  CDR Lock  CDR Lock Changed  SNR (dB)
-------------------------------------------------------------------------------------------------------------
 eth1/1/1   SYSTEM  True     0     True           False       True      False             21.50
 eth1/1/1   SYSTEM  True     1     True           False       True      False             21.50
 eth1/1/1   LINE    True     0     True           False       True      False             21.50
 eth1/1/1   LINE    True     1     True           False       True      False             21.50
```

### fboss2 show interface phymap

Show External Phy Port Map

```text
Usage: fboss2 show interface phymap [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
```

Not yet documented.

### fboss2 show interface prbs

Show PRBS information

```text
Usage: fboss2 show interface prbs [OPTIONS] [component...] [SUBCOMMAND]

Positionals:
  component TEXT ...          name(s) of PRBS component, one or multiple of asic/xphy_system/xphy_line/transceiver_system/transceiver_line

Options:
  -h,--help                   Print this help message and exit
```

Not yet documented.

### fboss2 show interface prbs capabilities

Show PRBS capabilities

```text
Usage: fboss2 show interface prbs capabilities [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
```

Displays the PRBS polynomials each component of an interface supports: for every component (ASIC, gearbox system and line, transceiver system and line) the list of supported polynomials, left blank where the component supports none. Accepts an optional component name to narrow the output. Use it to find which PRBS patterns a link can run before starting a test.

```text
 Interface  Component           PRBS Polynomials
-----------------------------------------------------------------------------------
 eth1/1/1   ASIC                PRBS7,PRBS15,PRBS23,PRBS31,PRBS9,PRBS11,PRBS58
 eth1/1/1   GB_SYSTEM
 eth1/1/1   GB_LINE
 eth1/1/1   TRANSCEIVER_SYSTEM  PRBS31Q,PRBS31,PRBS15Q,PRBS15,PRBSSSPRQ
 eth1/1/1   TRANSCEIVER_LINE    PRBS31Q,PRBS31,PRBS15Q,PRBS15,PRBSSSPRQ
```

### fboss2 show interface prbs state

Show PRBS state

```text
Usage: fboss2 show interface prbs state [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
```

Displays the current PRBS configuration for each component of an interface: whether the generator and checker are enabled and which polynomial is programmed. Components that do not report a polynomial show the raw enum value. Accepts an optional component name to narrow the output. Use it to confirm whether a PRBS test is running on a link.

```text
 Interface  Component           Generator  Checker   Polynomial
----------------------------------------------------------------------
 eth1/1/1   ASIC                Disabled   Disabled  PRBS31
 eth1/1/1   GB_SYSTEM           Disabled   Disabled  0
 eth1/1/1   GB_LINE             Disabled   Disabled  0
 eth1/1/1   TRANSCEIVER_SYSTEM  Disabled   Disabled  0
 eth1/1/1   TRANSCEIVER_LINE    Disabled   Disabled  0
```

### fboss2 show interface prbs stats

Show PRBS stats

```text
Usage: fboss2 show interface prbs stats [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
```

Not yet documented.

### fboss2 show interface status

Show Interface Status

```text
Usage: fboss2 show interface status [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
```

Displays a per-interface status summary: description, link status, VLAN, speed, and the installed transceiver's vendor and part number. Use it to confirm link state and optic inventory at a glance.

```text
 Interface  Description                   Status  Vlan  Speed  Vendor     Part Number
---------------------------------------------------------------------------------------------------
 eth1/1/1   neighbor peer001 on eth1/1/1  up      2001  400G   Eoptolink  EOLO-168HG-02-1B
 eth1/2/1   neighbor peer002 on eth1/2/1  down    2003  200G   Eoptolink  EOLO-168HG-02-1B
```

### fboss2 show interface traffic

Show Interface Traffic

```text
Usage: fboss2 show interface traffic [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
```

Displays per-interface traffic rates against the discovered peer: inbound/outbound Mbps, utilization percent, and Kpps over a sampling interval. Use it to gauge link utilization and spot imbalances.

```text
No interfaces with In/Out errors - all-clear!

 Interface Name  Peer     Intvl  InMbps   InPct  InKpps  OutMbps  OutPct  OutKpps
--------------------------------------------------------------------------------------------
 eth1/1/1        peer001  0:60   1768.99  0.44%  54.00   437.21   0.11%   29.00
 eth1/2/1        peer002  0:60   17.99    0.00%  2.00    18.61    0.00%   3.00
 Total           --       --     1786.98  0.22%  56.00   455.82   0.06%   32.00
```

### fboss2 show interface transceiver

Show transceiver details for the interface

```text
Usage: fboss2 show interface transceiver [OPTIONS] [SUBCOMMAND]

Options:
  -h,--help                   Print this help message and exit
```

Displays the transceiver details qsfp_service has cached, in the same layout as wedge_qsfp_util: module and state machine state, media interface, firmware, per-lane host and media signals and settings, per-lane DOM monitors, the C-CMIS datapath latched alarms of each port, vendor info and tunable laser status. Latched alarms cover the interval since the previous qsfp_service refresh, and "-" means the module doesn't support that alarm. With no interfaces given, it shows every present transceiver; with interfaces, it shows the transceivers they belong to. Use "show interface transceiver verbose" to add interrupt flags and alarm thresholds.

```text
eth1/9  Interfaces: eth1/9/1, eth1/9/5
  Transceiver Management Interface: CMIS
  Module State: READY
    StateMachine State: TRANSCEIVER_PROGRAMMED
  Module Media Interface: FR4_200G
  Power Control: HIGH_POWER_OVERRIDE
  EEPROM Checksum: Valid
  Media Lane Signals:      Lane 1       Lane 2       Lane 3       Lane 4
    Rx LOS                 0            0            0            0
    Rx LOL                 0            0            0            0
  Media Lane Settings:     Lane 1       Lane 2       Lane 3       Lane 4
    Tx Disable             0            0            0            0
  Lane Dom Monitors:       Lane 1       Lane 2       Lane 3       Lane 4
    Tx Pwr (mW)            1.20         1.20         1.20         1.20
    Rx Pwr (mW)            1.10         1.10         1.10         1.10
    Tx Bias (mA)           45.50        45.50        45.50        45.50
  Global DOM Monitors:
    Temperature: 41.50 C
    Supply Voltage: 3.29 V
  Vendor Info:
    Vendor: VENDOR
    Vendor PN: PN-200G-FR4
    Vendor Rev: A
    Vendor SN: SN0001
    Date Code: 260101
```

### fboss2 show interface transceiver capabilities

Show transceiver diagnostic capabilities

```text
Usage: fboss2 show interface transceiver capabilities [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
```

Displays the diagnostic capabilities qsfp_service has discovered for the transceiver of each interface: CMIS diagnostics, VDM and CDB support, Tx/Rx output control, PRBS generator/checker support and polynomials, loopback, SNR and precoding override support, the C-CMIS datapath alarms (Tx/Rx Loss of Alignment, Remote Fault and Local Fault) and PCS alarms the module reports, and the Meta custom features (mode mismatch flag, DSP and laser temperature margins). With no interfaces given, it shows every present transceiver and its programmed interfaces.

```text
eth1/9  Interfaces: eth1/9/1
  General
    Diagnostics                       Yes
    VDM                               Yes
    CDB                               Yes
    Tx Output Control                 Yes
    Rx Output Control                 Yes
  PRBS
    Line                              Yes
    System                            Yes
    Line Polynomials                  PRBS31Q
    System Polynomials                PRBS13Q, PRBS31Q
  Loopback
    Line                              Yes
    System                            Yes
  SNR
    Line                              Yes
    System                            Yes
  Precoding
    Line                              No
    System                            No
  Datapath Alarms
    Tx LOA / RF / LF                  Yes / Yes / Yes
    Rx LOA / RF / LF                  No / Yes / Yes
    Tx / Rx PCS Alarm                 No / No
  Meta Custom
    Mode Mismatch Flag                No
    DSP Temp Margin                   No
    Laser Temp Margin                 No

eth1/10  Interfaces: eth1/10/1, eth1/10/5
  General
    Diagnostics                       Yes
    VDM                               Yes
    CDB                               Yes
    Tx Output Control                 Yes
    Rx Output Control                 Yes
  PRBS
    Line                              No
    System                            No
    Line Polynomials                  -
    System Polynomials                -
  Loopback
    Line                              No
    System                            No
  SNR
    Line                              Yes
    System                            Yes
  Precoding
    Line                              Yes
    System                            Yes
  Datapath Alarms
    Tx LOA / RF / LF                  No / No / No
    Rx LOA / RF / LF                  No / No / No
    Tx / Rx PCS Alarm                 No / No
  Meta Custom
    Mode Mismatch Flag                Yes
    DSP Temp Margin                   No
    Laser Temp Margin                 No
```

### fboss2 show interface transceiver eeprom

Read transceiver EEPROM registers

```text
Usage: fboss2 show interface transceiver eeprom [OPTIONS] [msg...] [SUBCOMMAND]

Positionals:
  msg TEXT ...                Message

Options:
  -h,--help                   Print this help message and exit
```

Reads and hex-dumps a contiguous byte range from the EEPROM of the transceiver on the given interface. Takes a page (hex like 0x10 or decimal; -1 for the lower page), a byte offset within the page (0-255), and a length (1-128). Use it to inspect specific optic registers during low-level debugging.

```text
Port: eth1/1/1
Transceiver ID: 0
Page: lower  Offset: 0  Length: 128

  0x0000: 11 07 02 00 00 00 00 00  00 00 00 00 00 00 00 00
  0x0010: 00 00 00 00 00 00 2A B6  00 00 82 55 00 00 00 00
  0x0020: 00 00 21 7C 26 37 1D AF  1D 67 5C 21 5C 21 5C 21
  0x0030: 5C 21 1D 73 1C 02 21 80  23 C2 00 00 00 00 00 00
  0x0040: 00 00 00 00 00 00 00 00  00 00 00 00 00 00 00 00
  0x0050: 00 00 00 00 00 00 00 AA  AA 00 00 00 00 01 00 00
  0x0060: 00 00 FF 00 00 00 00 00  00 00 00 00 00 0A 00 00
  0x0070: 00 00 00 00 00 00 00 00  00 00 00 00 00 00 00 03
```

### fboss2 show interface transceiver eeprom dump

Dump all diagnostic EEPROM pages

```text
Usage: fboss2 show interface transceiver eeprom dump [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
```

Not yet documented.

### fboss2 show interface transceiver performance-monitoring

Show transceiver VDM performance monitoring stats

```text
Usage: fboss2 show interface transceiver performance-monitoring [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
```

Displays the transceiver's VDM (Versatile Diagnostics Monitoring) performance monitoring stats for the media and host sides of an interface, as collected by qsfp_service over the last PM interval. Reports datapath pre-FEC BER and errored frames (min/max/avg/cur), FEC tail, and per-lane SNR, PAM4 level standard deviations, MPI and LTP. For coherent (DCO / 400G-800G ZR) modules it additionally reports the C-CMIS modulator bias, low-granularity CD/SOPMD, lane FEC PM (Page 34h) and link PM (Page 35h) parameters such as OSNR, DGD, PDL, Q-factor and SNR margin.

```text
Interface: eth1/1/1
Interval:  2024-12-31 23:45:00 -> 00:00:00 UTC (900 s)

MEDIA SIDE
 Parameter       Min        Max        Avg        Cur
------------------------------------------------------------------
 Datapath BER    1.200e-08  4.500e-08  2.100e-08  1.900e-08
 Errored Frames  0.000e+00  3.000e-06  5.000e-07  0.000e+00

 Lane  SNR (dB)  PAM4 L0 SD  PAM4 L1 SD  PAM4 L2 SD  PAM4 L3 SD  PAM4 MPI  PAM4 LTP  MPI Flags
---------------------------------------------------------------------------------------------------------
 1     19.50     0.021       0.023       0.022       0.024       0.031     0.014     none

    FEC tail cur/max:  3 / 6 (max supported 15)
```

### fboss2 show interface transceiver verbose

Show transceiver details with interrupt flags and thresholds

```text
Usage: fboss2 show interface transceiver verbose [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
```

Same as "show interface transceiver", plus the global and per-lane interrupt flags and the module's alarm and warning thresholds, like wedge_qsfp_util --verbose.

```text
eth1/9  Interfaces: eth1/9/1, eth1/9/5
  Transceiver Management Interface: CMIS
  Module State: READY
    StateMachine State: TRANSCEIVER_PROGRAMMED
  Module Media Interface: FR4_200G
  Power Control: HIGH_POWER_OVERRIDE
  Global Interrupt Flags:
    Temp: 0x00
    Vcc: 0x00
  Lane Interrupts:         Lane 1       Lane 2       Lane 3       Lane 4
    Tx Pwr High Alarm      -            -            -            -
    Tx Pwr High Warn       -            -            -            -
    Tx Pwr Low Alarm       -            -            -            -
    Tx Pwr Low Warn        -            -            -            -
    Tx Bias High Alarm     -            -            -            -
    Tx Bias High Warn      -            -            -            -
    Tx Bias Low Alarm      -            -            -            -
    Tx Bias Low Warn       -            -            -            -
    Rx Pwr High Alarm      -            -            -            -
    Rx Pwr High Warn       -            -            -            -
    Rx Pwr Low Alarm       -            -            -            -
    Rx Pwr Low Warn        -            -            -            -
  EEPROM Checksum: Valid
  Media Lane Signals:      Lane 1       Lane 2       Lane 3       Lane 4
    Rx LOS                 0            0            0            0
    Rx LOL                 0            0            0            0
  Media Lane Settings:     Lane 1       Lane 2       Lane 3       Lane 4
    Tx Disable             0            0            0            0
  Lane Dom Monitors:       Lane 1       Lane 2       Lane 3       Lane 4
    Tx Pwr (mW)            1.20         1.20         1.20         1.20
    Rx Pwr (mW)            1.10         1.10         1.10         1.10
    Tx Bias (mA)           45.50        45.50        45.50        45.50
  Global DOM Monitors:
    Temperature: 41.50 C
    Supply Voltage: 3.29 V
  Vendor Info:
    Vendor: VENDOR
    Vendor PN: PN-200G-FR4
    Vendor Rev: A
    Vendor SN: SN0001
    Date Code: 260101
```

### fboss2 show lldp

Show LLDP information

```text
Usage: fboss2 show lldp [OPTIONS] [ports...]

Positionals:
  ports TEXT ...              Port(s)

Options:
  -h,--help                   Print this help message and exit
```

Displays LLDP neighbors seen on each local interface: the discovered peer, the expected peer, the peer's port and platform, and a peer description. Use it to verify cabling and neighbor adjacency.

```text
 Local Int  Status  Expected-Peer  LLDP-Peer        Peer-Int   Platform  Peer Description
--------------------------------------------------------------------------------------------------------------
 eth1/1/1   up      peer001        peer001.example  eth1/64/1  FBOSS     neighbor peer001 on eth1/1/1
 eth1/2/1   up      peer002        peer002.example  eth1/64/1  FBOSS     neighbor peer002 on eth1/2/1
```

### fboss2 show port

Show Port information

```text
Usage: fboss2 show port [OPTIONS] [ports...] [SUBCOMMAND]

Positionals:
  ports TEXT ...              Port(s)

Options:
  -h,--help                   Print this help message and exit
```

Displays low-level port state: admin/link/active state, transceiver presence and ID, speed and port profile, hardware logical port ID, drain state, error flags, and cable length. With --detail, also displays cumulative hardware counters and FB303 traffic rates and packet/error counts over 1-minute, 10-minute and 1-hour windows. Use it for detailed port and hardware debugging.

```text
 ID  Name      AdminState  LinkState  ActiveState  Transceiver  TcvrID  Speed  ProfileID                             HwLogicalPortId  Drained  PeerSwitchDrained  PeerPortDrainedOrDown  Errors  Core Id  Virtual device Id  Cable Len meters  UserMetaData   IngressAclTable
---------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------
 1   eth1/1/1  Enabled     Up         --           Present      0       400G   PROFILE_400G_4_PAM4_RS544X2N_OPTICAL  28               No       --                 --                     --      --       --                 --                Restricted     AccessPolicyBlockTable
 3   eth1/2/1  Enabled     Up         --           Present      1       400G   PROFILE_400G_4_PAM4_RS544X2N_OPTICAL  30               No       --                 --                     --      --       --                 --                --             --
 5   eth1/3/1  Enabled     Up         --           Present      2       200G   PROFILE_200G_4_PAM4_RS544X2N_OPTICAL  32               No       --                 --                     --      --       --                 --                Unconstrained  --
```

### fboss2 show port queue

Show Port queue information

```text
Usage: fboss2 show port queue [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
```

Displays the egress queue configuration of each port: per queue, its ID, traffic class name, scheduling mode, weight, reserved bytes and dynamic threshold scaling factor. Weighted round robin queues report a weight while strict priority queues leave it blank. With --detail, four more columns show each queue's active queue management (AQM): the congestion behavior (ECN or EARLY_DROP) and its linear detection thresholds (minimum length, maximum length, probability), one row per AQM entry, or 'none' when no AQM is configured. Use it to verify QoS queue, scheduler and ECN/WRED configuration on the ports.

```text
eth1/2/1
==========
 ID  Name    Mode                  Weight  ReservedBytes  ScalingFactor
-------------------------------------------------------------------------------
 0   ncnf    STRICT_PRIORITY               0              TWO
 1   bronze  STRICT_PRIORITY               0              TWO
 2   silver  STRICT_PRIORITY               0              TWO
 3   gold    STRICT_PRIORITY               0              TWO
 4           WEIGHTED_ROUND_ROBIN  1       0              TWO
 5           WEIGHTED_ROUND_ROBIN  1       0              TWO
 6   icp     STRICT_PRIORITY               0              TWO
 7   nc      STRICT_PRIORITY               0              TWO

eth1/1/1
==========
 ID  Name    Mode                  Weight  ReservedBytes  ScalingFactor
-------------------------------------------------------------------------------
 0   ncnf    STRICT_PRIORITY               0              TWO
 1   bronze  STRICT_PRIORITY               0              TWO
 2   silver  STRICT_PRIORITY               0              TWO
 3   gold    STRICT_PRIORITY               0              TWO
 4           WEIGHTED_ROUND_ROBIN  1       0              TWO
 5           WEIGHTED_ROUND_ROBIN  1       0              TWO
 6   icp     STRICT_PRIORITY               0              TWO
 7   nc      STRICT_PRIORITY               0              TWO
```

### fboss2 show transceiver

Show Transceiver information

```text
Usage: fboss2 show transceiver [OPTIONS] [ports...] [SUBCOMMAND]

Positionals:
  ports TEXT ...              Port(s)

Options:
  -h,--help                   Print this help message and exit
```

Displays each interface's transceiver: presence and status, config-validation result, vendor/serial/part number, firmware versions, and live optics readings (temperature, voltage, current, Tx/Rx power, SNR). Use it to check optic health and inventory.

```text
 Interface  Status  Transceiver  CfgValidated  Reason  Vendor           Serial         Part Number       FW App Version  FW DSP Version  Temperature (C)  Voltage (V)  Current (mA)             Tx Power (dBm)       Rx Power (dBm)       Rx SNR
-----------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------
 eth1/11/1  Up      DR4_400G     --            --      Arista Networks  MOCKSERIAL001  FB-P800G-2XDR4-1  3.7.0           0.0             62.09            3.28         80.20,80.20,64.98,74.53  1.25,1.14,1.07,1.15  1.25,0.78,1.43,1.41  22.70,22.63,22.39,22.43
 eth1/11/5  Up      DR4_400G     --            --      Arista Networks  MOCKSERIAL001  FB-P800G-2XDR4-1  3.7.0           0.0             62.09            3.28
```

### fboss2 show transceiver loopback

Show transceiver loopback capability and state

```text
Usage: fboss2 show transceiver loopback [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
```

Displays a transceiver's loopback capability and current state for the four CMIS loopbacks: system (host side) input/output and line (media side) input/output. Use it to check optic loopback support and whether loopback is enabled.

```text
Port: eth1/1/1
Transceiver ID: 0

Capability:
  system input (host input):        supported
  system output (host output):      supported
  line input (media input):         supported
  line output (media output):       supported

State:
  system input (host input):        0x00  disabled
  system output (host output):      0x00  disabled
  line input (media input):         0x00  disabled
  line output (media output):       0x00  disabled
```

## BGP

### fboss2 show bgp changelist

Show BGP changelist

```text
Usage: fboss2 show bgp changelist [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
  --vrf TEXT                  VRF ID to read. Without it, the command reads the default VRF (0)
```

Displays the prefixes currently queued for re-advertisement - the entries BGP has recomputed but not yet pushed out to its peers - rendered in the same summary form as 'show bgp table'. This is a snapshot of work in flight, not a history: an entry appears when its best path changes and disappears once the update has been sent, so on a converged switch the command prints only the marker and acronym legend with nothing under it, and that empty result is the healthy one. Entries that persist across repeated runs are the signal worth chasing - they mean the switch is recomputing a prefix it cannot drain, or a peer is not draining its update queue. Pair with 'show bgp neighbors &lt;peer&gt;' to see whether a particular session's send queue is backing up. Takes no arguments and covers both address families.

```text
Markers: * - One of the best entries, @ - Best entry, % - Pending selection, ! - Inactive path
Acronyms: ASP - AS Path, LP - Local Preference, LBW - Link Bandwidth, LM - Last Modified

> 0.0.0.0/0, Selected 2/3 paths (3 active, 0 inactive)
*@  from 192.0.2.11 (fsw001.p001.f01.abc1) via 192.0.2.11 | LBW: None | Origin: IGP | LP: (NA)/100 | ASP: 64712_65017_64961_65108 | LM: 94d 6h 43m 40s | NH Weight: 0 | MED: 0 | ID: 0 (rcvd) 4 (sent) | Weight: 0 | IgpCost: N/A
*   from 192.0.2.12 (fsw002.p001.f01.abc1) via 192.0.2.12 | LBW: None | Origin: IGP | LP: (NA)/100 | ASP: 64712_65017_64961_65108 | LM: 94d 6h 43m 40s | NH Weight: 0 | MED: 0 | ID: 0 (rcvd) 4 (sent) | Weight: 0 | IgpCost: N/A
    from 192.0.2.13 (fsw003.p001.f01.abc1) via 192.0.2.13 | LBW: None | Origin: IGP | LP: (NA)/20 | ASP: 64712_65017_64961_65108 | LM: 94d 6h 43m 40s | NH Weight: 0 | MED: 0 | ID: 0 (rcvd) 4 (sent) | Weight: 0 | IgpCost: N/A

> 2001:db8:1c00::/40, Selected 1/1 paths (1 active, 0 inactive)
*@  from 2001:db8:e11e:1062::4e (fsw001.p001.f01.abc1) via 2001:db8:e11e:1062::4e | LBW: None | Origin: IGP | LP: (NA)/100 | ASP: 64712_65017_64961_65108 | LM: 94d 6h 43m 40s | NH Weight: 0 | MED: 0 | ID: 0 (rcvd) 4 (sent) | Weight: 0 | IgpCost: N/A
```

### fboss2 show bgp config

Show BGP configuration

```text
Usage: fboss2 show bgp config [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
```

Displays the BGP configuration the daemon is actually running, as pretty-printed JSON. This is the daemon's own view rather than the file on disk, so it is the authoritative answer to 'what config is this switch running right now' after a reload or a config push. The document carries the daemon-wide settings, the named community and local-preference mnemonics that the rest of the CLI resolves against (which is why 'show bgp table' can print names instead of raw asn:value pairs), the peer groups and their policies, and the policy statements themselves. Output is large on a production switch; page it or pipe it through a JSON filter rather than reading it end to end. The command is reached as 'show bgp config' in both builds, with 'show config running bgp' as an equivalent alias. Internally, 'show bgp config raw' gives the config-file rendering instead; the raw variant is not registered in the open-source build. The two builds also differ in what they render: the internal build returns the structured BgpConfig document illustrated below, while the open-source build returns the daemon's raw running-config JSON, whose top-level keys differ. Treat the example here as the internal rendering.

```text
{
  "bgp_setting_config": {
    "enable_egress_queue_backpressure": true,
    "features": [
      "sample_feature_a",
      "sample_feature_b"
    ]
  },
  "communities": [
    {
      "communities": [
        "65108:814"
      ],
      "description": "Global public aggregates",
      "name": "AS65108.AGGREGATE.GLOBAL"
    },
    {
      "communities": [
        "65108:337"
      ],
      "description": "Default routes",
      "name": "AS65108.DEFAULT"
    }
  ],
  "localprefs": [
    {
      "localpref": 100,
      "name": "SAMPLE_LOCALPREF_100"
    },
    {
      "localpref": 20,
      "name": "SAMPLE_LOCALPREF_20"
    }
  ],
  "peer_groups": [
    {
      "egress_policy_name": "SAMPLE_UPLINK_OUT",
      "ingress_policy_name": "SAMPLE_UPLINK_IN",
      "name": "SAMPLE_UPLINK_GROUP",
      "remote_as_4_byte": 65221
    }
  ],
  "policies": {
    "bgp_policy_statements": [
      {
        "name": "SAMPLE_UPLINK_IN",
        "policy_entries": [
          {
            "name": "SAMPLE_ACCEPT_TERM",
            "term_miss_action": "NEXT_TERM"
          }
        ],
        "policy_version": "1"
      }
    ]
  }
}
```

### fboss2 show bgp fib-nexthops

Show unique nexthop sets in submitted BGP FIB-out state

```text
Usage: fboss2 show bgp fib-nexthops [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
  --vrf TEXT                  VRF ID to read. Without it, the command reads the default VRF (0)
```

Displays each unique complete nexthop set in submitted BGP FIB-out state and the number of FIB-out routes that reference that set.

```text
Unique FIB-out nexthop sets: 3
Nexthop Set | Route References: 128
    192.0.2.1 | Weight: 1 | Role: PRIMARY
    192.0.2.2 | Weight: 1 | Role: PRIMARY
Nexthop Set | Route References: 64
    fe80::1 | Weight: 0 | Role: BACKUP | Interface: eth1/1
Nexthop Set | Route References: 8
    (empty)
```

### fboss2 show bgp health

Show BGP health report

```text
Usage: fboss2 show bgp health [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
```

Runs the BGP++ daemon's built-in health checks and prints the result grouped by subsystem: global system (thrift reachability, RSS memory, CPU, planned exit), task/thread heartbeats, convergence, session manager, peer manager, RIB, netlink wrapper, nexthop tracker, FIB agent and thrift endpoint. The header gives the overall verdict and the PASS/WARN/FAIL/SKIP tally, followed by a legend and one table per subsystem showing each check's status, identifier and a detail string carrying the observed value and, where the check has one, the threshold it was compared against. SKIP means the check is not applicable on this switch or is not yet implemented, so a skipped check is not a failure. Modules with no checks are omitted entirely. Use this as a single-shot triage of daemon health before digging into individual sessions or the RIB.

```text

BGP++ Health Report
===================
Overall: WARN
Checks: 9 total | 7 PASS | 1 WARN | 0 FAIL | 1 SKIP

Legend:
  PASS = Check ran, value within healthy range
  WARN = Check ran, value degraded but not critical
  FAIL = Check is in unhealthy state (bad value or could not execute)
  SKIP = Check not applicable or deferred

--- Global: System (PASS) ---
 Status  Check                           Details
---------------------------------------------------------------------------
 [PASS]  GLOBAL_SYSTEM_THRIFT_REACHABLE  daemon alive, uptime = 39702s
 [PASS]  GLOBAL_SYSTEM_RSS_MEMORY        rss = 444MB / 5120MB (8.7%)
 [PASS]  GLOBAL_SYSTEM_CPU_USAGE         cpu = 2%

--- Session Manager (PASS) ---
 Status     Check                      Details
--------------------------------------------------------------------------------------------------------
 [PASS]     SESSION_PORT_179           Port 179 is listening
 [PASS]     SESSION_ESTABLISHED        runningSessions = 18
 [PASS]     SESSION_FLAPS              sessionFlaps(10min) = 0 (threshold = 9, 50% of 18 sessions)
 [SKIPPED]  SESSION_HOLD_TIMER_EXPIRY  Per-peer hold timer check deferred (needs session iteration)

--- Peer Manager (WARN) ---
 Status  Check              Details
---------------------------------------------------------------------------------
 [PASS]  PEER_ZERO_ROUTES   peersWithNoRouteExchange = 0
 [WARN]  PEER_POLICY_CACHE  hit=18422 miss=9107 rate=0.67 (threshold = 0.90)
```

### fboss2 show bgp holdtimers

Show BGP peer hold timer information

```text
Usage: fboss2 show bgp holdtimers [OPTIONS] [ipAddrs...]

Positionals:
  ipAddrs TEXT ...            IPv4 or IPv6 addr(s)

Options:
  -h,--help                   Print this help message and exit
```

Displays how much of each established session's hold timer is left before the peer would be declared down, in milliseconds. The daemon resets a peer's hold timer every time it receives a keepalive or update from that peer, so on a healthy session the remaining time cycles between the full negotiated hold time and roughly two thirds of it; a value that keeps drifting toward zero for one peer means keepalives from that peer are not arriving. Only sessions with a running hold timer are listed - peers that are not established have no timer and are omitted, which is why this list is usually shorter than 'show bgp summary'. With no argument every peer is shown; pass one or more peer addresses to scope the output. Prints 'No hold timer information available' when no session has a running timer.

```text
 Peer Address            Hold Time Remaining (ms)
-----------------------------------------------------
 192.0.2.11              22809
 192.0.2.12              29548
 2001:db8:e11e:1062::4e  24676
 2001:db8:e11e:1162::4e  22513
```

### fboss2 show bgp initialization-events

Show BGP initialization events

```text
Usage: fboss2 show bgp initialization-events [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
```

Displays the BGP++ daemon's startup timeline: every initialization milestone in enum order, whether it completed, and how long after process start it happened. The header line says whether initialization converged, which is true once the INITIALIZED milestone is reached. An event shows 'Complete' when the daemon recorded a timestamp for it, 'Skipped' when the daemon took a path that bypasses it (for example EOR_TIMER_EXPIRED on a switch that received all end-of-RIB markers naturally, or FSDB_SUBSCRIBED where nexthop tracking is not in use), and 'Pending' when initialization is still in flight and has not reached that milestone yet. Skipped milestones have no timestamp and render '-'. Use this to answer how long a start took and which phase dominated it - the gaps between consecutive timestamps are the per-phase costs. This is the timeline of whatever initialization the daemon last performed; it is not specific to a cold start.

```text
BGP Initialization Converged: Yes

 Event              Status    Time From Start
--------------------------------------------------
 INITIALIZING       Complete  1ms
 AGENT_CONFIGURED   Complete  2ms
 FSDB_SUBSCRIBED    Skipped   -
 PEER_INFO_LOADED   Complete  400ms
 ALL_EOR_RECEIVED   Complete  1s 571ms
 EOR_TIMER_EXPIRED  Skipped   -
 RIB_COMPUTED       Complete  1s 766ms
 FIB_SYNCED         Complete  1s 908ms
 EOR_SENT           Complete  1s 910ms
 INITIALIZED        Complete  2s 127ms
```

### fboss2 show bgp neighbors

Show BGP neighbor information.

```text
Usage: fboss2 show bgp neighbors [OPTIONS] [ipAddrs...] [SUBCOMMAND]

Positionals:
  ipAddrs TEXT ...            IPv4 or IPv6 addr(s)

Options:
  -h,--help                   Print this help message and exit
  --decode-gar-lbw-ext-comm TEXT
                              Show decoded GAR link bandwidth ext community
```

Displays the full per-session detail for BGP neighbors: the remote address and AS, confederation status, peer description, negotiated hold and keepalive timers, session state (with uptime when established, or flap count and last reset reason when not), UCMP link-bandwidth advertise/receive settings, the negotiated capability set (multiprotocol AFIs, route refresh, graceful restart, add-path), and the local/remote TCP endpoint and connection mode. Established sessions additionally render a prefix-telemetry table (current, announced and withdrawn prefixes per direction) and, when non-zero, socket and AdjRib message counters plus the EOR timestamps. With no argument every neighbor is shown, each under a 'neighbor N of M' separator; pass a peer address to scope to one neighbor, and optionally a second address to select a specific session by its BGP session ID. Use this after 'show bgp summary' points at a peer worth investigating.

```text
------------------------------------------------------------------
neighbor 1 of 2
BGP neighbor is 2001:db8:e11e:1062::4e, remote AS 65221, Confed Peer: not configured
  Description: fsw001.p001.f01.abc1
  BGP version 4, remote router ID 192.0.2.11
  Hold time is 120s, KeepAlive interval is 40s
  BGP state is ESTABLISHED, up for 11h 0m 54s
  UCMP Link Bandwidth:
    Advertise: BEST_PATH
    Receive  : DISABLE
  Neighbor Capabilities:
    Multiprotocol IPv6 Unicast: negotiated
    Route Refresh: advertised
    Graceful Restart: received, peer restart-time is 120s
    Graceful Restart: sent, local restart-time is 120s
    Add Path: DISABLED

 Prefix Telemetry    Sent  Rcvd  Accepted
-----------------------------------------------
 Current prefixes    108   1343  1343
 Announcements IPv4  0     0     -
 Announcements IPv6  118   1355  -
 Withdrawals         10    12    -

Local AS is 65108, local router ID 192.0.2.1
Local TCP address is 2001:db8:e111:f162:27::, local port is 0
Remote TCP address is 2001:db8:e11e:1062::4e, remote port is 179
TCP connection-mode is PASSIVE_ONLY
EOR Sent at 2026-09-03 17:16:20.0 UTC
EOR Received at 2026-09-03 17:16:22.0 UTC
------------------------------------------------------------------

------------------------------------------------------------------
neighbor 2 of 2
BGP neighbor is 2001:db8:1ff:c100::/56, remote AS 65108, Confed Peer: not configured
  Description:
  BGP version 4, remote router ID 0.0.0.0
  Hold time is 120s, KeepAlive interval is 40s
  BGP state is IDLE
  UCMP Link Bandwidth:
    Advertise: BEST_PATH
    Receive  : DISABLE
  Neighbor Capabilities:
    Route Refresh: advertised
    Graceful Restart: not received
    Graceful Restart: sent, local restart-time is 120s
    Add Path: DISABLED

Local AS is 65108, local router ID 192.0.2.1
Local TCP address is 2001:db8:e111:f162:27::, local port is 0
Remote TCP address is 2001:db8:1ff:c100::/56, remote port is 179
TCP connection-mode is PASSIVE_ONLY
------------------------------------------------------------------
```

### fboss2 show bgp neighbors advertised post-policy

After policy

```text
Usage: fboss2 show bgp neighbors advertised post-policy [OPTIONS] [ipAddrs...]

Positionals:
  ipAddrs TEXT ...            IPv4 or IPv6 addr(s)

Options:
  -h,--help                   Print this help message and exit
```

Displays the routes this switch actually sends to a peer, after the egress policy has run, with a Policy line on each naming the policy and term that accepted it and any attributes that term rewrote. Diffing this against 'show bgp neighbors &lt;peer&gt; advertised pre-policy' is how you see what the egress policy changed - a next hop or local preference that differs between the two views was set by the named term. Anything present pre-policy but absent here was dropped, and 'advertised rejected' names the term that dropped it. The peer address is required.

```text
---
Network: 198.51.100.0/24
Nexthop: 192.0.2.12
Router/OriginatorId:   --
ClusterList: []
Communities: (NA)/64873:521, (NA)/65108:814
ExtCommunities:
AsPath: (64650)
LocalPref: (NA)/100
Origin: IGP
MED: 0
LastModified: Not set
Policy: Accepted/Modified by SAMPLE_UPLINK_OUT term SAMPLE_ACCEPT_TERM
---
Network: 203.0.113.0/24
Nexthop: 192.0.2.12
Router/OriginatorId:   --
ClusterList: []
Communities: (NA)/64873:521, (NA)/65108:814
ExtCommunities:
AsPath: (64650)
LocalPref: (NA)/100
Origin: IGP
MED: 0
LastModified: Not set
Policy: Accepted/Modified by SAMPLE_UPLINK_OUT term SAMPLE_ACCEPT_TERM
```

### fboss2 show bgp neighbors advertised pre-policy

Before policy

```text
Usage: fboss2 show bgp neighbors advertised pre-policy [OPTIONS] [ipAddrs...]

Positionals:
  ipAddrs TEXT ...            IPv4 or IPv6 addr(s)

Options:
  -h,--help                   Print this help message and exit
```

Displays the routes this switch has selected to send to a peer, before the egress policy runs. Each entry shows the prefix, the next hop advertised with it, the originator or router ID and cluster list, the community and extended-community sets, the AS path, local preference, origin and MED. These are candidates, not what the peer actually receives: compare against 'show bgp neighbors &lt;peer&gt; advertised post-policy' to see what the egress policy let through and how it rewrote the attributes, and against 'advertised rejected' for what it dropped. Advertised routes carry no last-modified time, so that field reads 'Not set'. The peer address is required.

```text
---
Network: 198.51.100.0/24
Nexthop: 192.0.2.12
Router/OriginatorId:   --
ClusterList: []
Communities: (NA)/64873:521, (NA)/65108:814
ExtCommunities:
AsPath: (64650)
LocalPref: (NA)/100
Origin: IGP
MED: 0
LastModified: Not set
---
Network: 203.0.113.0/24
Nexthop: 192.0.2.12
Router/OriginatorId:   --
ClusterList: []
Communities: (NA)/64873:521, (NA)/65108:814
ExtCommunities:
AsPath: (64650)
LocalPref: (NA)/100
Origin: IGP
MED: 0
LastModified: Not set
```

### fboss2 show bgp neighbors advertised rejected

Rejected routes

```text
Usage: fboss2 show bgp neighbors advertised rejected [OPTIONS] [ipAddrs...]

Positionals:
  ipAddrs TEXT ...            IPv4 or IPv6 addr(s)

Options:
  -h,--help                   Print this help message and exit
```

Displays the routes this switch chose not to send to a peer, each with the egress policy and term that denied it. This is the direct answer to 'why is my peer not seeing this prefix' when the prefix is present in 'show bgp table' and in 'advertised pre-policy' but missing from 'advertised post-policy'. Empty output means the egress policy dropped nothing for that peer, which is the normal state on a healthy session. The peer address is required.

```text
---
Network: 198.51.100.0/24
Nexthop: 192.0.2.12
Router/OriginatorId:   --
ClusterList: []
Communities: (NA)/64873:521, (NA)/65108:814
ExtCommunities:
AsPath: (64650)
LocalPref: (NA)/100
Origin: IGP
MED: 0
LastModified: Not set
Policy: Denied by SAMPLE_UPLINK_OUT term SAMPLE_DENY_LONG_PATH
---
Network: 203.0.113.0/24
Nexthop: 192.0.2.12
Router/OriginatorId:   --
ClusterList: []
Communities: (NA)/64873:521, (NA)/65108:814
ExtCommunities:
AsPath: (64650)
LocalPref: (NA)/100
Origin: IGP
MED: 0
LastModified: Not set
Policy: Denied by SAMPLE_UPLINK_OUT term SAMPLE_DENY_LONG_PATH
```

### fboss2 show bgp neighbors received post-policy

After policy

```text
Usage: fboss2 show bgp neighbors received post-policy [OPTIONS] [ipAddrs...]

Positionals:
  ipAddrs TEXT ...            IPv4 or IPv6 addr(s)

Options:
  -h,--help                   Print this help message and exit
```

Displays the routes from a peer that survived the ingress policy, with a Policy line on each naming the policy and term that accepted it and any attributes that term rewrote. These are the paths that go on to compete in best-path selection, so this is the view to trust when 'show bgp table' shows an attribute the peer did not send - the rewrite happened here. Prefixes present in 'received pre-policy' but absent from this view were dropped, and 'received rejected' names the term responsible. The peer address is required.

```text
---
Network: 0.0.0.0/0
Nexthop: 192.0.2.11
Router/OriginatorId:   --
ClusterList: []
Communities: (NA)/64873:521, (NA)/65108:337
ExtCommunities:
AsPath: (65221)
LocalPref: (NA)/100
Origin: IGP
MED: 0
LastModified: 2026-09-03 17:16:20.0 UTC
Policy: Accepted/Modified by SAMPLE_UPLINK_IN term SAMPLE_SET_LOCALPREF
---
Network: 203.0.113.7/32
Nexthop: 192.0.2.11
Router/OriginatorId:   --
ClusterList: []
Communities: (NA)/64873:521, (NA)/65108:814
ExtCommunities:
AsPath: (65221)
LocalPref: (NA)/90
Origin: IGP
MED: 0
LastModified: 2026-09-03 17:16:20.0 UTC
Policy: Accepted/Modified by SAMPLE_UPLINK_IN term SAMPLE_SET_LOCALPREF
```

### fboss2 show bgp neighbors received pre-policy

Before policy

```text
Usage: fboss2 show bgp neighbors received pre-policy [OPTIONS] [ipAddrs...]

Positionals:
  ipAddrs TEXT ...            IPv4 or IPv6 addr(s)

Options:
  -h,--help                   Print this help message and exit
```

Displays the routes a peer sent this switch exactly as they arrived, before the ingress policy runs. Each entry shows the prefix, next hop, originator or router ID and cluster list, communities, AS path, local preference, origin, MED and when the path was last modified. This is the on-the-wire view: compare it against 'show bgp neighbors &lt;peer&gt; received post-policy' to see what the ingress policy accepted and how it rewrote the attributes - a local preference that differs between the two views was set by policy, not by the peer. The peer address is required.

```text
---
Network: 0.0.0.0/0
Nexthop: 192.0.2.11
Router/OriginatorId:   --
ClusterList: []
Communities: (NA)/64873:521, (NA)/65108:337
ExtCommunities:
AsPath: (65221)
LocalPref: (NA)/100
Origin: IGP
MED: 0
LastModified: 2026-09-03 17:16:20.0 UTC
---
Network: 203.0.113.7/32
Nexthop: 192.0.2.11
Router/OriginatorId:   --
ClusterList: []
Communities: (NA)/64873:521, (NA)/65108:814
ExtCommunities:
AsPath: (65221)
LocalPref: (NA)/90
Origin: IGP
MED: 0
LastModified: 2026-09-03 17:16:20.0 UTC
```

### fboss2 show bgp neighbors received rejected

Rejected routes

```text
Usage: fboss2 show bgp neighbors received rejected [OPTIONS] [ipAddrs...]

Positionals:
  ipAddrs TEXT ...            IPv4 or IPv6 addr(s)

Options:
  -h,--help                   Print this help message and exit
```

Displays the routes from a peer that the ingress policy discarded, each with the policy and term that denied it. This is where to look when a peer insists it is advertising a prefix that never appears in 'show bgp table': if the prefix is in 'received pre-policy' and here, the switch dropped it deliberately and the named term says why. Empty output means the ingress policy dropped nothing from that peer, which is the normal state. The peer address is required.

```text
---
Network: 0.0.0.0/0
Nexthop: 192.0.2.11
Router/OriginatorId:   --
ClusterList: []
Communities: (NA)/64873:521, (NA)/65108:337
ExtCommunities:
AsPath: (65221)
LocalPref: (NA)/100
Origin: IGP
MED: 0
LastModified: 2026-09-03 17:16:20.0 UTC
Policy: Denied by SAMPLE_UPLINK_IN term SAMPLE_DENY_MARTIAN
---
Network: 203.0.113.7/32
Nexthop: 192.0.2.11
Router/OriginatorId:   --
ClusterList: []
Communities: (NA)/64873:521, (NA)/65108:814
ExtCommunities:
AsPath: (65221)
LocalPref: (NA)/90
Origin: IGP
MED: 0
LastModified: 2026-09-03 17:16:20.0 UTC
Policy: Denied by SAMPLE_UPLINK_IN term SAMPLE_DENY_MARTIAN
```

### fboss2 show bgp neighbors session-id

Show BGP neighbor information for specific session-id

```text
Usage: fboss2 show bgp neighbors session-id [OPTIONS] [peerID...]

Positionals:
  peerID TEXT ...             BGP remote peer ID (int)

Options:
  -h,--help                   Print this help message and exit
```

Displays the full per-session detail for one specific BGP session, selected by peer address and session ID rather than by peer address alone. It exists because a peer address is not always unique: when the same neighbor address has more than one session, 'show bgp neighbors &lt;peer&gt;' renders all of them one after another, and the session ID from that output is what narrows the view to the one you care about. The rendered fields are identical to 'show bgp neighbors' - state and uptime, negotiated timers and capabilities, prefix telemetry, TCP endpoints and counters - so only the selection differs. Both the peer address and the session ID are required; without a session ID the command prints its usage line and returns nothing.

```text
BGP neighbor is 2001:db8:e11e:1062::4e, remote AS 65221, Confed Peer: not configured
  Description: fsw001.p001.f01.abc1
  BGP version 4, remote router ID 192.0.2.11
  Hold time is 120s, KeepAlive interval is 40s
  BGP state is ESTABLISHED, up for 11h 0m 54s
  UCMP Link Bandwidth:
    Advertise: BEST_PATH
    Receive  : DISABLE
  Neighbor Capabilities:
    Multiprotocol IPv6 Unicast: negotiated
    Route Refresh: advertised
    Graceful Restart: received, peer restart-time is 120s
    Graceful Restart: sent, local restart-time is 120s
    Add Path: DISABLED

 Prefix Telemetry    Sent  Rcvd  Accepted
-----------------------------------------------
 Current prefixes    108   1343  1343
 Announcements IPv4  0     0     -
 Announcements IPv6  118   1355  -
 Withdrawals         10    12    -

Local AS is 65108, local router ID 192.0.2.1
Local TCP address is 2001:db8:e111:f162:27::, local port is 0
Remote TCP address is 2001:db8:e11e:1062::4e, remote port is 179
TCP connection-mode is PASSIVE_ONLY
EOR Sent at 2026-09-03 17:16:20.0 UTC
EOR Received at 2026-09-03 17:16:22.0 UTC
```

### fboss2 show bgp neighbors-by-name

Show BGP neighbor information by name regex match

```text
Usage: fboss2 show bgp neighbors-by-name [OPTIONS] [ipAddrs...] [SUBCOMMAND]

Positionals:
  ipAddrs TEXT ...            IPv4 or IPv6 addr(s)

Options:
  -h,--help                   Print this help message and exit
```

Displays the same full per-session detail as 'show bgp neighbors', but selects the sessions by peer description rather than by peer address. The argument is a regular expression, matched as a substring against each session's description - the peer hostname the switch was configured with - so 'fsw' selects every uplink and 'fsw001.p001.f01.abc1' selects exactly one. This is the command to reach for when you know which box you care about but not which address the session runs over, which is the usual case on a switch peering over IPv6 link-local or over several parallel sessions to the same neighbor. Sessions whose description is empty, notably configured listen ranges that nobody has connected on, are excluded by any pattern that requires at least one character - matching is a partial match, so a pattern that can match the empty string (such as '.*') does select them. An unmatched pattern prints 'No neighbors matched the given pattern.' rather than empty output, so an empty result is distinguishable from a broken query. The pattern is required; an invalid regex is reported on stderr and yields no rows.

```text
BGP neighbor is 2001:db8:e11e:1062::4e, remote AS 65221, Confed Peer: not configured
  Description: fsw001.p001.f01.abc1
  BGP version 4, remote router ID 192.0.2.11
  Hold time is 120s, KeepAlive interval is 40s
  BGP state is ESTABLISHED, up for 11h 0m 54s
  UCMP Link Bandwidth:
    Advertise: BEST_PATH
    Receive  : DISABLE
  Neighbor Capabilities:
    Multiprotocol IPv6 Unicast: negotiated
    Route Refresh: advertised
    Graceful Restart: received, peer restart-time is 120s
    Graceful Restart: sent, local restart-time is 120s
    Add Path: DISABLED

 Prefix Telemetry    Sent  Rcvd  Accepted
-----------------------------------------------
 Current prefixes    108   1343  1343
 Announcements IPv4  0     0     -
 Announcements IPv6  118   1355  -
 Withdrawals         10    12    -

Local AS is 65108, local router ID 192.0.2.1
Local TCP address is 2001:db8:e111:f162:27::, local port is 0
Remote TCP address is 2001:db8:e11e:1062::4e, remote port is 179
TCP connection-mode is PASSIVE_ONLY
EOR Sent at 2026-09-03 17:16:20.0 UTC
EOR Received at 2026-09-03 17:16:22.0 UTC
```

### fboss2 show bgp neighbors-by-name advertised rejected

Rejected routes grouped by prefix

```text
Usage: fboss2 show bgp neighbors-by-name advertised rejected [OPTIONS] [ipAddrs...] [SUBCOMMAND]

Positionals:
  ipAddrs TEXT ...            IPv4 or IPv6 addr(s)

Options:
  -h,--help                   Print this help message and exit
```

Displays the prefixes the egress policy refused to advertise, aggregated across every neighbor whose description matches the name pattern, rather than one peer at a time. Output is grouped by prefix and rejection reason - the policy term that denied it, or 'Unknown' when the switch did not record one - and each group lists the peers it applies to as 'address (description)'. That grouping is the point of the command: a term rejecting a prefix on one uplink but not its pair is a config asymmetry, and it shows here as a group with fewer peers than the pattern matched. An optional list of prefixes after the subcommand narrows the result to those prefixes. Empty output prints 'No rejected prefixes found.', which on a healthy switch is the expected result. The name pattern is required and is matched the same way 'show bgp neighbors-by-name' matches it. See 'show bgp neighbors &lt;peer&gt; advertised rejected' for the per-path detail behind any one of these rows.

```text
3 rejected prefix/policy group(s)

Prefix: 10.0.0.0/8
  Rejected reason: Denied by SAMPLE_UPLINK_OUT term DENY_RFC1918
  Neighbor(s) (2):
    192.0.2.11 (fsw001.p001.f01.abc1)
    192.0.2.12 (fsw002.p001.f01.abc1)

Prefix: 2001:db8:1c00::/40
  Rejected reason: Denied by CRF
  Neighbor(s) (1):
    192.0.2.11 (fsw001.p001.f01.abc1)

Prefix: 203.0.113.0/24
  Rejected reason: Denied by CRF
  Neighbor(s) (2):
    192.0.2.11 (fsw001.p001.f01.abc1)
    192.0.2.12 (fsw002.p001.f01.abc1)
```

### fboss2 show bgp neighbors-by-name advertised rejected crf

Show only CRF-rejected routes

```text
Usage: fboss2 show bgp neighbors-by-name advertised rejected crf [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
```

Narrows 'show bgp neighbors-by-name &lt;pattern&gt; advertised rejected' to the prefixes withheld by Cluster Route Filtering, dropping every rejection attributable to a named policy term. CRF withholds a prefix from a peer because advertising it would violate the cluster's route-scoping rules, not because a configured term matched, so these rejections are the ones an operator did not write and would not find by reading the policy. Everything else - the grouping by prefix and reason, the peer list per group, the optional prefix filter (which is the parent command's argument, so it is typed before 'crf'), the required name pattern, and 'No rejected prefixes found.' on an empty result - behaves exactly as it does without 'crf'. Run the parent command first: if a prefix is missing from both, nothing rejected it and the absence is elsewhere.

```text
2 rejected prefix/policy group(s)

Prefix: 2001:db8:1c00::/40
  Rejected reason: Denied by CRF
  Neighbor(s) (1):
    192.0.2.11 (fsw001.p001.f01.abc1)

Prefix: 203.0.113.0/24
  Rejected reason: Denied by CRF
  Neighbor(s) (2):
    192.0.2.11 (fsw001.p001.f01.abc1)
    192.0.2.12 (fsw002.p001.f01.abc1)
```

### fboss2 show bgp neighbors-by-name received rejected

Rejected routes grouped by prefix

```text
Usage: fboss2 show bgp neighbors-by-name received rejected [OPTIONS] [ipAddrs...] [SUBCOMMAND]

Positionals:
  ipAddrs TEXT ...            IPv4 or IPv6 addr(s)

Options:
  -h,--help                   Print this help message and exit
```

Displays the prefixes the ingress policy discarded, aggregated across every neighbor whose description matches the name pattern, rather than one peer at a time. Output is grouped by prefix and rejection reason - the policy term that denied it, or 'Unknown' when the switch did not record one - and each group lists the peers it applies to as 'address (description)'. This is the fleet-wide version of the 'a peer swears it is advertising this prefix but it never reaches the RIB' question: if the prefix appears here for every matched peer the drop is policy-wide, and if it appears for only some of them the drop is peer-specific. An optional list of prefixes after the subcommand narrows the result to those prefixes. Empty output prints 'No rejected prefixes found.'. The name pattern is required. See 'show bgp neighbors &lt;peer&gt; received rejected' for the per-path detail behind any one of these rows.

```text
3 rejected prefix/policy group(s)

Prefix: 10.0.0.0/8
  Rejected reason: Denied by SAMPLE_UPLINK_IN term DENY_RFC1918
  Neighbor(s) (2):
    192.0.2.11 (fsw001.p001.f01.abc1)
    192.0.2.12 (fsw002.p001.f01.abc1)

Prefix: 2001:db8:1c00::/40
  Rejected reason: Denied by CRF
  Neighbor(s) (1):
    192.0.2.11 (fsw001.p001.f01.abc1)

Prefix: 203.0.113.0/24
  Rejected reason: Denied by CRF
  Neighbor(s) (2):
    192.0.2.11 (fsw001.p001.f01.abc1)
    192.0.2.12 (fsw002.p001.f01.abc1)
```

### fboss2 show bgp neighbors-by-name received rejected crf

Show only CRF-rejected routes

```text
Usage: fboss2 show bgp neighbors-by-name received rejected crf [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
```

Narrows 'show bgp neighbors-by-name &lt;pattern&gt; received rejected' to the prefixes dropped by Cluster Route Filtering, excluding every rejection attributable to a named policy term. CRF drops a received prefix because accepting it would violate the cluster's route-scoping rules rather than because a configured term matched, so these are the drops that are invisible in the policy config. Everything else - the grouping by prefix and reason, the peer list per group, the optional prefix filter (which is the parent command's argument, so it is typed before 'crf'), the required name pattern, and 'No rejected prefixes found.' on an empty result - behaves exactly as it does without 'crf'.

```text
2 rejected prefix/policy group(s)

Prefix: 2001:db8:1c00::/40
  Rejected reason: Denied by CRF
  Neighbor(s) (1):
    192.0.2.11 (fsw001.p001.f01.abc1)

Prefix: 203.0.113.0/24
  Rejected reason: Denied by CRF
  Neighbor(s) (2):
    192.0.2.11 (fsw001.p001.f01.abc1)
    192.0.2.12 (fsw002.p001.f01.abc1)
```

### fboss2 show bgp nexthopinfo

Show nexthop information for a given IP

```text
Usage: fboss2 show bgp nexthopinfo [OPTIONS] [ipAddrs...]

Positionals:
  ipAddrs TEXT ...            IPv4 or IPv6 addr(s)

Options:
  -h,--help                   Print this help message and exit
```

Displays the next hops tracked by the BGP RIB. Reachable is the status reported by the resolver. Resolved for selection also requires an IGP cost unless the platform allows selection without one. With no argument it lists every tracked next hop with its reachability, IGP cost, selection state, and number of dependent BGP paths. Pass one or more addresses for a per-next-hop view that adds whether the next hop is directly connected and how long ago its reachability and IGP cost last changed; an address that is not tracked is reported by name rather than silently skipped. A next hop that is reachable but not resolved for selection is the case to look for when a path is present in 'show bgp table' yet never becomes best. If the RIB is tracking no next hops, the command prints 'No nexthop cache entries found', which is a normal state rather than an error.

```text
 Nexthop     Reachable  IGP Cost  Resolved For Selection  Dependent Routes
---------------------------------------------------------------------------------
 192.0.2.11  Yes        10        Yes                     171
 192.0.2.12  Yes        N/A       No                      171
 192.0.2.13  No         N/A       No                      0
```

### fboss2 show bgp originated-routes

Show BGP originated routes

```text
Usage: fboss2 show bgp originated-routes [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
  --vrf TEXT                  VRF ID to read. Without it, the command reads the default VRF (0)
```

Displays the prefixes this switch originates into BGP itself, rather than ones it learned from a peer: the prefix, the communities attached to it (one per line, resolved to their configured names where the switch knows them), how many supporting routes currently back it, the minimum number of supporting routes configured before it may be advertised, and whether advertising it requires the next hop to resolve - rendered as 0 or 1, or N/A when the switch does not report the flag at all. A supporting-route count of 0 against a minimum of 0 means the prefix is originated unconditionally, which is how a switch loopback is usually configured. When a minimum is configured and the supporting count falls below it, the prefix is withdrawn, so these two columns together explain why an expected origination is missing from 'show bgp table'. This lists intent, not outcome: check the prefix in 'show bgp table' to confirm it is actually in the RIB.

```text
 Prefix                       Communities     Supporting Route Cnt  Minimum supporting route  Require Nexthop Resolution
-------------------------------------------------------------------------------------------------------------------------------
 192.0.2.1/32                 (NA)/64873:521  0                     0                         0
                              (NA)/65221:291
 2001:db8:e111:f162:27::/128  (NA)/64873:521  0                     0                         0
                              (NA)/65221:291
 2001:db8:111c:6227::/64      (NA)/64873:521  12                    8                         1
                              (NA)/65108:725
```

### fboss2 show bgp policy

Show BGP policy by name

```text
Usage: fboss2 show bgp policy [OPTIONS] [msg...]

Positionals:
  msg TEXT ...                Message

Options:
  -h,--help                   Print this help message and exit
```

Shows the source of the BGP policy loaded by bgpd, followed by its content as JSON. Without a name, displays the complete policy document: community and local-preference definitions and all policy statements. With a name, displays that one statement from the same source. The source is BGP policy for a separate --policy artifact, or BGP config for policies embedded in the config. An unreadable active artifact never falls back to policies in the BGP config. An unknown name prints "Policy '&lt;name&gt;' not found" on stderr and no policy content. This is the BGP ingress/egress policy, not the separately pushed rib-policy.

```text
Policy source: BGP policy
{
  "communities": [
    {
      "communities": [
        "65108:337"
      ],
      "description": "",
      "name": "SAMPLE_COMMUNITY"
    }
  ],
  "localprefs": [
    {
      "description": "",
      "localpref": 100,
      "name": "SAMPLE_LOCALPREF"
    }
  ],
  "policies": {
    "as_paths": [],
    "aspath_lists": [],
    "bgp_policy_statements": [
      {
        "description": "Egress policy applied to FSW uplinks",
        "name": "SAMPLE_UPLINK_OUT",
        "policy_entries": [
          {
            "description": "Accept locally originated prefixes tagged with a sample community",
            "match_logic_type": "AND",
            "name": "SAMPLE_ACCEPT_TERM",
            "policy_action_entries": [
              {
                "set_local_pref": {
                  "boolean_operator": "OR",
                  "description": "",
                  "local_pref": 100,
                  "name": "LP_SAMPLE"
                },
                "type": "SET_LOCAL_PREF"
              },
              {
                "type": "PERMIT"
              }
            ],
            "policy_matches": [
              {
                "description": "",
                "match_entries": [
                  {
                    "community_list": {
                      "community_list_name": "CL_SAMPLE"
                    },
                    "match_logic_type": "EQUAL",
                    "type": "COMMUNITY_LIST"
                  }
                ],
                "match_logic_type": "AND",
                "name": "MATCH_SAMPLE_PREFIXES"
              }
            ],
            "sequence_number": 990,
            "term_miss_action": "NEXT_TERM"
          }
        ],
        "policy_version": "1",
        "result": "DENY"
      }
    ],
    "communities": [],
    "community_lists": [],
    "prefix_lists": []
  }
}
```

### fboss2 show bgp profiler

Show BGP profiler stats

```text
Usage: fboss2 show bgp profiler [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
```

Displays per-function latency statistics collected by the BGP coroutine profiler: for each profiled function, how many times it ran and the p50, p90, p99, maximum and cumulative wall time in milliseconds. Read the columns together rather than one at a time - a high total against a small p99 is a function called often and cheaply, whereas a p99 far above the p50 is a function that is usually fast but occasionally stalls, which is the shape that causes convergence hiccups. The profiler is off unless it was turned on, so an unprofiled switch prints a message saying so along with how to enable it: 'start bgp profiler' at runtime, or '--bgp_coro_profiler_enabled=true' at startup. The same message appears when the profiler is on but nothing profiled has run yet, so seeing it does not by itself mean the flag failed to take. Counters accumulate from the moment profiling starts; use 'clear bgp profiler' to reset them before timing a specific event. Takes no arguments.

```text
Function                                                Count    P50(ms)    P90(ms)    P99(ms)    Max(ms)  Total(ms)
--------------------------------------------------------------------------------------------------------------
BgpRib::processUpdate                                  148302          0          1          2         14      62418
BgpPeer::sendUpdateBatch                                 9471          1          3         47        214      38820
BgpRib::recomputeBestPaths                                 62        118        143        166        171       7394
```

### fboss2 show bgp shadowrib

Show BGP shadow RIB

```text
Usage: fboss2 show bgp shadowrib [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
  --vrf TEXT                  VRF ID to read. Without it, the command reads the default VRF (0)
```

Displays the shadow RIB - the daemon's own record of the routes it has handed to the FIB - using the same prefix/path listing and markers as 'show bgp table'. Because it is written as routes are programmed rather than as they are selected, comparing it against 'show bgp table' is the way to spot drift between what BGP chose and what actually reached the forwarding plane: a prefix present in one and missing from the other, or a different best path between the two, points at a programming failure rather than a policy or selection problem. The shadow RIB is also what the daemon reconciles against on restart. Path counts here reflect what was programmed, so a prefix that shows several ECMP members in 'show bgp table' can legitimately show fewer selected paths in this view. Entry counts for both tables are in 'show bgp stats entries'.

```text
Markers: * - One of the best entries, @ - Best entry, % - Pending selection, ! - Inactive path
Acronyms: ASP - AS Path, LP - Local Preference, LBW - Link Bandwidth, LM - Last Modified

> 0.0.0.0/0, Selected 2/3 paths (3 active, 0 inactive)
*@  from 192.0.2.11 (fsw001.p001.f01.abc1) via 192.0.2.11 | LBW: None | Origin: IGP | LP: (NA)/100 | ASP: 64712_65017_64961_65108 | LM: 94d 6h 43m 40s | NH Weight: 0 | MED: 0 | ID: 0 (rcvd) 4 (sent) | Weight: 0 | IgpCost: N/A
*   from 192.0.2.12 (fsw002.p001.f01.abc1) via 192.0.2.12 | LBW: None | Origin: IGP | LP: (NA)/100 | ASP: 64712_65017_64961_65108 | LM: 94d 6h 43m 40s | NH Weight: 0 | MED: 0 | ID: 0 (rcvd) 4 (sent) | Weight: 0 | IgpCost: N/A
    from 192.0.2.13 (fsw003.p001.f01.abc1) via 192.0.2.13 | LBW: None | Origin: IGP | LP: (NA)/20 | ASP: 64712_65017_64961_65108 | LM: 94d 6h 43m 40s | NH Weight: 0 | MED: 0 | ID: 0 (rcvd) 4 (sent) | Weight: 0 | IgpCost: N/A

> 2001:db8:1c00::/40, Selected 1/1 paths (1 active, 0 inactive)
*@  from 2001:db8:e11e:1062::4e (fsw001.p001.f01.abc1) via 2001:db8:e11e:1062::4e | LBW: None | Origin: IGP | LP: (NA)/100 | ASP: 64712_65017_64961_65108 | LM: 94d 6h 43m 40s | NH Weight: 0 | MED: 0 | ID: 0 (rcvd) 4 (sent) | Weight: 0 | IgpCost: N/A
```

### fboss2 show bgp stats attrs

Show BGP attribute deduplicator statistics

```text
Usage: fboss2 show bgp stats attrs [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
```

Displays how many DISTINCT path-attribute values the daemon currently stores, one row per deduplicator, laid out by nesting level rather than as a flat list. L1 is bgp_path (a BgpPathC: a pointer to an attribute bundle, plus next hop and topology info). L2 is bgp_attributes, the bundle each L1 path points at, which also carries the scalar attributes. L3 is the four sub-attributes the bundle in turn holds as deduplicated pointers: as_path, communities, cluster_list and ext_communities. The levels are a containment hierarchy, not a partition - L2 is not the sum of the L3 rows, and each count is simply the live size of that deduplicator. Rising L2 or L3 counts against a flat prefix count mean attribute churn (peers re-advertising the same prefixes with varying attributes), which costs memory. Against a bgpd that predates the deduplicator, the command falls back to the older attribute statistics and prints averages instead of this table.

```text
BGP attribute deduplicator statistics (distinct values stored at each nesting level):
 Level  Collection       Contents                                            Entries
------------------------------------------------------------------------------------------
 L1     bgp_path         BgpPathC = bgp_attributes + nexthop + topologyInfo  12182
 L2     bgp_attributes   BgpAttributesC = the 4 L3 sub-attributes + scalars  10297
 L3     as_path          sub-attribute held by bgp_attributes                1828
 L3     communities      sub-attribute held by bgp_attributes                58
 L3     cluster_list     sub-attribute held by bgp_attributes                1
 L3     ext_communities  sub-attribute held by bgp_attributes                0
```

### fboss2 show bgp stats entries

Show BGP entry statistics

```text
Usage: fboss2 show bgp stats entries [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
```

Displays the size of each table the daemon maintains: unicast routes and RIB paths in the loc-RIB, per-peer AdjRIB count, locally originated routes, shadow RIB entries, and the netlink wrapper's tracked interfaces and active holds. The two counts worth reading together are unicast routes and shadow RIB entries - they should track each other, since the shadow RIB records what was programmed for those routes, and a persistent gap points at a FIB-programming problem that 'show bgp shadowrib' will localise. The AdjRIB count is per direction per peer rather than per session, so it is roughly twice the established session count. These are current sizes, not cumulative counters, so they fall as well as rise.

```text
BGP entry statistics:
 Total number of unicast routes: 1515
 Total number of rib paths: 11700
 Total number of adjribs: 18
 Total number of originated routes: 4
 Total number of shadow rib entries: 1515
 Total number of tracked netlink wrapper interfaces: 0
 Total number of active netlink wrapper holds: 0
```

### fboss2 show bgp stats policy

Show BGP policy statistics

```text
Usage: fboss2 show bgp stats policy [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
```

Displays per-policy execution statistics: for each configured policy statement, how many times it ran, how many prefixes it matched, and its average and maximum execution time in microseconds, followed by a per-term breakdown of hits and misses. Terms are numbered in evaluation order, and the misses column for a term is the prefixes that reached the policy but had already been consumed by an earlier term or fell through past this one - so hits accumulate down the list rather than each row being independent. A trailing 'Default deny (Implicit)' row accounts for everything no explicit term matched; a large count there usually means the policy is not matching what its author intended. A policy with zero executions is configured but never invoked on this switch. Use the timing columns to find a policy that is expensive enough to slow convergence.

```text
BGP policy statistics:
 Policy Name: SAMPLE_ORIGINATE_LOCAL
         Number of executions: 0
         Number of hits: 0 prefixes
         Average time of execution: 0us
         Maximum time of execution: 0us
         Term  Description                                        Hits/Misses
         1     (TYPE-1) Unconditionally originate the route and attach IBN tags      0/0
         2     Default deny (Implicit)                               0/0

 Policy Name: SAMPLE_UPLINK_IN
         Number of executions: 1464
         Number of hits: 1464 prefixes
         Average time of execution: 3us
         Maximum time of execution: 41us
         Term  Description                                        Hits/Misses
         1     Accept default route                                  1/1463
         2     Accept rack private prefixes                       1341/122
         3     Default deny (Implicit)                             122/0
```

### fboss2 show bgp stream subscriber

Show BGP stream subscribers

```text
Usage: fboss2 show bgp stream subscriber [OPTIONS] [peerID...] [SUBCOMMAND]

Positionals:
  peerID TEXT ...             BGP remote peer ID (int)

Options:
  -h,--help                   Print this help message and exit
```

Selects a BGP stream subscriber by id so one of the 'pre-policy' or 'post-policy' subcommands can show the routes being streamed to it. This level of the command does no lookup of its own: run without a subscriber id it prints the usage line, and run with an id but no policy subcommand it prints which subcommand is missing. Subscriber ids come from 'show bgp stream summary', which lists the clients currently subscribed to the switch's route stream. Use 'pre-policy' for what the switch selected for the subscriber and 'post-policy' for what the export policy actually let through.

```text
Missing policy argument: fboss2 show bgp stream subscriber 1 pre-policy/post-policy
```

### fboss2 show bgp stream subscriber post-policy

Show BGP stream subscribers (post-policy)

```text
Usage: fboss2 show bgp stream subscriber post-policy [OPTIONS] [ipAddrs...]

Positionals:
  ipAddrs TEXT ...            IPv4 or IPv6 addr(s)

Options:
  -h,--help                   Print this help message and exit
```

Displays the routes the switch actually streams to a subscriber, after the export policy has run, with a Policy line on each naming the policy and term that accepted it and any attributes that term rewrote. A subscriber is an external client - a controller or collector - subscribed to the switch's route stream rather than peered over BGP, and its numeric id comes from 'show bgp stream summary'. Diffing this against 'pre-policy' is how you see what the export policy changed; anything present there and absent here was dropped by it. An optional list of prefixes after the subcommand narrows the result to those prefixes. The subscriber id is required; without one the command fails with a usage hint.

```text
---
Network: 198.51.100.0/24
Nexthop: 192.0.2.12
Router/OriginatorId:   --
ClusterList: []
Communities: (NA)/64873:521, (NA)/65108:814
ExtCommunities:
AsPath: (64650)
LocalPref: (NA)/100
Origin: IGP
MED: 0
LastModified: Not set
Policy: Accepted/Modified by STREAM_EXPORT term SAMPLE_ACCEPT_TERM
---
Network: 203.0.113.0/24
Nexthop: 192.0.2.12
Router/OriginatorId:   --
ClusterList: []
Communities: (NA)/64873:521, (NA)/65108:814
ExtCommunities:
AsPath: (64650)
LocalPref: (NA)/100
Origin: IGP
MED: 0
LastModified: Not set
Policy: Accepted/Modified by STREAM_EXPORT term SAMPLE_ACCEPT_TERM
```

### fboss2 show bgp stream subscriber pre-policy

Show BGP stream subscribers (pre-policy)

```text
Usage: fboss2 show bgp stream subscriber pre-policy [OPTIONS] [ipAddrs...]

Positionals:
  ipAddrs TEXT ...            IPv4 or IPv6 addr(s)

Options:
  -h,--help                   Print this help message and exit
```

Displays the routes the switch has selected to stream to a subscriber, before the export policy runs. A subscriber is an external client - a controller or collector - that has subscribed to the switch's route stream rather than peered with it over BGP, and its numeric id comes from 'show bgp stream summary'. Each entry renders like a BGP path: the prefix, next hop, originator and cluster list, communities, AS path, local preference, origin and MED. These are candidates, not what the subscriber received: diff against 'post-policy' to see what the export policy let through and how it rewrote the attributes. An optional list of prefixes after the subcommand narrows the result to those prefixes. The subscriber id is required; without one the command fails with a usage hint rather than streaming everything.

```text
---
Network: 198.51.100.0/24
Nexthop: 192.0.2.12
Router/OriginatorId:   --
ClusterList: []
Communities: (NA)/64873:521, (NA)/65108:814
ExtCommunities:
AsPath: (64650)
LocalPref: (NA)/100
Origin: IGP
MED: 0
LastModified: Not set
---
Network: 203.0.113.0/24
Nexthop: 192.0.2.12
Router/OriginatorId:   --
ClusterList: []
Communities: (NA)/64873:521, (NA)/65108:814
ExtCommunities:
AsPath: (64650)
LocalPref: (NA)/100
Origin: IGP
MED: 0
LastModified: Not set
```

### fboss2 show bgp stream summary

Show BGP stream summary

```text
Usage: fboss2 show bgp stream summary [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
```

Displays the clients subscribed to the BGP route stream - the pub/sub feed the daemon serves to external consumers such as mp-bgp monitors - one row per subscriber: its numeric peer ID, the subscriber name it registered with, how many prefixes have been sent to it, and how long the subscription has been up. Rows are ordered by peer ID. A subscriber whose uptime keeps resetting is reconnecting, and one whose route count is far below the others is likely subscribed to a narrower feed or is not keeping up. These are stream subscribers, not BGP peers: they do not appear in 'show bgp summary' and they hold no BGP session. Prints nothing at all when no client is subscribed. Use 'show bgp stream subscriber &lt;id&gt; pre-policy|post-policy' with a peer ID from this table to see what a specific subscriber is actually being sent.

```text
BGP stream summary information for subscribers

 Peer ID  Name                                  NumRoutes  Uptime
----------------------------------------------------------------------------
 1        tsp_cco/netsystems/BgpMonitor_abc1/1  10214      11h 11m 55s
 2        tsp_cco/netsystems/BgpMonitor_abc1/0  10214      11h 11m 41s
```

### fboss2 show bgp summary

Show BGP summary

```text
Usage: fboss2 show bgp summary [OPTIONS] [SUBCOMMAND]

Options:
  -h,--help                   Print this help message and exit
  --sort-by TEXT              Comma-separated column keys to sort peers by, applied in the order given: peer, as, state, gr, pr, pa, ps, prd, ug, ugps, uptime, downtime, description, session-id, flaps. Append ':desc' to a key to reverse it, e.g. --sort-by pr:desc,peer
  --vrf TEXT                  VRF ID whose peers, RIB version and prefix count to show. Without it, every peer and the default VRF (0) are shown
```

Displays a one-line-per-peer overview of every BGP session, under a global header carrying the daemon uptime, router ID, local and confederation ASNs, switch drain state, UCMP and update-group settings, aggregate path counts, loc-RIB prefix count and RIB version. EOR sent and EORs received report completed directions out of established peers, or N/A against a bgpd too old to report EoR status. For per-peer timestamps and pending status use 'show bgp neighbors &lt;peer&gt;'. Dynamic listen ranges render as IDLE rows but are not peers: the Peers total excludes them and a Peer Groups Configured line counts them separately. The 'BGP is up for' and 'Loc-RIB Prefix Count' header lines are omitted entirely against a bgpd too old to report them. Rows show peer address, remote AS, session state, graceful-restart support, prefixes received/accepted/sent, uptime, description, peer BGP identifier and flap count. PRD appears only when prefixes were dropped, UG/UGPS only when update-group is enabled, and Downtime only for a peer that is IDLE or admin-down and has reset at least once. Listen-range entries with no active session render as IDLE with zero counters. Rows are ordered by peer address by default; '--sort-by' accepts comma-separated keys (peer, as, state, gr, pr, pa, ps, prd, ug, ugps, uptime, downtime, description, session-id, flaps), each optionally suffixed with ':desc'. Numeric columns sort numerically, and peers that tie on every requested key stay in peer-address order. '--vrf &lt;id&gt;' limits the rows and the peer counts to that VRF's peers and reads that VRF's RIB version and prefix count.

```text
BGP summary information for VRF default
BGP is up for 11h 0m 55s
Router ID - 192.0.2.1, Local ASN - 65108, Confed ASN - 64873
BGP Switch Drain State: UNDRAINED
UCMP weight programming is DISABLED
Update group is DISABLED
Peers: UP - 4, TOTAL - 4
Peer Groups Configured - 1
EOR sent (UP peers) - 4/4
EORs received (UP peers) - 4/4
Paths: Received - 2928, Accepted - 2928, Sent - 302
Loc-RIB Prefix Count: 1464
RIB Version: 2013
Acronyms: PR - Prefixes Received, PA - Prefixes Accepted, PS - Prefixes Sent

 Peer                    AS     State  GR  PR    PA    PS   Uptime      Description           Session ID   Flaps
-----------------------------------------------------------------------------------------------------------------------------
 192.0.2.11              65221  ESTA   Y   121   121   43   11h 0m 54s  fsw001.p001.f01.abc1  192.0.2.101  0
 192.0.2.12              64650  ESTA   Y   121   121   43   11h 0m 54s  fsw002.p001.f01.abc1  192.0.2.102  0
 198.51.100.0/24         65390  IDLE   N   0     0     0                                      0.0.0.0      0
 2001:db8:e11e:1062::4e  65221  ESTA   Y   1343  1343  108  11h 0m 54s  fsw001.p001.f01.abc1  192.0.2.101  0
 2001:db8:e11e:1162::4e  64650  ESTA   Y   1343  1343  108  11h 0m 54s  fsw002.p001.f01.abc1  192.0.2.102  0
```

### fboss2 show bgp summary egress

Show BGP summary egress

```text
Usage: fboss2 show bgp summary egress [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
```

Displays where BGP update traffic is backing up on the way out to each peer. Two tables: first per-group percentiles (p50/p95/p99 across the peers in each AdjRibOut group), then one row per peer. Beyond the prefix and update-message counts the columns track two queues on the egress path - IQ, the per-peer input queue feeding the BGP I/O thread, and SQ, the per-peer send queue feeding the socket - each with a block count, the total time blocked, and when it last blocked, followed by how much the socket itself buffered. A peer that is slow to drain shows rising IQ/SQ blocks and socket buffering while its neighbours do not, which is what separates one sick session from switch-wide congestion; the percentile table is the quick way to see which of the two you have. SU counts updates that were suppressed rather than sent, because packing compressed away a transient change. Peers that belong to no group are listed under the group name NONE. A peer that is not established renders no uptime, but its counters are whatever the daemon still holds - they are not zeroed on session loss, so a down peer commonly still shows the totals from its last session. Peers in IDLE or IDLE_ADMIN are excluded from the percentile table but still appear in the per-peer table below it, so a group whose peers are all idle is missing from the percentiles entirely rather than showing zeros - check the per-peer table before concluding a group has no peers.

```text
BGP Peer Egress Summary by Group Percentiles
Acronyms: PR - Prefixes Received, PS - Prefixes Sent, UR - Update Messages Received, US - Update Messages Sent,
SU - Suppressed Updates (updates not sent due to packing state compression), IQ - Per-peer Input Queue to BGP I/O thread, SQ - Per-peer Send Queue to socket

 Percentile  Group Name  PR    PS   UR    US  SU  IQ Blocks  Total IQ Wait (ms)  Last IQ Block              SQ Blocks  Total SQ Wait (ms)  Last SQ Block              Socket Buffered  Last Socket Buffered
---------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------
 p50         RSW-FSW-V4  120   19   160   19  0   0          0                                              0          0                                              0
 p95         RSW-FSW-V4  120   31   160   31  46  5          140                 2026-09-03 17:16:20.0 UTC  0          0                                              4096             2026-09-03 17:16:20.0 UTC
 p99         RSW-FSW-V4  120   31   160   31  46  5          140                 2026-09-03 17:16:20.0 UTC  0          0                                              4096             2026-09-03 17:16:20.0 UTC
 p50         RSW-FSW-V6  1352  108  1428  72  18  9          310                 2026-09-03 17:16:20.0 UTC  7          120                 2026-09-03 17:16:20.0 UTC  0
 p95         RSW-FSW-V6  1352  108  1428  72  18  9          310                 2026-09-03 17:16:20.0 UTC  7          120                 2026-09-03 17:16:20.0 UTC  0
 p99         RSW-FSW-V6  1352  108  1428  72  18  9          310                 2026-09-03 17:16:20.0 UTC  7          120                 2026-09-03 17:16:20.0 UTC  0



BGP Peer Egress Summary
Acronyms: PR - Prefixes Received, PS - Prefixes Sent, UR - Update Messages Received, US - Update Messages Sent,
SU - Suppressed Updates (updates not sent due to packing state compression), IQ - Per-peer Input Queue to BGP I/O thread, SQ - Per-peer Send Queue to socket

 Peer                    Description           Group Name  State  Uptime      Downtime  PR    PS   UR    US  SU   IQ Blocks  Total IQ Wait (ms)  Last IQ Block              SQ Blocks  Total SQ Wait (ms)  Last SQ Block              Socket Buffered  Last Socket Buffered
-----------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------
 192.0.2.11              fsw001.p001.f01.abc1  RSW-FSW-V4  ESTA   11h 0m 54s            120   8    160   8   0    0          0                                              0          0                                              0
 192.0.2.12              fsw002.p001.f01.abc1  RSW-FSW-V4  ESTA   11h 0m 54s            120   12   160   12  0    0          0                                              0          0                                              0
 192.0.2.13              fsw003.p001.f01.abc1  RSW-FSW-V4  ESTA   11h 0m 54s            120   19   160   19  0    0          0                                              0          0                                              0
 192.0.2.14              fsw004.p001.f01.abc1  RSW-FSW-V4  ESTA   11h 0m 54s            120   31   160   31  46   5          140                 2026-09-03 17:16:20.0 UTC  0          0                                              4096             2026-09-03 17:16:20.0 UTC
 192.0.2.15              fsw005.p001.f01.abc1  RSW-FSW-V4  ESTA   11h 0m 54s            120   43   160   43  212  17         4820                2026-09-03 17:16:20.0 UTC  9          2610                2026-09-03 17:16:20.0 UTC  65536            2026-09-03 17:16:20.0 UTC
 198.51.100.0/24                               NONE        IDLE                         0     0    0     0   0    0          0                                              0          0                                              0
 2001:db8:e11e:1062::4e  fsw001.p001.f01.abc1  RSW-FSW-V6  ESTA   11h 0m 54s            1352  108  1428  72  18   9          310                 2026-09-03 17:16:20.0 UTC  7          120                 2026-09-03 17:16:20.0 UTC  0
```

### fboss2 show bgp table

Show BGP RIB

```text
Usage: fboss2 show bgp table [OPTIONS] [SUBCOMMAND]

Options:
  -h,--help                   Print this help message and exit
  --vrf TEXT                  VRF ID to read. Without it, the command reads the default VRF (0)
  --decode-gar-lbw-ext-comm TEXT
                              Show decoded GAR link bandwidth ext community
```

Displays the BGP loc-RIB: every prefix the daemon holds, with all paths received for it. Each prefix header gives the prefix and how many of its paths were selected, active and inactive; each path line then shows the peer it came from and that peer's hostname, the next hop, link bandwidth, origin, local preference, AS path, time since the path last changed, next-hop weight, MED, the received and sent path IDs, weight and IGP cost. Leading markers classify each path: '*' means it is in the best (ECMP) group, '@' marks the single best entry, and '!' a path excluded from selection before comparison. '%' is not one of them - it is printed on the prefix header line immediately after the '&gt;' and means selection is still pending for that whole prefix, so look for it there rather than in the per-path marker column. Paths at a lower local preference - for example from a drained peer - stay in the table but sit outside the best group and carry no marker. Where a rib-policy path-selection statement overrode normal best-path selection for a prefix, the matching criteria are printed under the prefix header. Add 'detail' for per-path communities, originator and cluster list, and the reason each non-best path lost.

```text
Markers: * - One of the best entries, @ - Best entry, % - Pending selection, ! - Inactive path
Acronyms: ASP - AS Path, LP - Local Preference, LBW - Link Bandwidth, LM - Last Modified

> 0.0.0.0/0, Selected 2/3 paths (3 active, 0 inactive)
*@  from 192.0.2.11 (fsw001.p001.f01.abc1) via 192.0.2.11 | LBW: None | Origin: IGP | LP: (NA)/100 | ASP: 64712_65017_64961_65108 | LM: 94d 6h 43m 40s | NH Weight: 0 | MED: 0 | ID: 0 (rcvd) 4 (sent) | Weight: 0 | IgpCost: N/A
*   from 192.0.2.12 (fsw002.p001.f01.abc1) via 192.0.2.12 | LBW: None | Origin: IGP | LP: (NA)/100 | ASP: 64712_65017_64961_65108 | LM: 94d 6h 43m 40s | NH Weight: 0 | MED: 0 | ID: 0 (rcvd) 4 (sent) | Weight: 0 | IgpCost: N/A
    from 192.0.2.13 (fsw003.p001.f01.abc1) via 192.0.2.13 | LBW: None | Origin: IGP | LP: (NA)/20 | ASP: 64712_65017_64961_65108 | LM: 94d 6h 43m 40s | NH Weight: 0 | MED: 0 | ID: 0 (rcvd) 4 (sent) | Weight: 0 | IgpCost: N/A

> 2001:db8:1c00::/40, Selected 1/1 paths (1 active, 0 inactive)
*@  from 2001:db8:e11e:1062::4e (fsw001.p001.f01.abc1) via 2001:db8:e11e:1062::4e | LBW: None | Origin: IGP | LP: (NA)/100 | ASP: 64712_65017_64961_65108 | LM: 94d 6h 43m 40s | NH Weight: 0 | MED: 0 | ID: 0 (rcvd) 4 (sent) | Weight: 0 | IgpCost: N/A
```

### fboss2 show bgp table community

Show BGP routes with paths matching community value or name

```text
Usage: fboss2 show bgp table community [OPTIONS] [communities...]

Positionals:
  communities TEXT ...        BGP community(s)

Options:
  -h,--help                   Print this help message and exit
  --vrf TEXT                  VRF ID to read. Without it, the command reads the default VRF (0)
```

Displays every RIB entry carrying a given community, rendered the same way 'show bgp table detail' renders it. The argument may be a raw 'asn:value' pair or a community name, in which case it is resolved against the switch's own running config. Name matching accepts the name exactly as the config registers it, and also accepts a bare name whose registered form carries the 'COMM_' prefix - so if the config defines 'COMM_ADMIT_CONTROLLER' then both that and 'ADMIT_CONTROLLER' resolve, but a config that defines the name without the prefix does not accept the prefixed spelling. A name the running config does not define is reported as 'Unknown Community Name' rather than returning an empty table, which distinguishes a typo from a community nothing currently carries. When a configured name maps to several communities, the first drives the server-side lookup and the second is applied as an additional filter; a third and any beyond it are ignored, so a name mapping to more than two communities is not narrowed to the whole set. That additional filter works at the granularity of a path group, not a path: a group keeps all of its paths if any one of them carries the community, and only groups where none do are dropped, along with any entry left with no groups. That last behaviour looks unintended rather than designed - the filter computes the matching subset of a group's paths and then discards it - so treat a multi-path group in the result as 'this group contains a match', not 'every path here carries the community'. Both address families are searched. Use this to answer 'which prefixes are tagged with this policy marker' - the inverse of reading the community column of 'show bgp table detail' one prefix at a time.

```text
Markers: * - One of the best entries, @ - Best entry, % - Pending selection, ! - Inactive path
Acronyms: ASP - AS Path, LP - Local Preference, LBW - Link Bandwidth, LM - Last Modified

> 0.0.0.0/0, Selected 2/3 paths (3 active, 0 inactive)
*@  from 192.0.2.11 (fsw001.p001.f01.abc1) via 192.0.2.11 | LBW: None | Origin: IGP | LP: (NA)/100 | ASP: 64712_65017_64961_65108 | LM: 94d 6h 43m 40s | NH Weight: 0 | MED: 0 | ID: 0 (rcvd) 4 (sent) | Weight: 0 | IgpCost: N/A
    Router/Originator: 192.0.2.101 | ClusterList: []
    Communities: (NA)/65108:337
*   from 192.0.2.12 (fsw002.p001.f01.abc1) via 192.0.2.12 | LBW: None | Origin: IGP | LP: (NA)/100 | ASP: 64712_65017_64961_65108 | LM: 94d 6h 43m 40s | NH Weight: 0 | MED: 0 | ID: 0 (rcvd) 4 (sent) | Weight: 0 | IgpCost: N/A
    Router/Originator: 192.0.2.102 | ClusterList: []
    Communities: (NA)/65108:337
    BestPath Rejection Reason: Router-Id, Filter Criterion: Choose Lowest Value
    from 192.0.2.13 (fsw003.p001.f01.abc1) via 192.0.2.13 | LBW: None | Origin: IGP | LP: (NA)/20 | ASP: 64712_65017_64961_65108 | LM: 94d 6h 43m 40s | NH Weight: 0 | MED: 0 | ID: 0 (rcvd) 4 (sent) | Weight: 0 | IgpCost: N/A
    Router/Originator: 192.0.2.103 | ClusterList: []
    Communities: (NA)/65108:337

> 2001:db8:1c00::/40, Selected 1/1 paths (1 active, 0 inactive)
*@  from 2001:db8:e11e:1062::4e (fsw001.p001.f01.abc1) via 2001:db8:e11e:1062::4e | LBW: None | Origin: IGP | LP: (NA)/100 | ASP: 64712_65017_64961_65108 | LM: 94d 6h 43m 40s | NH Weight: 0 | MED: 0 | ID: 0 (rcvd) 4 (sent) | Weight: 0 | IgpCost: N/A
    Router/Originator: 192.0.2.101 | ClusterList: []
    Communities: (NA)/65108:337
```

### fboss2 show bgp table detail

Show BGP RIB route details

```text
Usage: fboss2 show bgp table detail [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
  --vrf TEXT                  VRF ID to read. Without it, the command reads the default VRF (0)
```

Same loc-RIB listing as 'show bgp table', with extra indented lines under each path. Two are always present: the originator (or router) ID with the cluster list, and the full community set - resolved to their configured mnemonic names where the switch knows them. Two more are conditional: an extended-community line for a path that carries any, and, for a path that lost best-path selection, the tie-break step that rejected it. Use it when you need to know why a particular path was not chosen, or which communities a peer attached to a prefix; use the plain 'show bgp table' when you only need the one-line-per-path view.

```text
Markers: * - One of the best entries, @ - Best entry, % - Pending selection, ! - Inactive path
Acronyms: ASP - AS Path, LP - Local Preference, LBW - Link Bandwidth, LM - Last Modified

> 0.0.0.0/0, Selected 2/3 paths (3 active, 0 inactive)
*@  from 192.0.2.11 (fsw001.p001.f01.abc1) via 192.0.2.11 | LBW: None | Origin: IGP | LP: (NA)/100 | ASP: 64712_65017_64961_65108 | LM: 94d 6h 43m 40s | NH Weight: 0 | MED: 0 | ID: 0 (rcvd) 4 (sent) | Weight: 0 | IgpCost: N/A
    Router/Originator: 192.0.2.101 | ClusterList: []
    Communities: (NA)/65108:337
*   from 192.0.2.12 (fsw002.p001.f01.abc1) via 192.0.2.12 | LBW: None | Origin: IGP | LP: (NA)/100 | ASP: 64712_65017_64961_65108 | LM: 94d 6h 43m 40s | NH Weight: 0 | MED: 0 | ID: 0 (rcvd) 4 (sent) | Weight: 0 | IgpCost: N/A
    Router/Originator: 192.0.2.102 | ClusterList: []
    Communities: (NA)/65108:337
    BestPath Rejection Reason: Router-Id, Filter Criterion: Choose Lowest Value
    from 192.0.2.13 (fsw003.p001.f01.abc1) via 192.0.2.13 | LBW: None | Origin: IGP | LP: (NA)/20 | ASP: 64712_65017_64961_65108 | LM: 94d 6h 43m 40s | NH Weight: 0 | MED: 0 | ID: 0 (rcvd) 4 (sent) | Weight: 0 | IgpCost: N/A
    Router/Originator: 192.0.2.103 | ClusterList: []
    Communities: (NA)/65108:337

> 2001:db8:1c00::/40, Selected 1/1 paths (1 active, 0 inactive)
*@  from 2001:db8:e11e:1062::4e (fsw001.p001.f01.abc1) via 2001:db8:e11e:1062::4e | LBW: None | Origin: IGP | LP: (NA)/100 | ASP: 64712_65017_64961_65108 | LM: 94d 6h 43m 40s | NH Weight: 0 | MED: 0 | ID: 0 (rcvd) 4 (sent) | Weight: 0 | IgpCost: N/A
    Router/Originator: 192.0.2.101 | ClusterList: []
    Communities: (NA)/65108:337
```

### fboss2 show bgp table more-specifics

Show BGP route details within passed-in subnet

```text
Usage: fboss2 show bgp table more-specifics [OPTIONS] [ipAddrs...]

Positionals:
  ipAddrs TEXT ...            IPv4 or IPv6 addr(s)

Options:
  -h,--help                   Print this help message and exit
  --vrf TEXT                  VRF ID to read. Without it, the command reads the default VRF (0)
```

Displays every RIB entry covered by a prefix - the prefix itself plus everything more specific beneath it - rendered the same way 'show bgp table detail' renders it. The covering prefix is included in the result, not excluded, so a single-entry result means nothing more specific than the queried prefix exists. This is the command for the aggregation questions 'show bgp table prefix' cannot answer: whether a supernet is being punched through by longer prefixes, and which peers are contributing them. Several prefixes may be given at once and their entries are concatenated. A prefix that covers nothing in the RIB, including itself, produces no output at all rather than an empty-result message.

```text
Markers: * - One of the best entries, @ - Best entry, % - Pending selection, ! - Inactive path
Acronyms: ASP - AS Path, LP - Local Preference, LBW - Link Bandwidth, LM - Last Modified

> 2001:db8:1c00::/40, Selected 1/1 paths (1 active, 0 inactive)
*@  from 2001:db8:e11e:1062::4e (fsw001.p001.f01.abc1) via 2001:db8:e11e:1062::4e | LBW: None | Origin: IGP | LP: (NA)/100 | ASP: 64712_65017_64961_65108 | LM: 94d 6h 43m 40s | NH Weight: 0 | MED: 0 | ID: 0 (rcvd) 4 (sent) | Weight: 0 | IgpCost: N/A
    Router/Originator: 192.0.2.101 | ClusterList: []
    Communities: (NA)/65108:337

> 2001:db8:1c00::/44, Selected 1/1 paths (1 active, 0 inactive)
*@  from 2001:db8:e11e:1062::4e (fsw001.p001.f01.abc1) via 2001:db8:e11e:1062::4e | LBW: None | Origin: IGP | LP: (NA)/100 | ASP: 64712_65017_64961_65108 | LM: 94d 6h 43m 40s | NH Weight: 0 | MED: 0 | ID: 0 (rcvd) 4 (sent) | Weight: 0 | IgpCost: N/A
    Router/Originator: 192.0.2.101 | ClusterList: []
    Communities: (NA)/65108:337

> 2001:db8:1c10::/44, Selected 1/1 paths (1 active, 0 inactive)
*@  from 2001:db8:e11e:1062::5f (fsw002.p001.f01.abc1) via 2001:db8:e11e:1062::5f | LBW: None | Origin: IGP | LP: (NA)/100 | ASP: 64712_65017_64961_65108 | LM: 94d 6h 43m 40s | NH Weight: 0 | MED: 0 | ID: 0 (rcvd) 4 (sent) | Weight: 0 | IgpCost: N/A
    Router/Originator: 192.0.2.102 | ClusterList: []
    Communities: (NA)/65108:337
```

### fboss2 show bgp table prefix

Show BGP route details of exact prefix

```text
Usage: fboss2 show bgp table prefix [OPTIONS] [ipAddrs...]

Positionals:
  ipAddrs TEXT ...            IPv4 or IPv6 addr(s)

Options:
  -h,--help                   Print this help message and exit
  --vrf TEXT                  VRF ID to read. Without it, the command reads the default VRF (0)
```

Displays every path the RIB holds for one exact prefix, rendered the same way 'show bgp table detail' renders it: per path the next hop and peer, router or originator ID, local preference, MED, origin, AS path, communities and extended communities, and for a path outside the best group the criterion that lost it best-path selection. The lookup is exact match, not longest match - 'table prefix 10.0.0.0/24' says nothing about a covering 10.0.0.0/8, and 'table more-specifics' is the command that walks downward. Several prefixes may be given at once and their entries are concatenated. A prefix the RIB does not hold produces no output at all, not an empty-result message, so silence here means the prefix is absent rather than the query being malformed. When FIB-out tracking is enabled, each matching entry also shows its submitted normalized nexthop set, pending state, and the number of routes that share that set. This is the detail view by construction; there is no summary form.

```text
Markers: * - One of the best entries, @ - Best entry, % - Pending selection, ! - Inactive path
Acronyms: ASP - AS Path, LP - Local Preference, LBW - Link Bandwidth, LM - Last Modified

> 0.0.0.0/0, Selected 2/3 paths (3 active, 0 inactive)
*@  from 192.0.2.11 (fsw001.p001.f01.abc1) via 192.0.2.11 | LBW: None | Origin: IGP | LP: (NA)/100 | ASP: 64712_65017_64961_65108 | LM: 94d 6h 43m 40s | NH Weight: 0 | MED: 0 | ID: 0 (rcvd) 4 (sent) | Weight: 0 | IgpCost: N/A
    Router/Originator: 192.0.2.101 | ClusterList: []
    Communities: (NA)/65108:337
*   from 192.0.2.12 (fsw002.p001.f01.abc1) via 192.0.2.12 | LBW: None | Origin: IGP | LP: (NA)/100 | ASP: 64712_65017_64961_65108 | LM: 94d 6h 43m 40s | NH Weight: 0 | MED: 0 | ID: 0 (rcvd) 4 (sent) | Weight: 0 | IgpCost: N/A
    Router/Originator: 192.0.2.102 | ClusterList: []
    Communities: (NA)/65108:337
    BestPath Rejection Reason: Router-Id, Filter Criterion: Choose Lowest Value
    from 192.0.2.13 (fsw003.p001.f01.abc1) via 192.0.2.13 | LBW: None | Origin: IGP | LP: (NA)/20 | ASP: 64712_65017_64961_65108 | LM: 94d 6h 43m 40s | NH Weight: 0 | MED: 0 | ID: 0 (rcvd) 4 (sent) | Weight: 0 | IgpCost: N/A
    Router/Originator: 192.0.2.103 | ClusterList: []
    Communities: (NA)/65108:337
  FIB-out: PROGRAM | Route References: 1 | Admin Distance: 20
    192.0.2.11 | Weight: 0 | Role: PRIMARY
    192.0.2.12 | Weight: 0 | Role: PRIMARY
```

### fboss2 show bgp table summary

Show BGP RIB summary (per-afi aggregate and per-masklength counts)

```text
Usage: fboss2 show bgp table summary [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
  --vrf TEXT                  VRF ID to read. Without it, the command reads the default VRF (0)
```

Displays per-address-family totals for the BGP loc-RIB, one block for IPv4 and one for IPv6: how many prefixes and paths the table holds and how those paths split into active and inactive, how the prefixes break down by where they were learned (eBGP, iBGP, confederation eBGP, locally originated), how many carry a next hop the daemon could not resolve, and a histogram of prefix counts by mask length. A single RIB-wide unresolvable-next-hop count is printed once at the end rather than per family. The active/inactive split is omitted entirely against an older bgpd that does not report inactive paths, rather than being guessed. Use the mask-length histogram to spot an unexpected flood of more-specifics, and the eBGP/iBGP/confed split to confirm a switch is learning routes from the sessions you expect.

```text
Address Family: AFI_IPV4
Total Prefixes: 171  Total Paths: 969 (Active: 969, Inactive: 0)
  External (eBGP): 0  Internal (iBGP): 0  Confed-eBGP: 170  Local: 1
  Routes with unresolved next-hops: 0
 Mask Length  Number Of Prefixes
------------------------------------
 /0           1
 /19          48
 /24          8
 /32          114


Address Family: AFI_IPV6
Total Prefixes: 1344  Total Paths: 10731 (Active: 10731, Inactive: 0)
  External (eBGP): 0  Internal (iBGP): 0  Confed-eBGP: 1341  Local: 3
  Routes with unresolved next-hops: 0
 Mask Length  Number Of Prefixes
------------------------------------
 /0           1
 /46          93
 /54          36
 /56          93
 /64          867
 /68          190
 /128         64


Unresolvable next-hops: 0
```

### fboss2 show bgp update-group

Show update-group details

```text
Usage: fboss2 show bgp update-group [OPTIONS] [msg...]

Positionals:
  msg TEXT ...                Message

Options:
  -h,--help                   Print this help message and exit
  --vrf TEXT                  VRF ID to read. Without it, the command reads the default VRF (0)
```

Displays BGP update groups - the sets of peers that negotiated identical outbound parameters and therefore share one encoded copy of every update, which is what keeps advertisement cost proportional to distinct peer configurations rather than to peer count. With no argument it lists every group: ID, egress policy, state, how many members it has and how many of those are in sync or detached, the post-policy prefix count split v4/v6, and the RIB version the group last encoded. Pass a group ID for the detail view, which adds the full group key (the negotiated parameters that define the group - session type, peer group, egress policy and route filter, AFIs, add-path, RR-client and confederation status, out-delay, link bandwidth, private-ASN removal, 4-byte-AS and extended-next-hop capability, local AS), the cumulative message and queueing counters, and a per-peer table. Read the member counts first: members far above in-sync, or a non-zero detached count, means one slow peer is holding the group's encoding back, and the per-peer table's OutQ and DRV identify which. Per-peer table abbreviations (also printed as a legend above the table): LDR = last detach reason and LDT = last detach time (both '--' if the peer was never detached by the group, which excludes peers that came up detached), LRV = last RIB version the peer has seen, DRV = RIB version at which the peer detached, OutQ = depth of the peer's outbound (AdjRibOut) queue, SOE = self-owned entries (Adj-RIB-Out entries the peer holds under its own key while detached; 0 for in-sync peers, which share the group's entries), LSC = last update-group state change. Two results are not errors - 'Update group: DISABLED' means the feature is off on this switch, and 'No active update groups.' means it is on but nothing has grouped yet. An unknown group ID reports 'Update group not found.'; a non-numeric one is rejected outright.

```text
Update group: ENABLED
Update Groups: 2

 ID  Policy Name        State    Members  InSync  Detached  Prefixes(v4/v6)  RIB Ver
----------------------------------------------------------------------------------------------
 1   SAMPLE_UPLINK_OUT  READY    8        8       0         8000(5000/3000)  123456
 2   SAMPLE_SPINE_OUT   WAITING  11       7       4         8000(5000/3000)  N/A
```

### fboss2 show bgp vrfs

Show BGP VRFs with their peers, update groups and RIB versions

```text
Usage: fboss2 show bgp vrfs [OPTIONS] [SUBCOMMAND]

Options:
  -h,--help                   Print this help message and exit
```

Displays every VRF (routing table) known to BGP++. For each VRF it shows the loc-RIB per-family prefix counts, the shadow RIB version, the update groups serving it, and the addresses of its peers with an established session. A VRF can exist in the RIB, in the peer manager, or in both; a missing side is reported as such. Use 'show bgp vrfs summary' for one row per VRF.

```text
VRF 0
  Prefixes: IPv4 1200, IPv6 3400
  RIB version: 52817
  Update groups: 1, 2
  Established peers: 2
    2001:db8:e11e:1062::4e
    2001:db8:e11e:1062::5f
VRF 11
  RIB: no routing table
  RIB version: 0
  Update groups: --
  Established peers: 0
```

### fboss2 show bgp vrfs summary

Show one summary row per BGP VRF

```text
Usage: fboss2 show bgp vrfs summary [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
```

Displays one row per VRF (routing table) known to BGP++: the loc-RIB prefix counts per family, the shadow RIB version, the number of peers with an established session, and the number of update groups. '--' means that side of the VRF does not exist in the RIB or in the peer manager. Use 'show bgp vrfs' for the peer addresses and update-group IDs of each VRF.

```text
 VRF  IPv4 Prefixes  IPv6 Prefixes  RIB Version  Established Peers  Update Groups
-----------------------------------------------------------------------------------------
 0    1200           3400           52817        2                  2
 11   --             --             0            0                  0
```

### fboss2 show config running bgp

Show BGP running config

```text
Usage: fboss2 show config running bgp [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
```

Displays the BGP configuration the daemon is actually running, as pretty-printed JSON. This is the daemon's own view rather than the file on disk, so it is the authoritative answer to 'what config is this switch running right now' after a reload or a config push. The document carries the daemon-wide settings, the named community and local-preference mnemonics that the rest of the CLI resolves against (which is why 'show bgp table' can print names instead of raw asn:value pairs), the peer groups and their policies, and the policy statements themselves. Output is large on a production switch; page it or pipe it through a JSON filter rather than reading it end to end. The command is reached as 'show bgp config' in both builds, with 'show config running bgp' as an equivalent alias. Internally, 'show bgp config raw' gives the config-file rendering instead; the raw variant is not registered in the open-source build. The two builds also differ in what they render: the internal build returns the structured BgpConfig document illustrated below, while the open-source build returns the daemon's raw running-config JSON, whose top-level keys differ. Treat the example here as the internal rendering.

```text
{
  "bgp_setting_config": {
    "enable_egress_queue_backpressure": true,
    "features": [
      "sample_feature_a",
      "sample_feature_b"
    ]
  },
  "communities": [
    {
      "communities": [
        "65108:814"
      ],
      "description": "Global public aggregates",
      "name": "AS65108.AGGREGATE.GLOBAL"
    },
    {
      "communities": [
        "65108:337"
      ],
      "description": "Default routes",
      "name": "AS65108.DEFAULT"
    }
  ],
  "localprefs": [
    {
      "localpref": 100,
      "name": "SAMPLE_LOCALPREF_100"
    },
    {
      "localpref": 20,
      "name": "SAMPLE_LOCALPREF_20"
    }
  ],
  "peer_groups": [
    {
      "egress_policy_name": "SAMPLE_UPLINK_OUT",
      "ingress_policy_name": "SAMPLE_UPLINK_IN",
      "name": "SAMPLE_UPLINK_GROUP",
      "remote_as_4_byte": 65221
    }
  ],
  "policies": {
    "bgp_policy_statements": [
      {
        "name": "SAMPLE_UPLINK_IN",
        "policy_entries": [
          {
            "name": "SAMPLE_ACCEPT_TERM",
            "term_miss_action": "NEXT_TERM"
          }
        ],
        "policy_version": "1"
      }
    ]
  }
}
```

## Platform

### fboss2 show product

Show Product Information

```text
Usage: fboss2 show product [OPTIONS] [SUBCOMMAND]

Options:
  -h,--help                   Print this help message and exit
```

Displays the switch's product/platform name. Use it to quickly identify the hardware platform.

```text
Product: MOCK_PLATFORM
OEM: MOCK_OEM
Serial: MOCK_SERIAL
```

### fboss2 show product details

Show Product Detail Information

```text
Usage: fboss2 show product details [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
```

Displays detailed product/platform inventory: product and OEM names, serials, management/BMC MAC addresses and extended MAC range, part numbers, production state and versions, and manufacturing metadata. Use it for hardware identification and asset details.

```text
Product: MOCK_PLATFORM
OEM:
Serial: MOCK_SERIAL
Management MAC Address: 02:00:11:22:33:01
BMC MAC Address:
Extended MAC Start: 02:00:11:22:33:02
Extended MAC Size: 148
Assembled At:
Product Asset Tag:
Product Part Number:
Product Production State: 4
Product Sub-Version: 10
Product Version: 1
System Assembly Part Number:
System Manufacturing Date: 20240101
PCB Manufacturer:
Facebook PCBA Part Number:
Facebook PCB Part Number:
ODM PCBA Part Number:
ODM PCBA Serial Number:
Version: 5
```

## System

### fboss2 show agent boot-type

Show Agent boot type

```text
Usage: fboss2 show agent boot-type [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
```

Displays each agent's most recent boot type (warm or cold boot) per switch. Use it to confirm whether the agent warm- or cold-booted.

```text
 Agent        SwitchIndex  BootType
-----------------------------------------
 wedge_agent  N/A          WARM_BOOT
```

### fboss2 show agent firmware

Show Agent Firmware information

```text
Usage: fboss2 show agent firmware [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
```

Displays the agent firmware version and its operational and functional status. Use it to check firmware state.

```text
Version: 1.0.0-EA1
Operational Status: RUNNING
Functional Status: MONITORING
```

### fboss2 show agent ssl

Show Agent SSL information

```text
Usage: fboss2 show agent ssl [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
```

Displays the agent's Thrift server SSL/TLS policy (e.g. whether encrypted clients are required). Use it to confirm secure-transport configuration.

```text
Secure Thrift server SSL config: REQUIRED (allow encrypted clients only)
```

### fboss2 show bgp version

Show BGP version

```text
Usage: fboss2 show bgp version [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
```

Not yet documented.

### fboss2 show config history agent

Show history of changes to the current Agent config

```text
Usage: fboss2 show config history agent [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
```

Not yet documented.

### fboss2 show config running agent

Show Agent running config

```text
Usage: fboss2 show config running agent [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
```

Not yet documented.

### fboss2 show example

Example command help message

```text
Usage: fboss2 show example [OPTIONS] [ports...]

Positionals:
  ports TEXT ...              Port(s)

Options:
  -h,--help                   Print this help message and exit
```

Not yet documented.

### fboss2 show fb303-counters

Show raw fb303 counters from a FBOSS service

```text
Usage: fboss2 show fb303-counters [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
  --service TEXT=agent        Service to query. One of agent, fsdb, qsfp, led, sensor, data_corral, fan, rackmon, platform_manager, bgp. The platform services expose counters only when built internally; agent, qsfp, fsdb and bgp work in either build.
  --regex TEXT                Return only counters whose name contains a match for this regex, filtered server side. Searches rather than full-matches, so a bare substring like 'link_state\.flap' works; anchor with ^ and $ for an exact name. Empty returns every counter.
```

Dumps raw fb303 counters from a FBOSS service, unlike the curated per-object views such as `show interface counters`. Select the process with --service (agent, fsdb, qsfp, led, sensor, data_corral, fan, rackmon, platform_manager, bgp) and narrow the result with --regex, which is applied on the switch so it does not serialize its whole counter set. With --service agent on a multi-switch platform the ASIC counters live in the HwAgent processes rather than SwAgent, so those are collected too and each row is labelled with the process it came from. Note the platform services expose counters only in internal builds.

```text
 Source    Counter                                   Value
---------------------------------------------------------------
 swagent   eth1/1/1.link_state.flap.sum              3
 swagent   eth1/1/1.link_state.flap.sum.60           0
 hwagent0  eth1/1/1.fec_uncorrectable_errors.sum     41
 hwagent0  eth1/1/1.fec_uncorrectable_errors.sum.60  0
```

### fboss2 show fsdb publishers

Show fsdb publishers

```text
Usage: fboss2 show fsdb publishers [OPTIONS] [fsdb_client_id...]

Positionals:
  fsdb_client_id TEXT ...     Client ID representing fsdb publishers/subscribers IDs e.g.
                              'agent'


Options:
  -h,--help                   Print this help message and exit
```

Displays the publishers currently writing to FSDB: each publisher's ID, publish type (PATH/PATCH), the raw path, and whether it's stats (vs state). Use it to see who is producing FSDB data.

```text
 Publishers Id  Type   Raw Path      isStats
--------------------------------------------------
 agent          PATH   agent         1
 agent          PATCH  agent         0
 bgpd           PATCH  bgp           0
 qsfp_service   PATH   qsfp_service  1
```

### fboss2 show fsdb state

Show fsdb operational state

```text
Usage: fboss2 show fsdb state [OPTIONS] fsdb_path

Positionals:
  fsdb_path TEXT:FSDB path REQUIRED
                              Path in fsdb model, delimited and prefixed by slashes (/). Slashes inside keys like port name
                              need to be escaped (eth2/1/1 -> eth2\/1\/1). Ex:
                                stats path - "/agent/hwPortStats/eth2\/1\/1" -- Note the quotes, otherwise the shell will drop the escape (can double escape without quotes)
                                state path - /agent/switchState


Options:
  -h,--help                   Print this help message and exit
```

Displays the FSDB operational STATE subtree at a given path as JSON, followed by the last confirmed/published/served timestamps. Requires a path argument (e.g. /agent/switchState/portMaps). Use it to inspect published operational state.

```text
{"id=0":{"1":{"portId":1,"portName":"eth1/2/1","portDescription":"neighbor peer001 on eth1/2/1","portState":"ENABLED","portOperState":true,"ingressVlan":2003,"portSpeed":"FOURHUNDREDG","portProfileID":"PROFILE_400G_4_PAM4_RS544X2N_OPTICAL","maxFrameSize":9412}}}
```

### fboss2 show fsdb stats

Show fsdb operational stats

```text
Usage: fboss2 show fsdb stats [OPTIONS] fsdb_path

Positionals:
  fsdb_path TEXT:FSDB path REQUIRED
                              Path in fsdb model, delimited and prefixed by slashes (/). Slashes inside keys like port name
                              need to be escaped (eth2/1/1 -> eth2\/1\/1). Ex:
                                stats path - "/agent/hwPortStats/eth2\/1\/1" -- Note the quotes, otherwise the shell will drop the escape (can double escape without quotes)
                                state path - /agent/switchState


Options:
  -h,--help                   Print this help message and exit
```

Displays the FSDB operational STATS subtree at a given path as JSON, followed by the last confirmed/published/served timestamps. Requires a path argument (e.g. /agent/hwPortStats). Use it to inspect published operational counters.

```text
{"eth1/9/5":{"inBytes_":68170756313545,"inUnicastPkts_":5554033497,"inDiscards_":2072237,"inErrors_":0,"outBytes_":92028875630243,"outUnicastPkts_":24526576207,"outDiscards_":0,"outErrors_":0,"fecCorrectableErrors":1531898813,"fecUncorrectableErrors":24,"portName_":"eth1/9/5","logicalPortId":53}}
```

### fboss2 show fsdb subscribers

Show fsdb subscribers

```text
Usage: fboss2 show fsdb subscribers [OPTIONS] [fsdb_client_id...] [SUBCOMMAND]

Positionals:
  fsdb_client_id TEXT ...     Client ID representing fsdb publishers/subscribers IDs e.g.
                              'agent'


Options:
  -h,--help                   Print this help message and exit
```

Displays the clients currently subscribed to FSDB: each subscriber's ID, subscription type (PATH/PATCH/DELTA), the raw path, whether it's a stats (vs state) subscription, when it subscribed, and its queue watermark. Use it to see who is consuming FSDB data.

```text
 Subscribers Id       Type   Raw Path                         isStats  Serve Interval  Subscribed Since     QueueWatermark
-----------------------------------------------------------------------------------------------------------------------------------
 bgpd                 PATCH  agent/switchState/interfaceMaps  0        default         2023-11-14 22:13:20  0
 fan_service          PATH   qsfp_service/state/tcvrStates    0        default         2023-11-14 22:13:20  1
 telemetry_collector  PATH   agent/hwPortStats                1        2s              2023-11-14 22:13:20  0
```

### fboss2 show fsdb subscribers history

Show recently ended fsdb subscriptions

```text
Usage: fboss2 show fsdb subscribers history [OPTIONS] [fsdb_client_id...]

Positionals:
  fsdb_client_id TEXT ...     Client ID representing fsdb publishers/subscribers IDs e.g.
                              'agent'


Options:
  -h,--help                   Print this help message and exit
```

Displays the subscriptions that recently ended on FSDB, newest first: when each ended, the subscriber ID, subscription UID, client address, type, whether it was a stats or state subscription, why it ended (with the FSDB error code if any), how long it lasted, how many updates it was served, and how long before the end the last update was written. Optional arguments keep only subscribers whose ID contains one of them. Use it to find out why and when a subscriber disconnected.

```text
 Ended At             Subscriber Id        UID  Peer                 Type   Stats/State  Reason                                 Duration  Updates Served  Last Write Age
------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------
 2023-11-14 23:13:20  bgpd                 42   [::1]:54321          PATCH  state        client_cancelled                       3600s     1200            0.5s
 2023-11-14 22:14:20  telemetry_collector  7    [2001:db8::1]:41234  PATCH  stats        publishers_gone (ALL_PUBLISHERS_GONE)  60s       --              --
```

### fboss2 show hw-agent

Show HwAgent Status

```text
Usage: fboss2 show hw-agent [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
```

Displays each HwAgent's synchronization state with the SwSwitch: switch index and ID, overall state, and per-channel in-sync status with events sent/received (Link, Stats, Fdb, RxPkt, TxPkt, SwitchReachability). Use it to check HwAgent sync health in multi-switch mode.

```text
Output Format: <InSync/OutofSync - [Y]es/[N]o  | No. of Events sent | No. of Events received>
 SwitchIndex  SwitchId  State       Link       Stats          Fdb    RxPkt                TxPkt                SwitchReachability
--------------------------------------------------------------------------------------------------------------------------------------------
 0            0         CONFIGURED  Y|140|140  Y|48480|48480  Y|0|0  Y|24922839|24922839  Y|25316355|25316355  Y|0|0
```

### fboss2 show hw-object

Show HW Objects

```text
Usage: fboss2 show hw-object [OPTIONS] [hw_object_type...] [SUBCOMMAND]

Positionals:
  hw_object_type TEXT ...     Hardware (HW) object type(s)

Options:
  -h,--help                   Print this help message and exit
```

Displays the raw SAI hardware-object state for a given object type. Requires an object-type argument, one of: PORT, LAG, VIRTUAL_ROUTER, NEXT_HOP, NEXT_HOP_GROUP, ROUTER_INTERFACE, CPU_TRAP, HASH, MIRROR, QOS_MAP, QUEUE, SCHEDULER, L2_ENTRY, NEIGHBOR_ENTRY, ROUTE_ENTRY, VLAN, BRIDGE, BUFFER, ACL, DEBUG_COUNTER, TELEMETRY, LABEL_ENTRY, MACSEC, SAI_MANAGED_OBJECTS, IPTUNNEL, SYSTEM_PORT, FIRMWARE, SRV6, NEXT_HOP_GROUP_MEMBER, SAMPLE_PACKET, MY_MAC (the HwObjectType enum). The output format is specific to each object type. Use it for low-level SAI/ASIC debugging.

```text
Object type: port
PortSaiId(4294967646): (HwLaneList: [509, 510, 511, 512], Speed: 400000, AdminState: true, FecMode: 1, PortLoopbackMode: 0, MediaType: 4, GlobalFlowControlMode: 0, PortVlanId: 2128, Mtu: 9412, PrbsConfig: 0, PtpMode: 1, FdrEnable: true, ...)
PortSaiId(4294967645): (HwLaneList: [505, 506, 507, 508], Speed: 400000, AdminState: true, FecMode: 1, PortLoopbackMode: 0, MediaType: 4, GlobalFlowControlMode: 0, PortVlanId: 2127, Mtu: 9412, PrbsConfig: 0, PtpMode: 1, FdrEnable: true, ...)
```

### fboss2 show hw-object uncached

Query hardware directly instead of cache

```text
Usage: fboss2 show hw-object uncached [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
```

Displays the raw SAI hardware-object state for a given object type, read directly from the ASIC instead of the agent's cached copy. Requires an object-type argument (the same set as `show hw-object`); note the object type is given before `uncached`, e.g. `show hw-object PORT uncached`. Use it when the cached hardware-object state is suspected to be stale.

```text
Object type: port
PortSaiId(4294967399): (HwLaneList: [185, 186], Speed: 50000, AdminState: true, FecMode: 1, PortLoopbackMode: 0, MediaType: 3, GlobalFlowControlMode: 0, PortVlanId: 2000, Mtu: 9412, PrbsPolynomial: 31, PrbsConfig: 0, PtpMode: 1, InterFrameGap: 96, LinkTrainingEnable: false, FdrEnable: false, ...)
PortSaiId(4294967303): (HwLaneList: [27, 28], Speed: 50000, AdminState: true, FecMode: 1, PortLoopbackMode: 0, MediaType: 3, GlobalFlowControlMode: 0, PortVlanId: 2000, Mtu: 9412, PrbsPolynomial: 31, PrbsConfig: 0, PtpMode: 1, InterFrameGap: 96, LinkTrainingEnable: false, FdrEnable: false, ...)

Object type: port-serdes
PortSerdesSaiId(6755773103210496): (PortId: 4294967320, Preemphasis: [4294967282, 4294967282], IDriver: [4294967295, 4294967295], TxFirPre1: [4294967282, 4294967282], TxFirPre2: [0, 0], TxFirMain: [109, 109], TxFirPost1: [4294967292, 4294967292], TxFirPost2: [0, 0], TxFirPost3: [0, 0], ...)
```

### fboss2 show reboot-history

Show the switch's reboot history and causes

```text
Usage: fboss2 show reboot-history [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
```

Displays the local switch's reboot history, newest boot first: each boot's start time, how long it ran, its kernel, and the cause reboot_cause_finder recorded, or Unexplained, Inconclusive or Interrupted when it found none. Use it to see why a switch rebooted. Runs on the switch itself, not with --host.

```text
 Boot Time                Up For   Kernel                            Cause
----------------------------------------------------------------------------------------------
 2026-10-15 18:34:50 UTC  -        6.4.3-0_fbk15_2630_gf27365f948db  X86 Reboot Command
 2026-10-15 01:02:20 UTC  17h 32m  6.4.3-0_fbk15_2630_gf27365f948db  ChassisResetFromBmc
 2026-10-13 18:04:50 UTC  1d 6h    6.4.3-0_fbk15_2630_gf27365f948db  Unexplained
 2026-10-12 18:21:30 UTC  23h 43m  6.4.3-0_fbk15_2630_gf27365f948db  Inconclusive
 2026-10-11 18:44:50 UTC  23h 36m  6.4.3-0_fbk15_2630_gf27365f948db  Interrupted
```

### fboss2 show sdk agent

Get Agent SDK state

```text
Usage: fboss2 show sdk agent [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
```

Not yet documented.

### fboss2 show sdk dump

Get QSFP SDK state (NOTE: this only dumps qsfp sdk state)

```text
Usage: fboss2 show sdk dump [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
```

Not yet documented.

### fboss2 show version

Show the local FBOSS distro image version summary

```text
Usage: fboss2 show version [OPTIONS] [SUBCOMMAND]

Options:
  -h,--help                   Print this help message and exit
```

Not yet documented.

### fboss2 show version detail

Show the complete FBOSS distro image version record

```text
Usage: fboss2 show version detail [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
```

Not yet documented.

## Other commands

### bounce

#### fboss2 bounce interface

Shut/No-Shut Interface

```text
Usage: fboss2 bounce interface [OPTIONS] [ports...]

Positionals:
  ports TEXT ...              Port(s)

Options:
  -h,--help                   Print this help message and exit
  -y,--yes                    Skip the Safer Human Touch confirmation prompt. Use only when you have read the warning and accept the risk.
```

### clear

#### fboss2 clear arp

Clear ARP information

```text
Usage: fboss2 clear arp [OPTIONS] [cidrNetwork...]

Positionals:
  cidrNetwork TEXT ...        CIDR network in the form <ip>/<mask>

Options:
  -h,--help                   Print this help message and exit
```

#### fboss2 clear interface

Clear Interface Information

```text
Usage: fboss2 clear interface [OPTIONS] [ports...] [SUBCOMMAND]

Positionals:
  ports TEXT ...              Port(s)

Options:
  -h,--help                   Print this help message and exit
```

#### fboss2 clear interface counters

Clear Interface Counters

```text
Usage: fboss2 clear interface counters [OPTIONS] [SUBCOMMAND]

Options:
  -h,--help                   Print this help message and exit
```

#### fboss2 clear interface counters phy

Clear Interface Phy Counters

```text
Usage: fboss2 clear interface counters phy [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
```

#### fboss2 clear interface prbs

Clear PRBS Information

```text
Usage: fboss2 clear interface prbs [OPTIONS] [component...] [SUBCOMMAND]

Positionals:
  component TEXT ...          name(s) of PRBS component, one or multiple of asic/xphy_system/xphy_line/transceiver_system/transceiver_line

Options:
  -h,--help                   Print this help message and exit
```

#### fboss2 clear interface prbs stats

Clear PRBS stats

```text
Usage: fboss2 clear interface prbs stats [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
```

#### fboss2 clear ndp

Clear NDP information

```text
Usage: fboss2 clear ndp [OPTIONS] [cidrNetwork...]

Positionals:
  cidrNetwork TEXT ...        CIDR network in the form <ip>/<mask>

Options:
  -h,--help                   Print this help message and exit
```

### get

#### fboss2 get pcap

Get Packet Capture

```text
Usage: fboss2 get pcap [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
  --name TEXT                 Name to identify packet capture
```

### reload

#### fboss2 reload config agent

Reload the agent config

```text
Usage: fboss2 reload config agent [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
```

### set

#### fboss2 set interface

Set Interface information

```text
Usage: fboss2 set interface [OPTIONS] [ports...] [SUBCOMMAND]

Positionals:
  ports TEXT ...              Port(s)

Options:
  -h,--help                   Print this help message and exit
```

#### fboss2 set interface admin-state

Set XPHY admin state: &lt;xphy_system|xphy_line&gt; &lt;enable|disable&gt;

```text
Usage: fboss2 set interface admin-state [OPTIONS] [admin_state_args...]

Positionals:
  admin_state_args TEXT ...   <xphy_system|xphy_line> <enable|disable>

Options:
  -h,--help                   Print this help message and exit
  -y,--yes                    Skip the Safer Human Touch confirmation prompt. Use only when you have read the warning and accept the risk.
```

#### fboss2 set interface loopback

Set loopback mode: &lt;component&gt; &lt;enable|disable&gt;

```text
Usage: fboss2 set interface loopback [OPTIONS] [loopback_args...]

Positionals:
  loopback_args TEXT ...      <asic|xphy_system|xphy_line|transceiver_system|transceiver_line> [input|output] <enable|disable>. input/output selects the CMIS loopback on that side (transceiver only; default input)

Options:
  -h,--help                   Print this help message and exit
```

#### fboss2 set interface prbs

Set PRBS properties

```text
Usage: fboss2 set interface prbs [OPTIONS] [component...] [SUBCOMMAND]

Positionals:
  component TEXT ...          name(s) of PRBS component, one or multiple of asic/xphy_system/xphy_line/transceiver_system/transceiver_line

Options:
  -h,--help                   Print this help message and exit
```

#### fboss2 set interface prbs state

Set PRBS state

```text
Usage: fboss2 set interface prbs state [OPTIONS] [state...]

Positionals:
  state TEXT ...              PRBS state to set - some examples
                              'off' -> Disables PRBS on both generator and checker
                              'off generator checker' -> Disables PRBS on both generator and checker
                              'off generator' -> Disables PRBS on the generator only
                              'off checker' -> Disables PRBS on the checker only
                              'prbs31 generator' -> Enables PRBS31 only on the generator
                              'prbs31q generator checker' -> Enables PRBS31Q on both generator and checker


Options:
  -h,--help                   Print this help message and exit
```

#### fboss2 set port

Set Port information

```text
Usage: fboss2 set port [OPTIONS] [ports...] [SUBCOMMAND]

Positionals:
  ports TEXT ...              Port(s)

Options:
  -h,--help                   Print this help message and exit
```

#### fboss2 set port state

Set Port state

```text
Usage: fboss2 set port state [OPTIONS] [state...]

Positionals:
  state TEXT ...              Port state to set - some examples
                              'enable' -> Enables port
                              'disable' -> Disables port


Options:
  -h,--help                   Print this help message and exit
  -y,--yes                    Skip the Safer Human Touch confirmation prompt. Use only when you have read the warning and accept the risk.
```

#### fboss2 set sdk

Set SDK information

```text
Usage: fboss2 set sdk [OPTIONS] [SUBCOMMAND]

Options:
  -h,--help                   Print this help message and exit
```

#### fboss2 set sdk reg-dump

Enable or disable the SDK dumping register/state logs to disk

```text
Usage: fboss2 set sdk reg-dump [OPTIONS] [state...]

Positionals:
  state TEXT ...              Whether the SDK dumps register/state logs to disk: 'enable' or 'disable'.

Options:
  -h,--help                   Print this help message and exit
```

#### fboss2 set transceiver

Set Transceiver properties

```text
Usage: fboss2 set transceiver [OPTIONS] [ports...] [SUBCOMMAND]

Positionals:
  ports TEXT ...              Port(s)

Options:
  -h,--help                   Print this help message and exit
```

#### fboss2 set transceiver loopback

Set transceiver loopback mode

```text
Usage: fboss2 set transceiver loopback [OPTIONS] [loopback_args...]

Positionals:
  loopback_args TEXT ...      <system|line> [input|output] <enable|disable>, or 'disable' to disable all modes. system = host side, line = media side; input/output selects the CMIS loopback on that side (default input)

Options:
  -h,--help                   Print this help message and exit
```

### start

#### fboss2 start pcap

Start Packet Capture

```text
Usage: fboss2 start pcap [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
  --name TEXT                 Name to identify packet capture
  --max TEXT                  Max number of packets to capture
  --direction TEXT            Direction of packets (txonly, rxonly, txrx)
```

#### fboss2 start port

Start Port event

```text
Usage: fboss2 start port [OPTIONS] [ports...] [SUBCOMMAND]

Positionals:
  ports TEXT ...              Port(s)

Options:
  -h,--help                   Print this help message and exit
```

#### fboss2 start port cable-length-measurement

Trigger cable length measurement

```text
Usage: fboss2 start port cable-length-measurement [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
```

### stop

#### fboss2 stop pcap

Stop Packet Capture

```text
Usage: fboss2 stop pcap [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
  --name TEXT                 Name to identify packet capture
```

### stream

#### fboss2 stream fsdb state

Stream fsdb operational state

```text
Usage: fboss2 stream fsdb state [OPTIONS] fsdb_path

Positionals:
  fsdb_path TEXT:FSDB path REQUIRED
                              Path in fsdb model, delimited and prefixed by slashes (/). Slashes inside keys like port name
                              need to be escaped (eth2/1/1 -> eth2\/1\/1). Ex:
                                stats path - "/agent/hwPortStats/eth2\/1\/1" -- Note the quotes, otherwise the shell will drop the escape (can double escape without quotes)
                                state path - /agent/switchState


Options:
  -h,--help                   Print this help message and exit
```

#### fboss2 stream fsdb stats

Stream fsdb operational stats

```text
Usage: fboss2 stream fsdb stats [OPTIONS] fsdb_path

Positionals:
  fsdb_path TEXT:FSDB path REQUIRED
                              Path in fsdb model, delimited and prefixed by slashes (/). Slashes inside keys like port name
                              need to be escaped (eth2/1/1 -> eth2\/1\/1). Ex:
                                stats path - "/agent/hwPortStats/eth2\/1\/1" -- Note the quotes, otherwise the shell will drop the escape (can double escape without quotes)
                                state path - /agent/switchState


Options:
  -h,--help                   Print this help message and exit
```
