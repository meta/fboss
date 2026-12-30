package "facebook.com/fboss/cli"

namespace cpp2 facebook.fboss.cli

struct ShowInterfaceIpv6NdpModel {
  1: list<InterfaceIpv6NdpEntry> interfaces;
}

/*
 * The router advertisement settings of one interface, as the agent's switch
 * state holds them. Fields 4-10 are the switch_config.NdpConfig fields of the
 * same name.
 */
struct InterfaceIpv6NdpEntry {
  1: string name;
  2: i32 interfaceId;
  3: optional i32 vlanId;
  4: i32 routerAdvertisementSeconds;
  5: i32 curHopLimit;
  6: i32 routerLifetime;
  7: i32 prefixValidLifetimeSeconds;
  8: i32 prefixPreferredLifetimeSeconds;
  9: bool routerAdvertisementManagedBit;
  10: bool routerAdvertisementOtherBit;
  // Source address of the RAs: NdpConfig.routerAddress when set, otherwise
  // the link-local address of the interface MAC.
  11: string routerAddress;
  12: bool routerAddressConfigured;
  // Every IPv6 subnet of the interface except /128s, in the order the RAs
  // list them.
  13: list<Ipv6NdpPrefixEntry> prefixes;
}

/*
 * The values the agent sends for one prefix: every prefix is advertised,
 * on-link and autonomous, with the interface lifetimes.
 */
struct Ipv6NdpPrefixEntry {
  1: string prefix;
  // false: the prefix is left out of the RAs.
  2: bool advertise;
  3: bool onLink;
  4: bool autonomous;
  5: i32 validLifetimeSeconds;
  6: i32 preferredLifetimeSeconds;
}
