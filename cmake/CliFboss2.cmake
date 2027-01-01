# CMake to build libraries and binaries in fboss/cli/fboss2

# In general, libraries and binaries in fboss/foo/bar are built by
# cmake/FooBar.cmake

add_library(cli_metadata)
thrift_generate(
  cli_metadata
  fboss/cli/fboss2/cli_metadata.thrift
  LANGUAGE cpp2
  OPTIONS
    json
  INCLUDE_DIRECTORIES
    ${PROJECT_SOURCE_DIR}
    ${THRIFT_INCLUDE_DIR}
)
target_include_directories(cli_metadata PUBLIC ${PROJECT_BINARY_DIR})

add_library(cli_model)
thrift_generate(
  cli_model
  fboss/cli/fboss2/cli.thrift
  LANGUAGE cpp2
  OPTIONS
    json
  INCLUDE_DIRECTORIES
    ${PROJECT_SOURCE_DIR}
    ${THRIFT_INCLUDE_DIR}
)
target_include_directories(cli_model PUBLIC ${PROJECT_BINARY_DIR})

add_library(show_acl_model)
thrift_generate(
  show_acl_model
  fboss/cli/fboss2/commands/show/acl/model.thrift
  LANGUAGE cpp2
  OPTIONS
    json
  INCLUDE_DIRECTORIES
    ${PROJECT_SOURCE_DIR}
    ${THRIFT_INCLUDE_DIR}
)
target_include_directories(show_acl_model PUBLIC ${PROJECT_BINARY_DIR})

add_library(show_agent_model)
thrift_generate(
  show_agent_model
  fboss/cli/fboss2/commands/show/agent/model.thrift
  LANGUAGE cpp2
  OPTIONS
    json
  INCLUDE_DIRECTORIES
    ${PROJECT_SOURCE_DIR}
    ${THRIFT_INCLUDE_DIR}
)
target_include_directories(show_agent_model PUBLIC ${PROJECT_BINARY_DIR})

add_library(show_arp_model)
thrift_generate(
  show_arp_model
  fboss/cli/fboss2/commands/show/arp/model.thrift
  LANGUAGE cpp2
  OPTIONS
    json
  INCLUDE_DIRECTORIES
    ${PROJECT_SOURCE_DIR}
    ${THRIFT_INCLUDE_DIR}
)
target_include_directories(show_arp_model PUBLIC ${PROJECT_BINARY_DIR})

add_library(show_example_model)
thrift_generate(
  show_example_model
  fboss/cli/fboss2/commands/show/example/model.thrift
  LANGUAGE cpp2
  OPTIONS
    json
  INCLUDE_DIRECTORIES
    ${PROJECT_SOURCE_DIR}
    ${THRIFT_INCLUDE_DIR}
)
target_include_directories(show_example_model PUBLIC ${PROJECT_BINARY_DIR})

add_library(show_flowlet_model)
thrift_generate(
  show_flowlet_model
  fboss/cli/fboss2/commands/show/flowlet/model.thrift
  LANGUAGE cpp2
  OPTIONS
    json
  INCLUDE_DIRECTORIES
    ${PROJECT_SOURCE_DIR}
    ${THRIFT_INCLUDE_DIR}
)
target_include_directories(show_flowlet_model PUBLIC ${PROJECT_BINARY_DIR})

add_library(show_dsf_subcription_model)
thrift_generate(
  show_dsf_subcription_model
  fboss/cli/fboss2/commands/show/dsf/subscription/model.thrift
  LANGUAGE cpp2
  OPTIONS
    json
  INCLUDE_DIRECTORIES
    ${PROJECT_SOURCE_DIR}
    ${THRIFT_INCLUDE_DIR}
)
target_include_directories(show_dsf_subcription_model
  PUBLIC ${PROJECT_BINARY_DIR}
)

add_library(show_dsfnodes_model)
thrift_generate(
  show_dsfnodes_model
  fboss/cli/fboss2/commands/show/dsfnodes/model.thrift
  LANGUAGE cpp2
  OPTIONS
    json
  INCLUDE_DIRECTORIES
    ${PROJECT_SOURCE_DIR}
    ${THRIFT_INCLUDE_DIR}
)
target_include_directories(show_dsfnodes_model PUBLIC ${PROJECT_BINARY_DIR})

add_library(show_fabric_model)
thrift_generate(
  show_fabric_model
  fboss/cli/fboss2/commands/show/fabric/model.thrift
  LANGUAGE cpp2
  OPTIONS
    json
  INCLUDE_DIRECTORIES
    ${PROJECT_SOURCE_DIR}
    ${THRIFT_INCLUDE_DIR}
)
target_include_directories(show_fabric_model PUBLIC ${PROJECT_BINARY_DIR})

add_library(show_fabric_reachability_model)
thrift_generate(
  show_fabric_reachability_model
  fboss/cli/fboss2/commands/show/fabric/reachability/model.thrift
  LANGUAGE cpp2
  OPTIONS
    json
  INCLUDE_DIRECTORIES
    ${PROJECT_SOURCE_DIR}
    ${THRIFT_INCLUDE_DIR}
)
target_include_directories(show_fabric_reachability_model
  PUBLIC ${PROJECT_BINARY_DIR}
)


add_library(show_fabric_inputbalance_model)
thrift_generate(
  show_fabric_inputbalance_model
  fboss/cli/fboss2/commands/show/fabric/inputbalance/model.thrift
  LANGUAGE cpp2
  OPTIONS
    json
  INCLUDE_DIRECTORIES
    ${PROJECT_SOURCE_DIR}
    ${THRIFT_INCLUDE_DIR}
)
target_include_directories(show_fabric_inputbalance_model
  PUBLIC ${PROJECT_BINARY_DIR}
)

add_library(show_fabric_monitoring_model)
thrift_generate(
  show_fabric_monitoring_model
  fboss/cli/fboss2/commands/show/fabric/monitoring/model.thrift
  LANGUAGE cpp2
  OPTIONS
    json
  INCLUDE_DIRECTORIES
    ${PROJECT_SOURCE_DIR}
    ${THRIFT_INCLUDE_DIR}
)
target_include_directories(show_fabric_monitoring_model
  PUBLIC ${PROJECT_BINARY_DIR}
)

add_library(show_hardware_model)
thrift_generate(
  show_hardware_model
  fboss/cli/fboss2/commands/show/hardware/model.thrift
  LANGUAGE cpp2
  OPTIONS
    json
  INCLUDE_DIRECTORIES
    ${PROJECT_SOURCE_DIR}
    ${THRIFT_INCLUDE_DIR}
)
target_include_directories(show_hardware_model PUBLIC ${PROJECT_BINARY_DIR})

add_library(show_host_model)
thrift_generate(
  show_host_model
  fboss/cli/fboss2/commands/show/host/model.thrift
  LANGUAGE cpp2
  OPTIONS
    json
  INCLUDE_DIRECTORIES
    ${PROJECT_SOURCE_DIR}
    ${THRIFT_INCLUDE_DIR}
)
target_include_directories(show_host_model PUBLIC ${PROJECT_BINARY_DIR})

add_library(show_lldp_model)
thrift_generate(
  show_lldp_model
  fboss/cli/fboss2/commands/show/lldp/model.thrift
  LANGUAGE cpp2
  OPTIONS
    json
  INCLUDE_DIRECTORIES
    ${PROJECT_SOURCE_DIR}
    ${THRIFT_INCLUDE_DIR}
)
target_include_directories(show_lldp_model PUBLIC ${PROJECT_BINARY_DIR})

add_library(show_mirror_model)
thrift_generate(
  show_mirror_model
  fboss/cli/fboss2/commands/show/mirror/model.thrift
  LANGUAGE cpp2
  OPTIONS
    json
  INCLUDE_DIRECTORIES
    ${PROJECT_SOURCE_DIR}
    ${THRIFT_INCLUDE_DIR}
)
target_include_directories(show_mirror_model PUBLIC ${PROJECT_BINARY_DIR})

add_library(show_mymac_model)
thrift_generate(
  show_mymac_model
  fboss/cli/fboss2/commands/show/mymac/model.thrift
  LANGUAGE cpp2
  OPTIONS
    json
  INCLUDE_DIRECTORIES
    ${PROJECT_SOURCE_DIR}
    ${THRIFT_INCLUDE_DIR}
)
target_include_directories(show_mymac_model PUBLIC ${PROJECT_BINARY_DIR})

add_library(show_mysid_model)
thrift_generate(
  show_mysid_model
  fboss/cli/fboss2/commands/show/mysid/model.thrift
  LANGUAGE cpp2
  OPTIONS
    json
  INCLUDE_DIRECTORIES
    ${PROJECT_SOURCE_DIR}
    ${THRIFT_INCLUDE_DIR}
)
target_include_directories(show_mysid_model PUBLIC ${PROJECT_BINARY_DIR})

add_library(show_nexthopgroups_model)
thrift_generate(
  show_nexthopgroups_model
  fboss/cli/fboss2/commands/show/nexthopgroups/model.thrift
  LANGUAGE cpp2
  OPTIONS
    json
  INCLUDE_DIRECTORIES
    ${PROJECT_SOURCE_DIR}
    ${THRIFT_INCLUDE_DIR}
)
target_include_directories(show_nexthopgroups_model
  PUBLIC ${PROJECT_BINARY_DIR}
)

add_library(show_pbr_model)
thrift_generate(
  show_pbr_model
  fboss/cli/fboss2/commands/show/pbr/model.thrift
  LANGUAGE cpp2
  OPTIONS
    json
  INCLUDE_DIRECTORIES
    ${PROJECT_SOURCE_DIR}
    ${THRIFT_INCLUDE_DIR}
)
target_include_directories(show_pbr_model PUBLIC ${PROJECT_BINARY_DIR})

add_library(show_ndp_model)
thrift_generate(
  show_ndp_model
  fboss/cli/fboss2/commands/show/ndp/model.thrift
  LANGUAGE cpp2
  OPTIONS
    json
  INCLUDE_DIRECTORIES
    ${PROJECT_SOURCE_DIR}
    ${THRIFT_INCLUDE_DIR}
)
target_include_directories(show_ndp_model PUBLIC ${PROJECT_BINARY_DIR})

add_library(show_port_model)
thrift_generate(
  show_port_model
  fboss/cli/fboss2/commands/show/port/model.thrift
  LANGUAGE cpp2
  OPTIONS
    json
  INCLUDE_DIRECTORIES
    ${PROJECT_SOURCE_DIR}
    ${THRIFT_INCLUDE_DIR}
)
target_include_directories(show_port_model PUBLIC ${PROJECT_BINARY_DIR})

add_library(show_product_model)
thrift_generate(
  show_product_model
  fboss/cli/fboss2/commands/show/product/model.thrift
  LANGUAGE cpp2
  OPTIONS
    json
  INCLUDE_DIRECTORIES
    ${PROJECT_SOURCE_DIR}
    ${THRIFT_INCLUDE_DIR}
)
target_include_directories(show_product_model PUBLIC ${PROJECT_BINARY_DIR})

thrift_add_library(
  show_reboot_history_model
  fboss/cli/fboss2/commands/show/reboot_history/model.thrift
  LANGUAGE cpp2
  OPTIONS
    json
  DEPENDS
    reboot_cause_config_cpp2
)

add_library(show_aggregateport_model)
thrift_generate(
  show_aggregateport_model
  fboss/cli/fboss2/commands/show/aggregateport/model.thrift
  LANGUAGE cpp2
  OPTIONS
    json
  INCLUDE_DIRECTORIES
    ${PROJECT_SOURCE_DIR}
    ${THRIFT_INCLUDE_DIR}
)
target_include_directories(show_aggregateport_model
  PUBLIC ${PROJECT_BINARY_DIR}
)

add_library(show_systemport_model)
thrift_generate(
  show_systemport_model
  fboss/cli/fboss2/commands/show/systemport/model.thrift
  LANGUAGE cpp2
  OPTIONS
    json
  INCLUDE_DIRECTORIES
    ${PROJECT_SOURCE_DIR}
    ${THRIFT_INCLUDE_DIR}
)
target_include_directories(show_systemport_model PUBLIC ${PROJECT_BINARY_DIR})

add_library(show_cpuport_model)
thrift_generate(
  show_cpuport_model
  fboss/cli/fboss2/commands/show/cpuport/model.thrift
  LANGUAGE cpp2
  OPTIONS
    json
  INCLUDE_DIRECTORIES
    ${PROJECT_SOURCE_DIR}
    ${THRIFT_INCLUDE_DIR}
)
target_include_directories(show_cpuport_model PUBLIC ${PROJECT_BINARY_DIR})

add_library(show_fb303counters_model)
thrift_generate(
  show_fb303counters_model
  fboss/cli/fboss2/commands/show/fb303counters/model.thrift
  LANGUAGE cpp2
  OPTIONS
    json
  INCLUDE_DIRECTORIES
    ${PROJECT_SOURCE_DIR}
    ${THRIFT_INCLUDE_DIR}
)
target_include_directories(show_fb303counters_model
  PUBLIC ${PROJECT_BINARY_DIR}
)

add_library(show_hwagent_status_model)
thrift_generate(
  show_hwagent_status_model
  fboss/cli/fboss2/commands/show/hwagent/model.thrift
  LANGUAGE cpp2
  OPTIONS
    json
  INCLUDE_DIRECTORIES
    ${PROJECT_SOURCE_DIR}
    ${THRIFT_INCLUDE_DIR}
)
target_include_directories(show_hwagent_status_model
  PUBLIC ${PROJECT_BINARY_DIR}
)

thrift_add_library(
  show_transceiver_model
  fboss/cli/fboss2/commands/show/transceiver/model.thrift
  LANGUAGE cpp2
  OPTIONS
    json
  DEPENDS
    transceiver_cpp2
)

thrift_add_library(
  show_interface_transceiver_model
  fboss/cli/fboss2/commands/show/interface/transceiver/model.thrift
  LANGUAGE cpp2
  OPTIONS
    json
  DEPENDS
    transceiver_cpp2
)

thrift_add_library(
  show_interface_transceiver_capabilities_model
  fboss/cli/fboss2/commands/show/interface/transceiver/capabilities/model.thrift
  LANGUAGE cpp2
  OPTIONS
    json
  DEPENDS
    transceiver_cpp2
)

thrift_add_library(
  show_teflow_model
  fboss/cli/fboss2/commands/show/teflow/model.thrift
  LANGUAGE cpp2
  OPTIONS
    json
  DEPENDS
    show_route_model
)

thrift_add_library(
  show_interface_model
  fboss/cli/fboss2/commands/show/interface/model.thrift
  LANGUAGE cpp2
  OPTIONS
    json
  DEPENDS
    switch_config_cpp2
)

thrift_add_library(
  show_interface_ipv6_ndp
  fboss/cli/fboss2/commands/show/interface/ipv6/ndp/model.thrift
  LANGUAGE cpp2
  OPTIONS
    json
)

add_library(show_interface_flaps)
thrift_generate(
  show_interface_flaps
  fboss/cli/fboss2/commands/show/interface/flaps/model.thrift
  LANGUAGE cpp2
  OPTIONS
    json
  INCLUDE_DIRECTORIES
    ${PROJECT_SOURCE_DIR}
    ${THRIFT_INCLUDE_DIR}
)
target_include_directories(show_interface_flaps PUBLIC ${PROJECT_BINARY_DIR})

add_library(show_interface_errors)
thrift_generate(
  show_interface_errors
  fboss/cli/fboss2/commands/show/interface/errors/model.thrift
  LANGUAGE cpp2
  OPTIONS
    json
  INCLUDE_DIRECTORIES
    ${PROJECT_SOURCE_DIR}
    ${THRIFT_INCLUDE_DIR}
)
target_include_directories(show_interface_errors PUBLIC ${PROJECT_BINARY_DIR})

add_library(show_interface_counters)
thrift_generate(
  show_interface_counters
  fboss/cli/fboss2/commands/show/interface/counters/model.thrift
  LANGUAGE cpp2
  OPTIONS
    json
  INCLUDE_DIRECTORIES
    ${PROJECT_SOURCE_DIR}
    ${THRIFT_INCLUDE_DIR}
)
target_include_directories(show_interface_counters PUBLIC ${PROJECT_BINARY_DIR})

add_library(show_interface_traffic)
thrift_generate(
  show_interface_traffic
  fboss/cli/fboss2/commands/show/interface/traffic/model.thrift
  LANGUAGE cpp2
  OPTIONS
    json
  INCLUDE_DIRECTORIES
    ${PROJECT_SOURCE_DIR}
    ${THRIFT_INCLUDE_DIR}
)
target_include_directories(show_interface_traffic PUBLIC ${PROJECT_BINARY_DIR})

thrift_add_library(
  show_interface_counters_mka
  fboss/cli/fboss2/commands/show/interface/counters/mka/model.thrift
  LANGUAGE cpp2
  OPTIONS
    json
  DEPENDS
    hardware_stats_cpp2
)

add_library(show_interface_status)
thrift_generate(
  show_interface_status
  fboss/cli/fboss2/commands/show/interface/status/model.thrift
  LANGUAGE cpp2
  OPTIONS
    json
  INCLUDE_DIRECTORIES
    ${PROJECT_SOURCE_DIR}
    ${THRIFT_INCLUDE_DIR}
)
target_include_directories(show_interface_status PUBLIC ${PROJECT_BINARY_DIR})

thrift_add_library(
  show_interface_phy
  fboss/cli/fboss2/commands/show/interface/phy/model.thrift
  LANGUAGE cpp2
  OPTIONS
    json
  DEPENDS
    phy_cpp2
)

thrift_add_library(
  show_interface_phy_rx_status
  fboss/cli/fboss2/commands/show/interface/phy/rx_status/model.thrift
  LANGUAGE cpp2
  OPTIONS
    json
  DEPENDS
    phy_cpp2
)

thrift_add_library(
  show_interface_phymap
  fboss/cli/fboss2/commands/show/interface/phymap/model.thrift
  LANGUAGE cpp2
  OPTIONS
    json
  DEPENDS
    mka_structs_cpp2
)

thrift_add_library(
  show_interface_capabilities
  fboss/cli/fboss2/commands/show/interface/capabilities/model.thrift
  LANGUAGE cpp2
  OPTIONS
    json
  DEPENDS
    switch_config_cpp2
)

thrift_add_library(
  show_route_model
  fboss/cli/fboss2/commands/show/route/model.thrift
  LANGUAGE cpp2
  OPTIONS
    json
  DEPENDS
    ctrl_cpp2
    nsf_policy_cpp2
)

thrift_add_library(
  show_mpls_route_model
  fboss/cli/fboss2/commands/show/mpls/model.thrift
  LANGUAGE cpp2
  OPTIONS
    json
  DEPENDS
    show_route_model
)

add_library(show_mac_model)
thrift_generate(
  show_mac_model
  fboss/cli/fboss2/commands/show/mac/model.thrift
  LANGUAGE cpp2
  OPTIONS
    json
  INCLUDE_DIRECTORIES
    ${PROJECT_SOURCE_DIR}
    ${THRIFT_INCLUDE_DIR}
)
target_include_directories(show_mac_model PUBLIC ${PROJECT_BINARY_DIR})

thrift_add_library(
  show_interface_prbs_capabilities
  fboss/cli/fboss2/commands/show/interface/prbs/capabilities/model.thrift
  LANGUAGE cpp2
  OPTIONS
    json
  DEPENDS
    phy_cpp2
    prbs_cpp2
)

thrift_add_library(
  show_interface_prbs_stats
  fboss/cli/fboss2/commands/show/interface/prbs/stats/model.thrift
  LANGUAGE cpp2
  OPTIONS
    json
  DEPENDS
    phy_cpp2
)

thrift_add_library(
  show_interface_prbs_state
  fboss/cli/fboss2/commands/show/interface/prbs/state/model.thrift
  LANGUAGE cpp2
  OPTIONS
    json
  DEPENDS
    phy_cpp2
    prbs_cpp2
)

thrift_add_library(
  show_interface_counters_fec_ber
  fboss/cli/fboss2/commands/show/interface/counters/fec/ber/model.thrift
  LANGUAGE cpp2
  OPTIONS
    json
  DEPENDS
    phy_cpp2
)

thrift_add_library(
  show_interface_counters_fec_tail
  fboss/cli/fboss2/commands/show/interface/counters/fec/tail/model.thrift
  LANGUAGE cpp2
  OPTIONS
    json
  DEPENDS
    phy_cpp2
)

thrift_add_library(
  show_interface_counters_fec_histogram
  fboss/cli/fboss2/commands/show/interface/counters/fec/histogram/model.thrift
  LANGUAGE cpp2
  OPTIONS
    json
  DEPENDS
    phy_cpp2
)

add_library(show_fabric_topology_model)
thrift_generate(
  show_fabric_topology_model
  fboss/cli/fboss2/commands/show/fabric/topology/model.thrift
  LANGUAGE cpp2
  OPTIONS
    json
  INCLUDE_DIRECTORIES
    ${PROJECT_SOURCE_DIR}
    ${THRIFT_INCLUDE_DIR}
)
target_include_directories(show_fabric_topology_model
  PUBLIC ${PROJECT_BINARY_DIR}
)

add_library(show_rif)
thrift_generate(
  show_rif
  fboss/cli/fboss2/commands/show/rif/model.thrift
  LANGUAGE cpp2
  OPTIONS
    json
  INCLUDE_DIRECTORIES
    ${PROJECT_SOURCE_DIR}
    ${THRIFT_INCLUDE_DIR}
)
target_include_directories(show_rif PUBLIC ${PROJECT_BINARY_DIR})

add_library(show_vrf_model)
thrift_generate(
  show_vrf_model
  fboss/cli/fboss2/commands/show/vrf/model.thrift
  LANGUAGE cpp2
  OPTIONS
    json
  INCLUDE_DIRECTORIES
    ${PROJECT_SOURCE_DIR}
    ${THRIFT_INCLUDE_DIR}
)
target_include_directories(show_vrf_model PUBLIC ${PROJECT_BINARY_DIR})

thrift_add_library(
  show_interface_counters_fec_uncorrectable
  fboss/cli/fboss2/commands/show/interface/counters/fec/uncorrectable/model.thrift
  LANGUAGE cpp2
  OPTIONS
    json
  DEPENDS
    phy_cpp2
)

add_library(show_interface_transceiver_performancemonitoring)
thrift_generate(
  show_interface_transceiver_performancemonitoring
  fboss/cli/fboss2/commands/show/interface/transceiver/performancemonitoring/model.thrift
  LANGUAGE cpp2
  OPTIONS
    json
  INCLUDE_DIRECTORIES
    ${PROJECT_SOURCE_DIR}
    ${THRIFT_INCLUDE_DIR}
)
target_include_directories(show_interface_transceiver_performancemonitoring
  PUBLIC ${PROJECT_BINARY_DIR}
)

find_package(CLI11 CONFIG REQUIRED)

add_library(fboss2_config_file_utils
  fboss/cli/fboss2/utils/ConfigFileUtils.h
  fboss/cli/fboss2/utils/ConfigFileUtils.cpp
)

target_link_libraries(fboss2_config_file_utils
  common_file_utils
  Folly::folly
  thrift::rpc
)

add_library(fboss2_config_gen_lib
  fboss/cli/fboss2/commands/config/gen/ConfigGenerationUtils.h
  fboss/cli/fboss2/commands/config/gen/ConfigGenerationUtils.cpp
  fboss/cli/fboss2/commands/config/gen/PlatformConfigPathUtils.h
  fboss/cli/fboss2/commands/config/gen/PlatformConfigPathUtils.cpp
  fboss/cli/fboss2/commands/config/gen/agent/AgentConfigComparisonUtils.h
  fboss/cli/fboss2/commands/config/gen/agent/AgentConfigComparisonUtils.cpp
  fboss/cli/fboss2/commands/config/gen/agent/AgentConfigGenUtils.h
  fboss/cli/fboss2/commands/config/gen/agent/AgentConfigGenUtils.cpp
)

target_link_libraries(fboss2_config_gen_lib
  agent_config_cpp2
  config_generation_utils
  fboss_common_cpp2
  fboss_config_utils
  fboss_error
  fboss_agent_config_utils
  fboss2_config_file_utils
  Folly::folly
  platform_descriptor
  platform_mapping
  ${YAML-CPP}
  ${YAML}
  split_platform_mapping_utils
  switch_asics
)


# Sole definition of getUserInfo for OSS builds; the internal build
# compiles utils/facebook/UserInfo.cpp instead (see BUCK target
# get_cmd_user_info). Kept in its own TU so linking it never pulls in
# CmdUtils.cpp.
add_library(get_cmd_user_info
  fboss/cli/fboss2/utils/oss/UserInfo.cpp
)

target_link_libraries(get_cmd_user_info
  Folly::folly
)

add_library(fboss2_lib
  fboss/cli/fboss2/commands/bounce/interface/CmdBounceInterface.h
  fboss/cli/fboss2/commands/bounce/interface/CmdBounceInterface.cpp
  fboss/cli/fboss2/commands/clear/CmdClearArp.h
  fboss/cli/fboss2/commands/clear/CmdClearArp.cpp
  fboss/cli/fboss2/commands/clear/CmdClearInterfaceCounters.h
  fboss/cli/fboss2/commands/clear/CmdClearInterfaceCounters.cpp
  fboss/cli/fboss2/commands/clear/CmdClearNdp.h
  fboss/cli/fboss2/commands/clear/CmdClearNdp.cpp
  fboss/cli/fboss2/commands/clear/CmdClearUtils.h
  fboss/cli/fboss2/commands/clear/interface/CmdClearInterface.h
  fboss/cli/fboss2/commands/clear/interface/CmdClearInterface.cpp
  fboss/cli/fboss2/commands/clear/interface/prbs/CmdClearInterfacePrbs.h
  fboss/cli/fboss2/commands/clear/interface/prbs/CmdClearInterfacePrbs.cpp
  fboss/cli/fboss2/commands/clear/interface/prbs/stats/CmdClearInterfacePrbsStats.h
  fboss/cli/fboss2/commands/clear/interface/prbs/stats/CmdClearInterfacePrbsStats.cpp
  fboss/cli/fboss2/commands/clear/interface/counters/phy/CmdClearInterfaceCountersPhy.h
  fboss/cli/fboss2/commands/clear/interface/counters/phy/CmdClearInterfaceCountersPhy.cpp
  fboss/cli/fboss2/commands/config/gen/agent/CmdConfigGenAgent.h
  fboss/cli/fboss2/commands/config/gen/agent/CmdConfigGenAgent.cpp
  fboss/cli/fboss2/CmdGlobalOptions.cpp
  fboss/cli/fboss2/CmdHandler.cpp
  fboss/cli/fboss2/CmdStreamHandler.h
  fboss/cli/fboss2/CmdStreamHandler.cpp
  fboss/cli/fboss2/CmdStreamHandlerImpl.cpp
  fboss/cli/fboss2/CmdHandlerImplBgp.cpp
  fboss/cli/fboss2/CmdArgsLists.cpp
  fboss/cli/fboss2/CmdList.cpp
  fboss/cli/fboss2/CmdLocalOptions.cpp
  fboss/cli/fboss2/commands/delete/config/CmdDeleteConfig.cpp
  fboss/cli/fboss2/commands/delete/config/CmdDeleteConfig.h
  fboss/cli/fboss2/commands/get/pcap/CmdGetPcap.h
  fboss/cli/fboss2/commands/get/pcap/CmdGetPcap.cpp
  fboss/cli/fboss2/commands/reload/CmdReloadConfigAgent.h
  fboss/cli/fboss2/commands/reload/CmdReloadConfigAgent.cpp
  fboss/cli/fboss2/commands/set/interface/CmdSetInterface.h
  fboss/cli/fboss2/commands/set/interface/CmdSetInterface.cpp
  fboss/cli/fboss2/commands/set/interface/prbs/CmdSetInterfacePrbs.h
  fboss/cli/fboss2/commands/set/interface/prbs/CmdSetInterfacePrbs.cpp
  fboss/cli/fboss2/commands/set/interface/prbs/state/CmdSetInterfacePrbsState.h
  fboss/cli/fboss2/commands/set/interface/prbs/state/CmdSetInterfacePrbsState.cpp
  fboss/cli/fboss2/commands/set/interface/loopback/CmdSetInterfaceLoopback.h
  fboss/cli/fboss2/commands/set/interface/loopback/CmdSetInterfaceLoopback.cpp
  fboss/cli/fboss2/commands/set/interface/admin_state/CmdSetInterfaceAdminState.h
  fboss/cli/fboss2/commands/set/interface/admin_state/CmdSetInterfaceAdminState.cpp
  fboss/cli/fboss2/commands/set/port/CmdSetPort.h
  fboss/cli/fboss2/commands/set/port/CmdSetPort.cpp
  fboss/cli/fboss2/commands/set/port/state/CmdSetPortState.h
  fboss/cli/fboss2/commands/set/port/state/CmdSetPortState.cpp
  fboss/cli/fboss2/commands/set/sdk/CmdSetSdk.h
  fboss/cli/fboss2/commands/set/sdk/CmdSetSdk.cpp
  fboss/cli/fboss2/commands/set/sdk/reg_dump/CmdSetSdkRegDump.h
  fboss/cli/fboss2/commands/set/sdk/reg_dump/CmdSetSdkRegDump.cpp
  fboss/cli/fboss2/commands/set/transceiver/CmdSetTransceiver.h
  fboss/cli/fboss2/commands/set/transceiver/CmdSetTransceiver.cpp
  fboss/cli/fboss2/commands/set/transceiver/loopback/CmdSetTransceiverLoopback.h
  fboss/cli/fboss2/commands/set/transceiver/loopback/CmdSetTransceiverLoopback.cpp
  fboss/cli/fboss2/commands/show/acl/CmdShowAcl.h
  fboss/cli/fboss2/commands/show/acl/CmdShowAcl.cpp
  fboss/cli/fboss2/commands/show/agent/CmdShowAgentSsl.h
  fboss/cli/fboss2/commands/show/agent/CmdShowAgentSsl.cpp
  fboss/cli/fboss2/commands/show/agent/CmdShowAgentFirmware.h
  fboss/cli/fboss2/commands/show/agent/CmdShowAgentFirmware.cpp
  fboss/cli/fboss2/commands/show/agent/CmdShowAgentBootType.h
  fboss/cli/fboss2/commands/show/agent/CmdShowAgentBootType.cpp
  fboss/cli/fboss2/commands/show/aggregateport/CmdShowAggregatePort.h
  fboss/cli/fboss2/commands/show/aggregateport/CmdShowAggregatePort.cpp
  fboss/cli/fboss2/commands/show/arp/CmdShowArp.h
  fboss/cli/fboss2/commands/show/arp/CmdShowArp.cpp
  fboss/cli/fboss2/commands/show/config/CmdShowConfigHistoryAgent.h
  fboss/cli/fboss2/commands/show/config/CmdShowConfigHistoryAgent.cpp
  fboss/cli/fboss2/commands/show/config/CmdShowConfigRunningAgent.h
  fboss/cli/fboss2/commands/show/config/CmdShowConfigRunningAgent.cpp
  fboss/cli/fboss2/commands/show/config/CmdShowConfigTraits.h
  fboss/cli/fboss2/commands/show/config/CmdShowConfigUtils.h
  fboss/cli/fboss2/commands/show/config/CmdShowConfigUtils.cpp
  fboss/cli/fboss2/commands/show/dsf/CmdShowDsf.h
  fboss/cli/fboss2/commands/show/dsf/CmdShowDsf.cpp
  fboss/cli/fboss2/commands/show/dsf/subscription/CmdShowDsfSubscription.h
  fboss/cli/fboss2/commands/show/dsf/subscription/CmdShowDsfSubscription.cpp
  fboss/cli/fboss2/commands/show/dsfnodes/CmdShowDsfNodes.h
  fboss/cli/fboss2/commands/show/dsfnodes/CmdShowDsfNodes.cpp
  fboss/cli/fboss2/commands/show/example/CmdShowExample.h
  fboss/cli/fboss2/commands/show/example/CmdShowExample.cpp
  fboss/cli/fboss2/commands/show/fabric/CmdShowFabric.h
  fboss/cli/fboss2/commands/show/fabric/CmdShowFabric.cpp
  fboss/cli/fboss2/commands/show/fabric/reachability/CmdShowFabricReachability.h
  fboss/cli/fboss2/commands/show/fabric/reachability/CmdShowFabricReachability.cpp
  fboss/cli/fboss2/commands/show/fabric/reachability/uncached/CmdShowFabricReachabilityUncached.h
  fboss/cli/fboss2/commands/show/fabric/reachability/uncached/CmdShowFabricReachabilityUncached.cpp
  fboss/cli/fboss2/commands/show/fabric/inputbalance/CmdShowFabricInputBalance.h
  fboss/cli/fboss2/commands/show/fabric/inputbalance/CmdShowFabricInputBalance.cpp
  fboss/cli/fboss2/commands/show/fabric/monitoring/CmdShowFabricMonitoringCounters.h
  fboss/cli/fboss2/commands/show/fabric/monitoring/CmdShowFabricMonitoringCounters.cpp
  fboss/cli/fboss2/commands/show/fabric/monitoring/CmdShowFabricMonitoringDetails.h
  fboss/cli/fboss2/commands/show/fabric/monitoring/CmdShowFabricMonitoringDetails.cpp
  fboss/cli/fboss2/commands/show/fabric/topology/CmdShowFabricTopology.h
  fboss/cli/fboss2/commands/show/fabric/topology/CmdShowFabricTopology.cpp
  fboss/cli/fboss2/commands/show/flowlet/CmdShowFlowlet.h
  fboss/cli/fboss2/commands/show/flowlet/CmdShowFlowlet.cpp
  fboss/cli/fboss2/commands/show/fsdb/CmdShowFsdbDataCommon.h
  fboss/cli/fboss2/commands/show/fsdb/CmdShowFsdbDataCommon.cpp
  fboss/cli/fboss2/commands/show/fsdb/CmdShowFsdbOperState.h
  fboss/cli/fboss2/commands/show/fsdb/CmdShowFsdbOperStats.h
  fboss/cli/fboss2/commands/show/fsdb/CmdShowFsdbPublishers.h
  fboss/cli/fboss2/commands/show/fsdb/CmdShowFsdbPublishers.cpp
  fboss/cli/fboss2/commands/show/fsdb/CmdShowFsdbSubscribers.h
  fboss/cli/fboss2/commands/show/fsdb/CmdShowFsdbSubscribers.cpp
  fboss/cli/fboss2/commands/show/fsdb/CmdShowFsdbSubscribersHistory.h
  fboss/cli/fboss2/commands/show/fsdb/CmdShowFsdbSubscribersHistory.cpp
  fboss/cli/fboss2/commands/show/fsdb/CmdShowFsdbUtils.cpp
  fboss/cli/fboss2/commands/show/fsdb/CmdShowFsdbUtils.h
  fboss/cli/fboss2/commands/stream/fsdb/CmdStreamSubFsdbOperState.h
  fboss/cli/fboss2/commands/stream/fsdb/CmdStreamSubFsdbOperStats.h
  fboss/cli/fboss2/commands/show/host/CmdShowHost.h
  fboss/cli/fboss2/commands/show/host/CmdShowHost.cpp
  fboss/cli/fboss2/commands/show/hardware/CmdShowHardware.h
  fboss/cli/fboss2/commands/show/hardware/CmdShowHardware.cpp
  fboss/cli/fboss2/commands/show/fb303counters/CmdShowFb303Counters.h
  fboss/cli/fboss2/commands/show/fb303counters/CmdShowFb303Counters.cpp
  fboss/cli/fboss2/commands/show/hwagent/CmdShowHwAgentStatus.h
  fboss/cli/fboss2/commands/show/hwagent/CmdShowHwAgentStatus.cpp
  fboss/cli/fboss2/commands/show/hwobject/CmdShowHwObject.h
  fboss/cli/fboss2/commands/show/hwobject/CmdShowHwObject.cpp
  fboss/cli/fboss2/commands/show/hwobject/uncached/CmdShowHwObjectUncached.h
  fboss/cli/fboss2/commands/show/hwobject/uncached/CmdShowHwObjectUncached.cpp
  fboss/cli/fboss2/commands/show/l2/CmdShowL2.h
  fboss/cli/fboss2/commands/show/l2/CmdShowL2.cpp
  fboss/cli/fboss2/commands/show/lldp/CmdShowLldp.h
  fboss/cli/fboss2/commands/show/lldp/CmdShowLldp.cpp
  fboss/cli/fboss2/commands/show/ndp/CmdShowNdp.h
  fboss/cli/fboss2/commands/show/ndp/CmdShowNdp.cpp
  fboss/cli/fboss2/commands/show/port/CmdShowPort.h
  fboss/cli/fboss2/commands/show/port/CmdShowPort.cpp
  fboss/cli/fboss2/commands/show/port/CmdShowPortQueue.h
  fboss/cli/fboss2/commands/show/port/CmdShowPortQueue.cpp
  fboss/cli/fboss2/commands/show/product/CmdShowProduct.h
  fboss/cli/fboss2/commands/show/product/CmdShowProduct.cpp
  fboss/cli/fboss2/commands/show/product/CmdShowProductDetails.h
  fboss/cli/fboss2/commands/show/product/CmdShowProductDetails.cpp
  fboss/cli/fboss2/commands/show/reboot_history/CmdShowRebootHistory.h
  fboss/cli/fboss2/commands/show/reboot_history/CmdShowRebootHistory.cpp
  fboss/cli/fboss2/commands/show/route/utils.cpp
  fboss/cli/fboss2/commands/show/route/CmdShowRouteDetails.h
  fboss/cli/fboss2/commands/show/route/CmdShowRouteDetails.cpp
  fboss/cli/fboss2/commands/show/route/CmdShowRoute.h
  fboss/cli/fboss2/commands/show/route/CmdShowRoute.cpp
  fboss/cli/fboss2/commands/show/route/CmdShowRouteCounters.h
  fboss/cli/fboss2/commands/show/route/CmdShowRouteCounters.cpp
  fboss/cli/fboss2/commands/show/route/CmdShowRouteSummary.cpp
  fboss/cli/fboss2/commands/show/mpls/CmdShowMplsRoute.h
  fboss/cli/fboss2/commands/show/mpls/CmdShowMplsRoute.cpp
  fboss/cli/fboss2/commands/show/mac/CmdShowMacAddrToBlock.h
  fboss/cli/fboss2/commands/show/mac/CmdShowMacAddrToBlock.cpp
  fboss/cli/fboss2/commands/show/mac/CmdShowMacDetails.h
  fboss/cli/fboss2/commands/show/mac/CmdShowMacDetails.cpp
  fboss/cli/fboss2/commands/show/mirror/CmdShowMirror.h
  fboss/cli/fboss2/commands/show/mirror/CmdShowMirror.cpp
  fboss/cli/fboss2/commands/show/mymac/CmdShowMyMac.h
  fboss/cli/fboss2/commands/show/mymac/CmdShowMyMac.cpp
  fboss/cli/fboss2/commands/show/mysid/CmdShowMySid.h
  fboss/cli/fboss2/commands/show/mysid/CmdShowMySid.cpp
  fboss/cli/fboss2/commands/show/nexthopgroups/CmdShowNextHopGroups.h
  fboss/cli/fboss2/commands/show/nexthopgroups/CmdShowNextHopGroups.cpp
  fboss/cli/fboss2/commands/show/pbr/CmdShowPbr.h
  fboss/cli/fboss2/commands/show/pbr/CmdShowPbr.cpp
  fboss/cli/fboss2/commands/show/interface/CmdShowInterface.h
  fboss/cli/fboss2/commands/show/interface/CmdShowInterface.cpp
  fboss/cli/fboss2/commands/show/interface/flaps/CmdShowInterfaceFlaps.h
  fboss/cli/fboss2/commands/show/interface/flaps/CmdShowInterfaceFlaps.cpp
  fboss/cli/fboss2/commands/show/interface/ipv6/CmdShowInterfaceIpv6.h
  fboss/cli/fboss2/commands/show/interface/ipv6/CmdShowInterfaceIpv6.cpp
  fboss/cli/fboss2/commands/show/interface/ipv6/ndp/CmdShowInterfaceIpv6Ndp.h
  fboss/cli/fboss2/commands/show/interface/ipv6/ndp/CmdShowInterfaceIpv6Ndp.cpp
  fboss/cli/fboss2/commands/show/interface/errors/CmdShowInterfaceErrors.h
  fboss/cli/fboss2/commands/show/interface/errors/CmdShowInterfaceErrors.cpp
  fboss/cli/fboss2/commands/show/interface/counters/CmdShowInterfaceCounters.h
  fboss/cli/fboss2/commands/show/interface/counters/CmdShowInterfaceCounters.cpp
  fboss/cli/fboss2/commands/show/interface/traffic/CmdShowInterfaceTraffic.h
  fboss/cli/fboss2/commands/show/interface/traffic/CmdShowInterfaceTraffic.cpp
  fboss/cli/fboss2/commands/show/interface/counters/fec/CmdShowInterfaceCountersFec.h
  fboss/cli/fboss2/commands/show/interface/counters/fec/CmdShowInterfaceCountersFec.cpp
  fboss/cli/fboss2/commands/show/interface/counters/fec/ber/CmdShowInterfaceCountersFecBer.h
  fboss/cli/fboss2/commands/show/interface/counters/fec/ber/CmdShowInterfaceCountersFecBer.cpp
  fboss/cli/fboss2/commands/show/interface/counters/fec/uncorrectable/CmdShowInterfaceCountersFecUncorrectable.h
  fboss/cli/fboss2/commands/show/interface/counters/fec/uncorrectable/CmdShowInterfaceCountersFecUncorrectable.cpp
  fboss/cli/fboss2/commands/show/interface/counters/fec/tail/CmdShowInterfaceCountersFecTail.h
  fboss/cli/fboss2/commands/show/interface/counters/fec/tail/CmdShowInterfaceCountersFecTail.cpp
  fboss/cli/fboss2/commands/show/interface/counters/fec/histogram/CmdShowInterfaceCountersFecHistogram.h
  fboss/cli/fboss2/commands/show/interface/counters/fec/histogram/CmdShowInterfaceCountersFecHistogram.cpp
  fboss/cli/fboss2/commands/show/interface/counters/mka/CmdShowInterfaceCountersMKA.h
  fboss/cli/fboss2/commands/show/interface/counters/mka/CmdShowInterfaceCountersMKA.cpp
  fboss/cli/fboss2/commands/show/interface/transceiver/CmdShowInterfaceTransceiver.h
  fboss/cli/fboss2/commands/show/interface/transceiver/CmdShowInterfaceTransceiver.cpp
  fboss/cli/fboss2/commands/show/interface/transceiver/TransceiverLimits.h
  fboss/cli/fboss2/commands/show/interface/transceiver/TransceiverLimits.cpp
  fboss/cli/fboss2/commands/show/interface/transceiver/oss/TransceiverLimitsLoader.cpp
  fboss/cli/fboss2/commands/show/interface/transceiver/capabilities/CmdShowInterfaceTransceiverCapabilities.h
  fboss/cli/fboss2/commands/show/interface/transceiver/capabilities/CmdShowInterfaceTransceiverCapabilities.cpp
  fboss/cli/fboss2/commands/show/interface/transceiver/eeprom/CmdShowInterfaceTransceiverEeprom.h
  fboss/cli/fboss2/commands/show/interface/transceiver/eeprom/CmdShowInterfaceTransceiverEeprom.cpp
  fboss/cli/fboss2/commands/show/interface/transceiver/eeprom/CmdShowInterfaceTransceiverEepromDump.h
  fboss/cli/fboss2/commands/show/interface/transceiver/eeprom/CmdShowInterfaceTransceiverEepromDump.cpp
  fboss/cli/fboss2/commands/show/interface/transceiver/performancemonitoring/CmdShowInterfaceTransceiverPerformanceMonitoring.h
  fboss/cli/fboss2/commands/show/interface/transceiver/performancemonitoring/CmdShowInterfaceTransceiverPerformanceMonitoring.cpp
  fboss/cli/fboss2/commands/show/interface/transceiver/verbose/CmdShowInterfaceTransceiverVerbose.h
  fboss/cli/fboss2/commands/show/interface/transceiver/verbose/CmdShowInterfaceTransceiverVerbose.cpp
  fboss/cli/fboss2/commands/show/interface/phy/CmdShowInterfacePhy.h
  fboss/cli/fboss2/commands/show/interface/phy/CmdShowInterfacePhy.cpp
  fboss/cli/fboss2/commands/show/interface/phy/rx_status/CmdShowInterfacePhyRxStatus.h
  fboss/cli/fboss2/commands/show/interface/phy/rx_status/CmdShowInterfacePhyRxStatus.cpp
  fboss/cli/fboss2/commands/show/interface/phymap/CmdShowInterfacePhymap.h
  fboss/cli/fboss2/commands/show/interface/phymap/CmdShowInterfacePhymap.cpp
  fboss/cli/fboss2/commands/show/interface/capabilities/CmdShowInterfaceCapabilities.h
  fboss/cli/fboss2/commands/show/interface/capabilities/CmdShowInterfaceCapabilities.cpp
  fboss/cli/fboss2/commands/show/interface/status/CmdShowInterfaceStatus.h
  fboss/cli/fboss2/commands/show/interface/status/CmdShowInterfaceStatus.cpp
  fboss/cli/fboss2/commands/show/interface/prbs/CmdShowInterfacePrbs.h
  fboss/cli/fboss2/commands/show/interface/prbs/CmdShowInterfacePrbs.cpp
  fboss/cli/fboss2/commands/show/interface/prbs/capabilities/CmdShowInterfacePrbsCapabilities.h
  fboss/cli/fboss2/commands/show/interface/prbs/capabilities/CmdShowInterfacePrbsCapabilities.cpp
  fboss/cli/fboss2/commands/show/interface/prbs/state/CmdShowInterfacePrbsState.h
  fboss/cli/fboss2/commands/show/interface/prbs/state/CmdShowInterfacePrbsState.cpp
  fboss/cli/fboss2/commands/show/interface/prbs/stats/CmdShowInterfacePrbsStats.h
  fboss/cli/fboss2/commands/show/interface/prbs/stats/CmdShowInterfacePrbsStats.cpp
  fboss/cli/fboss2/commands/show/rif/CmdShowRif.h
  fboss/cli/fboss2/commands/show/rif/CmdShowRif.cpp
  fboss/cli/fboss2/commands/show/sdk/dump/CmdShowSdkDump.h
  fboss/cli/fboss2/commands/show/sdk/dump/CmdShowSdkDump.cpp
  fboss/cli/fboss2/commands/show/systemport/CmdShowSystemPort.h
  fboss/cli/fboss2/commands/show/systemport/CmdShowSystemPort.cpp
  fboss/cli/fboss2/commands/show/cpuport/CmdShowCpuPort.h
  fboss/cli/fboss2/commands/show/cpuport/CmdShowCpuPort.cpp
  fboss/cli/fboss2/commands/show/teflow/CmdShowTeFlow.h
  fboss/cli/fboss2/commands/show/teflow/CmdShowTeFlow.cpp
  fboss/cli/fboss2/commands/show/transceiver/CmdShowTransceiver.h
  fboss/cli/fboss2/commands/show/transceiver/CmdShowTransceiver.cpp
  fboss/cli/fboss2/commands/show/transceiver/loopback/CmdShowTransceiverLoopback.h
  fboss/cli/fboss2/commands/show/transceiver/loopback/CmdShowTransceiverLoopback.cpp
  fboss/cli/fboss2/commands/show/bgp/CmdShowUtils.h
  fboss/cli/fboss2/commands/show/bgp/CmdShowUtils.cpp
  fboss/cli/fboss2/commands/show/bgp/CanonicalRibResolver.h
  fboss/cli/fboss2/commands/show/bgp/CanonicalRibResolver.cpp
  fboss/cli/fboss2/commands/show/bgp/CmdShowVersionBgp.h
  fboss/cli/fboss2/commands/show/bgp/CmdShowVersionBgp.cpp
  fboss/cli/fboss2/commands/show/version/CmdShowVersionDistro.h
  fboss/cli/fboss2/commands/show/version/CmdShowVersionDistro.cpp
  fboss/cli/fboss2/commands/show/vrf/CmdShowVrf.h
  fboss/cli/fboss2/commands/show/vrf/CmdShowVrf.cpp
  fboss/cli/fboss2/commands/show/bgp/CmdShowBgpOriginatedRoutes.h
  fboss/cli/fboss2/commands/show/bgp/CmdShowBgpOriginatedRoutes.cpp
  fboss/cli/fboss2/commands/show/bgp/CmdShowBgpInitializationEvents.h
  fboss/cli/fboss2/commands/show/bgp/CmdShowBgpInitializationEvents.cpp
  fboss/cli/fboss2/commands/show/bgp/fibnexthops/CmdShowBgpFibNexthops.h
  fboss/cli/fboss2/commands/show/bgp/fibnexthops/CmdShowBgpFibNexthops.cpp
  fboss/cli/fboss2/commands/show/bgp/health/CmdShowBgpHealth.h
  fboss/cli/fboss2/commands/show/bgp/health/CmdShowBgpHealth.cpp
  fboss/cli/fboss2/commands/show/bgp/holdtimers/CmdShowBgpHoldTimers.h
  fboss/cli/fboss2/commands/show/bgp/holdtimers/CmdShowBgpHoldTimers.cpp
  fboss/cli/fboss2/commands/show/bgp/nexthopinfo/CmdShowBgpNexthopInfo.h
  fboss/cli/fboss2/commands/show/bgp/nexthopinfo/CmdShowBgpNexthopInfo.cpp
  fboss/cli/fboss2/commands/show/bgp/profiler/CmdShowBgpProfiler.h
  fboss/cli/fboss2/commands/show/bgp/profiler/CmdShowBgpProfiler.cpp
  fboss/cli/fboss2/commands/show/bgp/policy/CmdShowBgpPolicy.h
  fboss/cli/fboss2/commands/show/bgp/policy/CmdShowBgpPolicy.cpp
  fboss/cli/fboss2/commands/show/bgp/updategroup/CmdShowBgpUpdateGroup.h
  fboss/cli/fboss2/commands/show/bgp/updategroup/CmdShowBgpUpdateGroup.cpp
  fboss/cli/fboss2/commands/show/bgp/vrfs/CmdShowBgpVrfs.h
  fboss/cli/fboss2/commands/show/bgp/vrfs/CmdShowBgpVrfs.cpp
  fboss/cli/fboss2/commands/show/bgp/vrfs/CmdShowBgpVrfsSummary.h
  fboss/cli/fboss2/commands/show/bgp/vrfs/CmdShowBgpVrfsSummary.cpp
  fboss/cli/fboss2/commands/show/bgp/neighbors_by_name/CmdShowBgpNeighborsByName.h
  fboss/cli/fboss2/commands/show/bgp/neighbors_by_name/CmdShowBgpNeighborsByName.cpp
  fboss/cli/fboss2/commands/show/bgp/neighbors_by_name/advertised/BgpNeighborsByNameAdvertisedRejected.h
  fboss/cli/fboss2/commands/show/bgp/neighbors_by_name/advertised/BgpNeighborsByNameAdvertisedRejected.cpp
  fboss/cli/fboss2/commands/show/bgp/neighbors_by_name/advertised/BgpNeighborsByNameAdvertisedRejectedCrf.h
  fboss/cli/fboss2/commands/show/bgp/neighbors_by_name/advertised/BgpNeighborsByNameAdvertisedRejectedCrf.cpp
  fboss/cli/fboss2/commands/show/bgp/neighbors_by_name/received/BgpNeighborsByNameReceivedRejected.h
  fboss/cli/fboss2/commands/show/bgp/neighbors_by_name/received/BgpNeighborsByNameReceivedRejected.cpp
  fboss/cli/fboss2/commands/show/bgp/neighbors_by_name/received/BgpNeighborsByNameReceivedRejectedCrf.h
  fboss/cli/fboss2/commands/show/bgp/neighbors_by_name/received/BgpNeighborsByNameReceivedRejectedCrf.cpp
  fboss/cli/fboss2/commands/show/bgp/changelist/CmdShowBgpChangelist.h
  fboss/cli/fboss2/commands/show/bgp/changelist/CmdShowBgpChangelist.cpp
  fboss/cli/fboss2/commands/show/bgp/config/CmdShowConfigRunningBgp.h
  fboss/cli/fboss2/commands/show/bgp/config/CmdShowConfigRunningBgp.cpp
  fboss/cli/fboss2/commands/show/bgp/config/CmdShowConfigTraits.h
  fboss/cli/fboss2/commands/show/bgp/shadowrib/CmdShowBgpShadowRib.h
  fboss/cli/fboss2/commands/show/bgp/shadowrib/CmdShowBgpShadowRib.cpp
  fboss/cli/fboss2/commands/show/bgp/stats/CmdShowBgpStatsAttrs.h
  fboss/cli/fboss2/commands/show/bgp/stats/CmdShowBgpStatsEntries.h
  fboss/cli/fboss2/commands/show/bgp/stats/CmdShowBgpStatsEntries.cpp
  fboss/cli/fboss2/commands/show/bgp/stats/CmdShowBgpStatsPolicy.h
  fboss/cli/fboss2/commands/show/bgp/stats/CmdShowBgpStatsPolicy.cpp
  fboss/cli/fboss2/commands/show/bgp/summary/CmdShowBgpSummary.h
  fboss/cli/fboss2/commands/show/bgp/summary/egress/CmdShowBgpSummaryEgress.h
  fboss/cli/fboss2/commands/show/bgp/summary/egress/CmdShowBgpSummaryEgress.cpp
  fboss/cli/fboss2/commands/show/bgp/table/CmdShowBgpTable.h
  fboss/cli/fboss2/commands/show/bgp/table/CmdShowBgpTable.cpp
  fboss/cli/fboss2/commands/show/bgp/table/CmdShowBgpTableCommunity.h
  fboss/cli/fboss2/commands/show/bgp/table/CmdShowBgpTableCommunity.cpp
  fboss/cli/fboss2/commands/show/bgp/table/CmdShowBgpTableDetail.h
  fboss/cli/fboss2/commands/show/bgp/table/CmdShowBgpTableDetail.cpp
  fboss/cli/fboss2/commands/show/bgp/table/CmdShowBgpTableMoreSpecifics.h
  fboss/cli/fboss2/commands/show/bgp/table/CmdShowBgpTableMoreSpecifics.cpp
  fboss/cli/fboss2/commands/show/bgp/table/CmdShowBgpTablePrefix.h
  fboss/cli/fboss2/commands/show/bgp/table/CmdShowBgpTablePrefix.cpp
  fboss/cli/fboss2/commands/show/bgp/table/CmdShowBgpTableSummary.h
  fboss/cli/fboss2/commands/show/bgp/neighbors/CmdShowBgpNeighbors.h
  fboss/cli/fboss2/commands/show/bgp/neighbors/session_id/CmdBgpNeighborsSessionId.h
  fboss/cli/fboss2/commands/show/bgp/neighbors/advertised/BgpNeighborsAdvertisedPostPolicy.h
  fboss/cli/fboss2/commands/show/bgp/neighbors/advertised/BgpNeighborsAdvertisedPrePolicy.h
  fboss/cli/fboss2/commands/show/bgp/neighbors/advertised/BgpNeighborsAdvertisedRejected.h
  fboss/cli/fboss2/commands/show/bgp/neighbors/received/BgpNeighborsReceivedPostPolicy.h
  fboss/cli/fboss2/commands/show/bgp/neighbors/received/BgpNeighborsReceivedPrePolicy.h
  fboss/cli/fboss2/commands/show/bgp/neighbors/received/BgpNeighborsReceivedRejected.h
  fboss/cli/fboss2/commands/show/bgp/stream/CmdShowBgpStreamSummary.h
  fboss/cli/fboss2/commands/show/bgp/stream/CmdShowBgpStreamSubscriber.h
  fboss/cli/fboss2/commands/show/bgp/stream/subscriber/CmdShowBgpStreamSubscriberPrePolicy.h
  fboss/cli/fboss2/commands/show/bgp/stream/subscriber/CmdShowBgpStreamSubscriberPostPolicy.h
  fboss/cli/fboss2/commands/start/pcap/CmdStartPcap.h
  fboss/cli/fboss2/commands/start/pcap/CmdStartPcap.cpp
  fboss/cli/fboss2/commands/start/port/CmdStartPort.h
  fboss/cli/fboss2/commands/start/port/CmdStartPort.cpp
  fboss/cli/fboss2/commands/start/port/cable_length_measurement/CmdStartPortCableLengthMeasurement.h
  fboss/cli/fboss2/commands/start/port/cable_length_measurement/CmdStartPortCableLengthMeasurement.cpp
  fboss/cli/fboss2/commands/stop/pcap/CmdStopPcap.h
  fboss/cli/fboss2/commands/stop/pcap/CmdStopPcap.cpp
  fboss/cli/fboss2/CmdCompletion.cpp
  fboss/cli/fboss2/CmdCompletion.h
  fboss/cli/fboss2/CmdSubcommands.cpp
  fboss/cli/fboss2/oss/CmdGlobalOptions.cpp
  fboss/cli/fboss2/oss/CmdList.cpp
  fboss/cli/fboss2/oss/CmdShowUtils.cpp
  fboss/cli/fboss2/utils/CmdUtils.cpp
  fboss/cli/fboss2/utils/ArgCompletion.cpp
  fboss/cli/fboss2/utils/ArgCompletion.h
  fboss/cli/fboss2/utils/CLIParserUtils.cpp
  fboss/cli/fboss2/utils/CmdClientUtils.cpp
  fboss/cli/fboss2/utils/CommandExit.cpp
  fboss/cli/fboss2/utils/CommandExit.h
  fboss/cli/fboss2/utils/CmdUtilsCommon.cpp
  fboss/cli/fboss2/utils/PortMap.cpp
  fboss/cli/fboss2/utils/Table.cpp
  fboss/cli/fboss2/utils/HostInfo.h
  fboss/cli/fboss2/utils/FilterOp.h
  fboss/cli/fboss2/utils/AggregateOp.h
  fboss/cli/fboss2/utils/AggregateUtils.h
  fboss/cli/fboss2/utils/CmdClientUtilsCommon.h
  fboss/cli/fboss2/utils/CmdUtilsCommon.h
  fboss/cli/fboss2/utils/FilterUtils.h
  fboss/cli/fboss2/utils/LoopbackUtils.h
  fboss/cli/fboss2/utils/LoopbackUtils.cpp
  fboss/cli/fboss2/utils/LookupClassUtils.cpp
  fboss/cli/fboss2/utils/LookupClassUtils.h
  fboss/cli/fboss2/utils/PrbsUtils.cpp
  fboss/cli/fboss2/utils/SafetyPromptUtils.h
  fboss/cli/fboss2/utils/SafetyPromptUtils.cpp
  fboss/cli/fboss2/utils/TransceiverUtils.h
  fboss/cli/fboss2/utils/TransceiverUtils.cpp
  fboss/cli/fboss2/utils/oss/CmdClientUtils.cpp
  fboss/cli/fboss2/utils/oss/CmdUtils.cpp
  fboss/cli/fboss2/options/OutputFormat.h
  fboss/cli/fboss2/options/SSLPolicy.h
)

target_link_libraries(fboss2_lib
  CLI11::CLI11
  get_cmd_user_info
  reboot_history_lib
  fboss2_config_gen_lib
  tabulate::tabulate
  data_corral_service_cpp2
  fb303_cpp2
  ctrl_cpp2
  fan_service_cpp2
  hw_ctrl_cpp2
  qsfp_cpp2
  phy_cpp2
  led_service_types_cpp2
  hardware_stats_cpp2
  mka_structs_cpp2
  rackmon_cpp2
  fsdb_cpp2
  fsdb_oper_cpp2
  fsdb_model_cpp2
  fsdb_path_converter
  thrift_visitors
  Folly::folly
  thrift::rpc
  input_balance_util
  cli_model
  bgp_thrift_cpp2
  bgp_summary_cpp2
  bgp_table_summary_cpp2
  bgp_config_cpp2
  bgp_update_group_cpp2
  bgp_attr_cpp2
  show_acl_model
  show_agent_model
  show_aggregateport_model
  show_arp_model
  show_example_model
  show_flowlet_model
  show_dsf_subcription_model
  show_dsfnodes_model
  show_fabric_model
  show_fabric_reachability_model
  show_fabric_inputbalance_model
  show_fabric_monitoring_model
  show_hardware_model
  show_host_model
  show_lldp_model
  show_mirror_model
  show_mymac_model
  show_mysid_model
  show_nexthopgroups_model
  show_ndp_model
  show_pbr_model
  show_port_model
  show_product_model
  show_reboot_history_model
  show_transceiver_model
  show_interface_model
  show_interface_flaps
  show_interface_ipv6_ndp
  show_interface_errors
  show_interface_counters
  show_interface_counters_mka
  show_interface_traffic
  show_interface_status
  show_interface_phy
  show_interface_phy_rx_status
  show_interface_phymap
  show_interface_capabilities
  show_interface_prbs_capabilities
  show_interface_prbs_state
  show_interface_prbs_stats
  show_route_model
  show_mpls_route_model
  show_mac_model
  show_systemport_model
  show_cpuport_model
  show_teflow_model
  show_fb303counters_model
  show_hwagent_status_model
  show_interface_counters_fec_ber
  show_interface_counters_fec_histogram
  show_interface_counters_fec_tail
  show_fabric_topology_model
  show_rif
  show_vrf_model
  show_interface_counters_fec_uncorrectable
  show_interface_transceiver_performancemonitoring
  show_interface_transceiver_capabilities_model
  show_interface_transceiver_model
  thrift_service_client
  ${RE2}
)

# CmdInitUtils sources are compiled directly into each binary rather than as a
# separate library. In Buck, cmd-init-utils uses preferred_linkage = "static"
# to defer kCommandTree() symbol resolution to the final binary. CMake can't
# do this without also losing transitive include paths (e.g. generated thrift
# headers needed by CmdGlobalOptions.h), so we inline the sources instead.
add_executable(fboss2
  fboss/cli/fboss2/Main.cpp
  fboss/cli/fboss2/oss/CmdListImpl.cpp
  fboss/cli/fboss2/utils/CmdInitUtils.cpp
)

target_link_libraries(fboss2
  fboss2_lib
  Folly::folly
)

install(TARGETS fboss2)

add_executable(fboss2-readonly
  fboss/cli/fboss2/Main.cpp
  fboss/cli/fboss2/readonly/CmdListImpl.cpp
  fboss/cli/fboss2/utils/CmdInitUtils.cpp
)

target_compile_definitions(fboss2-readonly PRIVATE FBOSS2_READ_ONLY)

target_link_libraries(fboss2-readonly
  fboss2_lib
  Folly::folly
)

install(TARGETS fboss2-readonly)

# Config commands library for fboss2-dev
add_library(fboss2_config_lib
  fboss/cli/fboss2/commands/config/CmdConfigAppliedInfo.h
  fboss/cli/fboss2/commands/config/CmdConfigAppliedInfo.cpp
  fboss/cli/fboss2/commands/config/CmdConfigReload.h
  fboss/cli/fboss2/commands/config/CmdConfigReload.cpp
  fboss/cli/fboss2/commands/config/switch/CmdConfigSwitch.cpp
  fboss/cli/fboss2/commands/config/switch/CmdConfigSwitch.h
  fboss/cli/fboss2/commands/config/switch/admin_distance/CmdConfigAdminDistance.cpp
  fboss/cli/fboss2/commands/config/switch/admin_distance/CmdConfigAdminDistance.h
  fboss/cli/fboss2/commands/config/switch/hostname/CmdConfigHostname.cpp
  fboss/cli/fboss2/commands/config/switch/hostname/CmdConfigHostname.h
  fboss/cli/fboss2/commands/config/switch/icmpv4_unavailable_src_addr/CmdConfigIcmpV4UnavailableSrcAddr.cpp
  fboss/cli/fboss2/commands/config/switch/icmpv4_unavailable_src_addr/CmdConfigIcmpV4UnavailableSrcAddr.h
  fboss/cli/fboss2/commands/config/switch/resource_limit/CmdConfigResourceLimit.cpp
  fboss/cli/fboss2/commands/config/switch/resource_limit/CmdConfigResourceLimit.h
  fboss/cli/fboss2/commands/config/acl/AclConfigUtils.cpp
  fboss/cli/fboss2/commands/config/acl/AclConfigUtils.h
  fboss/cli/fboss2/commands/config/acl/CmdConfigAcl.cpp
  fboss/cli/fboss2/commands/config/acl/CmdConfigAcl.h
  fboss/cli/fboss2/commands/config/acl/rule/AclRuleAttrs.cpp
  fboss/cli/fboss2/commands/config/acl/rule/AclRuleAttrs.h
  fboss/cli/fboss2/commands/config/acl/rule/CmdConfigAclRule.cpp
  fboss/cli/fboss2/commands/config/acl/rule/CmdConfigAclRule.h
  fboss/cli/fboss2/commands/config/acl/table/CmdConfigAclTable.cpp
  fboss/cli/fboss2/commands/config/acl/table/CmdConfigAclTable.h
  fboss/cli/fboss2/commands/config/acl/table_group/CmdConfigAclTableGroup.cpp
  fboss/cli/fboss2/commands/config/acl/table_group/CmdConfigAclTableGroup.h
  fboss/cli/fboss2/commands/config/aggregate_port/AggregatePortConfigUtils.cpp
  fboss/cli/fboss2/commands/config/aggregate_port/AggregatePortConfigUtils.h
  fboss/cli/fboss2/commands/config/aggregate_port/CmdConfigAggregatePort.cpp
  fboss/cli/fboss2/commands/config/aggregate_port/CmdConfigAggregatePort.h
  fboss/cli/fboss2/commands/config/arp/CmdConfigArp.cpp
  fboss/cli/fboss2/commands/config/arp/CmdConfigArp.h
  fboss/cli/fboss2/commands/config/copp/CmdConfigCopp.cpp
  fboss/cli/fboss2/commands/config/copp/CmdConfigCopp.h
  fboss/cli/fboss2/commands/config/copp/CoppUtils.cpp
  fboss/cli/fboss2/commands/config/copp/CoppUtils.h
  fboss/cli/fboss2/commands/config/data_plane/CmdConfigDataPlane.cpp
  fboss/cli/fboss2/commands/config/data_plane/CmdConfigDataPlane.h
  fboss/cli/fboss2/commands/config/data_plane/traffic_policy/CmdConfigDataPlaneTrafficPolicy.cpp
  fboss/cli/fboss2/commands/config/data_plane/traffic_policy/CmdConfigDataPlaneTrafficPolicy.h
  fboss/cli/fboss2/commands/config/TrafficPolicyUtils.cpp
  fboss/cli/fboss2/commands/config/TrafficPolicyUtils.h
  fboss/cli/fboss2/commands/config/dhcp/CmdConfigDhcp.cpp
  fboss/cli/fboss2/commands/config/dhcp/CmdConfigDhcp.h
  fboss/cli/fboss2/commands/config/dhcp/relay_source_override/CmdConfigDhcpRelaySourceOverride.cpp
  fboss/cli/fboss2/commands/config/dhcp/relay_source_override/CmdConfigDhcpRelaySourceOverride.h
  fboss/cli/fboss2/commands/config/dhcp/reply_source_override/CmdConfigDhcpReplySourceOverride.cpp
  fboss/cli/fboss2/commands/config/dhcp/reply_source_override/CmdConfigDhcpReplySourceOverride.h
  fboss/cli/fboss2/commands/config/interface/CmdConfigInterface.cpp
  fboss/cli/fboss2/commands/config/interface/CmdConfigInterface.h
  fboss/cli/fboss2/commands/config/interface/InterfaceAttrArgsBase.h
  fboss/cli/fboss2/commands/config/interface/InterfaceIpUtils.h
  fboss/cli/fboss2/commands/config/interface/dhcp/CmdConfigInterfaceDhcp.cpp
  fboss/cli/fboss2/commands/config/interface/dhcp/CmdConfigInterfaceDhcp.h
  fboss/cli/fboss2/commands/config/interface/dhcp/relay/CmdConfigInterfaceDhcpRelay.cpp
  fboss/cli/fboss2/commands/config/interface/dhcp/relay/CmdConfigInterfaceDhcpRelay.h
  fboss/cli/fboss2/commands/config/interface/ipv6/CmdConfigInterfaceIpv6.cpp
  fboss/cli/fboss2/commands/config/interface/ipv6/CmdConfigInterfaceIpv6.h
  fboss/cli/fboss2/commands/config/interface/ipv6/ndp/CmdConfigInterfaceIpv6Ndp.cpp
  fboss/cli/fboss2/commands/config/interface/ipv6/ndp/CmdConfigInterfaceIpv6Ndp.h
  fboss/cli/fboss2/commands/config/interface/mirror/CmdConfigInterfaceMirror.cpp
  fboss/cli/fboss2/commands/config/interface/mirror/CmdConfigInterfaceMirror.h
  fboss/cli/fboss2/commands/config/interface/pfc_config/CmdConfigInterfacePfcConfig.cpp
  fboss/cli/fboss2/commands/config/interface/pfc_config/CmdConfigInterfacePfcConfig.h
  fboss/cli/fboss2/commands/config/interface/sflow/CmdConfigInterfaceSflow.cpp
  fboss/cli/fboss2/commands/config/interface/sflow/CmdConfigInterfaceSflow.h
  fboss/cli/fboss2/commands/config/interface/pfc_config/PfcConfigUtils.h
  fboss/cli/fboss2/commands/config/interface/switchport/CmdConfigInterfaceSwitchport.cpp
  fboss/cli/fboss2/commands/config/interface/switchport/CmdConfigInterfaceSwitchport.h
  fboss/cli/fboss2/commands/config/interface/switchport/access/CmdConfigInterfaceSwitchportAccess.cpp
  fboss/cli/fboss2/commands/config/interface/switchport/access/CmdConfigInterfaceSwitchportAccess.h
  fboss/cli/fboss2/commands/config/interface/switchport/access/vlan/CmdConfigInterfaceSwitchportAccessVlan.h
  fboss/cli/fboss2/commands/config/interface/switchport/access/vlan/CmdConfigInterfaceSwitchportAccessVlan.cpp
  fboss/cli/fboss2/commands/config/l2/CmdConfigL2.cpp
  fboss/cli/fboss2/commands/config/l2/CmdConfigL2.h
  fboss/cli/fboss2/commands/config/l2/learning_mode/CmdConfigL2LearningMode.cpp
  fboss/cli/fboss2/commands/config/l2/learning_mode/CmdConfigL2LearningMode.h
  fboss/cli/fboss2/commands/config/load_balancing/CmdConfigLoadBalancing.cpp
  fboss/cli/fboss2/commands/config/load_balancing/CmdConfigLoadBalancing.h
  fboss/cli/fboss2/commands/config/mac/CmdConfigMac.cpp
  fboss/cli/fboss2/commands/config/mac/CmdConfigMac.h
  fboss/cli/fboss2/commands/config/mac/aging_time/CmdConfigMacAgingTime.cpp
  fboss/cli/fboss2/commands/config/mac/aging_time/CmdConfigMacAgingTime.h
  fboss/cli/fboss2/commands/config/protocol/CmdConfigProtocol.cpp
  fboss/cli/fboss2/commands/config/protocol/CmdConfigProtocol.h
  fboss/cli/fboss2/commands/config/protocol/bgp/BgpCliAttrHandlers.h
  fboss/cli/fboss2/commands/config/protocol/bgp/BgpCliValueParsers.h
  fboss/cli/fboss2/commands/config/protocol/bgp/BgpPeerAddr.h
  fboss/cli/fboss2/commands/config/protocol/bgp/BgpConfigSession.cpp
  fboss/cli/fboss2/commands/config/protocol/bgp/BgpConfigSession.h
  fboss/cli/fboss2/commands/config/protocol/bgp/CmdConfigProtocolBgp.cpp
  fboss/cli/fboss2/commands/config/protocol/bgp/CmdConfigProtocolBgp.h
  fboss/cli/fboss2/commands/config/protocol/bgp/global/CmdConfigProtocolBgpGlobal.cpp
  fboss/cli/fboss2/commands/config/protocol/bgp/global/CmdConfigProtocolBgpGlobal.h
  fboss/cli/fboss2/commands/config/protocol/bgp/neighbor/CmdConfigProtocolBgpNeighbor.cpp
  fboss/cli/fboss2/commands/config/protocol/bgp/neighbor/CmdConfigProtocolBgpNeighbor.h
  fboss/cli/fboss2/commands/config/protocol/bgp/peer-group/CmdConfigProtocolBgpPeerGroup.cpp
  fboss/cli/fboss2/commands/config/protocol/bgp/peer-group/CmdConfigProtocolBgpPeerGroup.h
  fboss/cli/fboss2/commands/config/protocol/bgp/policy/CmdConfigProtocolBgpPolicy.cpp
  fboss/cli/fboss2/commands/config/protocol/bgp/policy/CmdConfigProtocolBgpPolicy.h
  fboss/cli/fboss2/commands/config/protocol/bgp/policy/as-path-list/BgpAsPathListCliUtils.h
  fboss/cli/fboss2/commands/config/protocol/bgp/policy/as-path-list/CmdConfigProtocolBgpPolicyAsPathList.cpp
  fboss/cli/fboss2/commands/config/protocol/bgp/policy/as-path-list/CmdConfigProtocolBgpPolicyAsPathList.h
  fboss/cli/fboss2/commands/config/protocol/bgp/policy/community-list/BgpCommunityListCliUtils.h
  fboss/cli/fboss2/commands/config/protocol/bgp/policy/community-list/CmdConfigProtocolBgpPolicyCommunityList.cpp
  fboss/cli/fboss2/commands/config/protocol/bgp/policy/community-list/CmdConfigProtocolBgpPolicyCommunityList.h
  fboss/cli/fboss2/commands/config/protocol/bgp/policy/prefix-list/BgpPrefixListCliUtils.h
  fboss/cli/fboss2/commands/config/protocol/bgp/policy/prefix-list/CmdConfigProtocolBgpPolicyPrefixList.cpp
  fboss/cli/fboss2/commands/config/protocol/bgp/policy/prefix-list/CmdConfigProtocolBgpPolicyPrefixList.h
  fboss/cli/fboss2/commands/config/protocol/bgp/policy/prefix-list/entry/CmdConfigProtocolBgpPolicyPrefixListEntry.cpp
  fboss/cli/fboss2/commands/config/protocol/bgp/policy/prefix-list/entry/CmdConfigProtocolBgpPolicyPrefixListEntry.h
  fboss/cli/fboss2/commands/config/protocol/bgp/policy/routing-policy/CmdConfigProtocolBgpPolicyRoutingPolicy.cpp
  fboss/cli/fboss2/commands/config/protocol/bgp/policy/routing-policy/CmdConfigProtocolBgpPolicyRoutingPolicy.h
  fboss/cli/fboss2/commands/config/protocol/bgp/policy/routing-policy/BgpRoutingPolicyCliUtils.h
  fboss/cli/fboss2/commands/config/protocol/bgp/policy/routing-policy/term/CmdConfigProtocolBgpPolicyRoutingPolicyTerm.cpp
  fboss/cli/fboss2/commands/config/protocol/bgp/policy/routing-policy/term/CmdConfigProtocolBgpPolicyRoutingPolicyTerm.h
  fboss/cli/fboss2/commands/config/protocol/bgp/policy/routing-policy/term/action/CmdConfigProtocolBgpPolicyRoutingPolicyTermAction.cpp
  fboss/cli/fboss2/commands/config/protocol/bgp/policy/routing-policy/term/action/CmdConfigProtocolBgpPolicyRoutingPolicyTermAction.h
  fboss/cli/fboss2/commands/config/protocol/bgp/policy/routing-policy/term/match/CmdConfigProtocolBgpPolicyRoutingPolicyTermMatch.cpp
  fboss/cli/fboss2/commands/config/protocol/bgp/policy/routing-policy/term/match/CmdConfigProtocolBgpPolicyRoutingPolicyTermMatch.h
  fboss/cli/fboss2/commands/config/ptp/CmdConfigPtp.cpp
  fboss/cli/fboss2/commands/config/ptp/CmdConfigPtp.h
  fboss/cli/fboss2/commands/config/ptp/transparent_clock/CmdConfigPtpTransparentClock.cpp
  fboss/cli/fboss2/commands/config/ptp/transparent_clock/CmdConfigPtpTransparentClock.h
  fboss/cli/fboss2/commands/config/qos/CmdConfigQos.cpp
  fboss/cli/fboss2/commands/config/qos/CmdConfigQos.h
  fboss/cli/fboss2/commands/config/qos/buffer_pool/CmdConfigQosBufferPool.cpp
  fboss/cli/fboss2/commands/config/qos/buffer_pool/CmdConfigQosBufferPool.h
  fboss/cli/fboss2/commands/config/QueueConfigUtils.cpp
  fboss/cli/fboss2/commands/config/QueueConfigUtils.h
  fboss/cli/fboss2/commands/config/qos/default_policy/CmdConfigQosDefaultPolicy.cpp
  fboss/cli/fboss2/commands/config/qos/default_policy/CmdConfigQosDefaultPolicy.h
  fboss/cli/fboss2/commands/config/qos/QosPolicyUtils.cpp
  fboss/cli/fboss2/commands/config/qos/QosPolicyUtils.h
  fboss/cli/fboss2/commands/delete/qos/CmdDeleteQos.cpp
  fboss/cli/fboss2/commands/delete/qos/CmdDeleteQos.h
  fboss/cli/fboss2/commands/delete/qos/buffer_pool/CmdDeleteQosBufferPool.cpp
  fboss/cli/fboss2/commands/delete/qos/buffer_pool/CmdDeleteQosBufferPool.h
  fboss/cli/fboss2/commands/delete/qos/default_policy/CmdDeleteQosDefaultPolicy.cpp
  fboss/cli/fboss2/commands/delete/qos/default_policy/CmdDeleteQosDefaultPolicy.h
  fboss/cli/fboss2/commands/delete/qos/queue_config/CmdDeleteQosQueueConfig.cpp
  fboss/cli/fboss2/commands/delete/qos/queue_config/CmdDeleteQosQueueConfig.h
  fboss/cli/fboss2/commands/delete/qos/queue_config/CmdDeleteQosQueueConfigQueueId.cpp
  fboss/cli/fboss2/commands/delete/qos/queue_config/CmdDeleteQosQueueConfigQueueId.h
  fboss/cli/fboss2/commands/config/qos/policy/CmdConfigQosPolicy.cpp
  fboss/cli/fboss2/commands/config/qos/policy/CmdConfigQosPolicy.h
  fboss/cli/fboss2/commands/config/qos/policy/CmdConfigQosPolicyMap.cpp
  fboss/cli/fboss2/commands/config/qos/policy/CmdConfigQosPolicyMap.h
  fboss/cli/fboss2/commands/config/qos/priority_group_policy/CmdConfigQosPriorityGroupPolicy.cpp
  fboss/cli/fboss2/commands/config/qos/priority_group_policy/CmdConfigQosPriorityGroupPolicy.h
  fboss/cli/fboss2/commands/config/qos/priority_group_policy/CmdConfigQosPriorityGroupPolicyGroupId.cpp
  fboss/cli/fboss2/commands/config/qos/priority_group_policy/CmdConfigQosPriorityGroupPolicyGroupId.h
  fboss/cli/fboss2/commands/config/qos/queue_config/CmdConfigQosQueueConfig.cpp
  fboss/cli/fboss2/commands/config/qos/queue_config/CmdConfigQosQueueConfig.h
  fboss/cli/fboss2/commands/config/qos/queue_config/CmdConfigQosQueueConfigQueueId.cpp
  fboss/cli/fboss2/commands/config/qos/queue_config/CmdConfigQosQueueConfigQueueId.h
  fboss/cli/fboss2/commands/config/history/CmdConfigHistory.h
  fboss/cli/fboss2/commands/config/history/CmdConfigHistory.cpp
  fboss/cli/fboss2/commands/config/protocol/static/CmdConfigProtocolStatic.cpp
  fboss/cli/fboss2/commands/config/protocol/static/CmdConfigProtocolStatic.h
  fboss/cli/fboss2/commands/config/protocol/static/route/StaticRouteUtils.h
  fboss/cli/fboss2/commands/config/protocol/static/route/add/CmdConfigProtocolStaticRouteAdd.cpp
  fboss/cli/fboss2/commands/config/protocol/static/route/add/CmdConfigProtocolStaticRouteAdd.h
  fboss/cli/fboss2/commands/config/rollback/CmdConfigRollback.h
  fboss/cli/fboss2/commands/config/rollback/CmdConfigRollback.cpp
  fboss/cli/fboss2/commands/config/srv6/CmdConfigSrv6.cpp
  fboss/cli/fboss2/commands/config/srv6/CmdConfigSrv6.h
  fboss/cli/fboss2/commands/config/srv6/my_sid/CmdConfigSrv6MySid.cpp
  fboss/cli/fboss2/commands/config/srv6/my_sid/CmdConfigSrv6MySid.h
  fboss/cli/fboss2/commands/config/srv6/my_sid/entry/CmdConfigSrv6MySidEntry.cpp
  fboss/cli/fboss2/commands/config/srv6/my_sid/entry/CmdConfigSrv6MySidEntry.h
  fboss/cli/fboss2/commands/config/srv6/utils/Srv6MySidCliUtils.cpp
  fboss/cli/fboss2/commands/config/srv6/utils/Srv6MySidCliUtils.h
  fboss/cli/fboss2/commands/delete/srv6/CmdDeleteSrv6.cpp
  fboss/cli/fboss2/commands/delete/srv6/CmdDeleteSrv6.h
  fboss/cli/fboss2/commands/delete/srv6/my_sid/CmdDeleteSrv6MySid.cpp
  fboss/cli/fboss2/commands/delete/srv6/my_sid/CmdDeleteSrv6MySid.h
  fboss/cli/fboss2/commands/delete/srv6/my_sid/entry/CmdDeleteSrv6MySidEntry.cpp
  fboss/cli/fboss2/commands/delete/srv6/my_sid/entry/CmdDeleteSrv6MySidEntry.h
  fboss/cli/fboss2/commands/config/session/CmdConfigSessionClear.h
  fboss/cli/fboss2/commands/config/session/CmdConfigSessionClear.cpp
  fboss/cli/fboss2/commands/config/session/CmdConfigSessionCommit.h
  fboss/cli/fboss2/commands/config/session/CmdConfigSessionCommit.cpp
  fboss/cli/fboss2/commands/config/session/CmdConfigSessionDiff.h
  fboss/cli/fboss2/commands/config/session/CmdConfigSessionDiff.cpp
  fboss/cli/fboss2/commands/config/session/CmdConfigSessionRebase.h
  fboss/cli/fboss2/commands/config/session/CmdConfigSessionRebase.cpp
  fboss/cli/fboss2/commands/config/mirror/CmdConfigMirror.cpp
  fboss/cli/fboss2/commands/config/mirror/CmdConfigMirror.h
  fboss/cli/fboss2/commands/config/sflow_collector/CmdConfigSflowCollector.cpp
  fboss/cli/fboss2/commands/config/sflow_collector/CmdConfigSflowCollector.h
  fboss/cli/fboss2/commands/config/traffic_counter/CmdConfigTrafficCounter.cpp
  fboss/cli/fboss2/commands/config/traffic_counter/CmdConfigTrafficCounter.h
  fboss/cli/fboss2/commands/config/tunnel/CmdConfigTunnel.cpp
  fboss/cli/fboss2/commands/config/tunnel/CmdConfigTunnel.h
  fboss/cli/fboss2/commands/config/tunnel/ip_in_ip/CmdConfigTunnelIpInIp.cpp
  fboss/cli/fboss2/commands/config/tunnel/ip_in_ip/CmdConfigTunnelIpInIp.h
  fboss/cli/fboss2/commands/config/tunnel/ip_in_ip/TunnelIpInIpConfigUtils.cpp
  fboss/cli/fboss2/commands/config/tunnel/ip_in_ip/TunnelIpInIpConfigUtils.h
  fboss/cli/fboss2/commands/config/tunnel/ip_in_ip/decap/CmdConfigTunnelIpInIpDecap.cpp
  fboss/cli/fboss2/commands/config/tunnel/ip_in_ip/decap/CmdConfigTunnelIpInIpDecap.h
  fboss/cli/fboss2/commands/config/tunnel/ip_in_ip/encap/CmdConfigTunnelIpInIpEncap.cpp
  fboss/cli/fboss2/commands/config/tunnel/ip_in_ip/encap/CmdConfigTunnelIpInIpEncap.h
  fboss/cli/fboss2/commands/config/tunnel/srv6/CmdConfigTunnelSrv6.cpp
  fboss/cli/fboss2/commands/config/tunnel/srv6/CmdConfigTunnelSrv6.h
  fboss/cli/fboss2/commands/config/tunnel/srv6/TunnelSrv6ConfigUtils.cpp
  fboss/cli/fboss2/commands/config/tunnel/srv6/TunnelSrv6ConfigUtils.h
  fboss/cli/fboss2/commands/config/tunnel/srv6/decap/CmdConfigTunnelSrv6Decap.cpp
  fboss/cli/fboss2/commands/config/tunnel/srv6/decap/CmdConfigTunnelSrv6Decap.h
  fboss/cli/fboss2/commands/config/tunnel/srv6/encap/CmdConfigTunnelSrv6Encap.cpp
  fboss/cli/fboss2/commands/config/tunnel/srv6/encap/CmdConfigTunnelSrv6Encap.h
  fboss/cli/fboss2/commands/config/vlan/CmdConfigVlan.cpp
  fboss/cli/fboss2/commands/config/vlan/CmdConfigVlan.h
  fboss/cli/fboss2/commands/config/vlan/CmdConfigVlanDefault.cpp
  fboss/cli/fboss2/commands/config/vlan/CmdConfigVlanDefault.h
  fboss/cli/fboss2/commands/config/vlan/VlanManager.cpp
  fboss/cli/fboss2/commands/config/vlan/VlanManager.h
  fboss/cli/fboss2/commands/config/vlan/port/CmdConfigVlanPort.cpp
  fboss/cli/fboss2/commands/config/vlan/port/CmdConfigVlanPort.h
  fboss/cli/fboss2/commands/config/vlan/port/tagging_mode/CmdConfigVlanPortTaggingMode.h
  fboss/cli/fboss2/commands/config/vlan/port/tagging_mode/CmdConfigVlanPortTaggingMode.cpp
  fboss/cli/fboss2/commands/config/vlan/static_mac/CmdConfigVlanStaticMac.cpp
  fboss/cli/fboss2/commands/config/vlan/static_mac/CmdConfigVlanStaticMac.h
  fboss/cli/fboss2/commands/config/vlan/static_mac/add/CmdConfigVlanStaticMacAdd.h
  fboss/cli/fboss2/commands/config/vlan/static_mac/add/CmdConfigVlanStaticMacAdd.cpp
  fboss/cli/fboss2/commands/config/vlan/static_mac/delete/CmdConfigVlanStaticMacDelete.h
  fboss/cli/fboss2/commands/config/vlan/static_mac/delete/CmdConfigVlanStaticMacDelete.cpp
  fboss/cli/fboss2/commands/delete/acl/CmdDeleteAcl.cpp
  fboss/cli/fboss2/commands/delete/acl/CmdDeleteAcl.h
  fboss/cli/fboss2/commands/delete/acl/rule/CmdDeleteAclRule.cpp
  fboss/cli/fboss2/commands/delete/acl/rule/CmdDeleteAclRule.h
  fboss/cli/fboss2/commands/delete/acl/table/CmdDeleteAclTable.cpp
  fboss/cli/fboss2/commands/delete/acl/table/CmdDeleteAclTable.h
  fboss/cli/fboss2/commands/delete/aggregate_port/CmdDeleteAggregatePort.cpp
  fboss/cli/fboss2/commands/delete/aggregate_port/CmdDeleteAggregatePort.h
  fboss/cli/fboss2/commands/delete/copp/traffic_policy/CmdDeleteCoppTrafficPolicy.cpp
  fboss/cli/fboss2/commands/delete/copp/traffic_policy/CmdDeleteCoppTrafficPolicy.h
  fboss/cli/fboss2/commands/delete/copp/traffic_policy/match/CmdDeleteCoppTrafficPolicyMatch.cpp
  fboss/cli/fboss2/commands/delete/copp/traffic_policy/match/CmdDeleteCoppTrafficPolicyMatch.h
  fboss/cli/fboss2/commands/delete/copp/traffic_policy/match/action/CmdDeleteCoppTrafficPolicyMatchAction.cpp
  fboss/cli/fboss2/commands/delete/copp/traffic_policy/match/action/CmdDeleteCoppTrafficPolicyMatchAction.h
  fboss/cli/fboss2/commands/delete/data_plane/CmdDeleteDataPlane.cpp
  fboss/cli/fboss2/commands/delete/data_plane/CmdDeleteDataPlane.h
  fboss/cli/fboss2/commands/delete/data_plane/traffic_policy/CmdDeleteDataPlaneTrafficPolicy.cpp
  fboss/cli/fboss2/commands/delete/data_plane/traffic_policy/CmdDeleteDataPlaneTrafficPolicy.h
  fboss/cli/fboss2/commands/delete/data_plane/traffic_policy/match/CmdDeleteDataPlaneTrafficPolicyMatch.cpp
  fboss/cli/fboss2/commands/delete/data_plane/traffic_policy/match/CmdDeleteDataPlaneTrafficPolicyMatch.h
  fboss/cli/fboss2/commands/delete/data_plane/traffic_policy/match/action/CmdDeleteDataPlaneTrafficPolicyMatchAction.cpp
  fboss/cli/fboss2/commands/delete/data_plane/traffic_policy/match/action/CmdDeleteDataPlaneTrafficPolicyMatchAction.h
  fboss/cli/fboss2/commands/delete/dhcp/CmdDeleteDhcp.cpp
  fboss/cli/fboss2/commands/delete/dhcp/CmdDeleteDhcp.h
  fboss/cli/fboss2/commands/delete/dhcp/relay_source_override/CmdDeleteDhcpRelaySourceOverride.cpp
  fboss/cli/fboss2/commands/delete/dhcp/relay_source_override/CmdDeleteDhcpRelaySourceOverride.h
  fboss/cli/fboss2/commands/delete/dhcp/reply_source_override/CmdDeleteDhcpReplySourceOverride.cpp
  fboss/cli/fboss2/commands/delete/dhcp/reply_source_override/CmdDeleteDhcpReplySourceOverride.h
  fboss/cli/fboss2/commands/delete/interface/CmdDeleteInterface.cpp
  fboss/cli/fboss2/commands/delete/interface/CmdDeleteInterface.h
  fboss/cli/fboss2/commands/delete/interface/dhcp/CmdDeleteInterfaceDhcp.cpp
  fboss/cli/fboss2/commands/delete/interface/dhcp/CmdDeleteInterfaceDhcp.h
  fboss/cli/fboss2/commands/delete/interface/dhcp/relay/CmdDeleteInterfaceDhcpRelay.cpp
  fboss/cli/fboss2/commands/delete/interface/dhcp/relay/CmdDeleteInterfaceDhcpRelay.h
  fboss/cli/fboss2/commands/delete/interface/ipv6/CmdDeleteInterfaceIpv6.cpp
  fboss/cli/fboss2/commands/delete/interface/ipv6/CmdDeleteInterfaceIpv6.h
  fboss/cli/fboss2/commands/delete/interface/ipv6/ndp/CmdDeleteInterfaceIpv6Ndp.cpp
  fboss/cli/fboss2/commands/delete/interface/ipv6/ndp/CmdDeleteInterfaceIpv6Ndp.h
  fboss/cli/fboss2/commands/delete/interface/mirror/CmdDeleteInterfaceMirror.cpp
  fboss/cli/fboss2/commands/delete/interface/mirror/CmdDeleteInterfaceMirror.h
  fboss/cli/fboss2/commands/delete/interface/pfc_config/CmdDeleteInterfacePfcConfig.cpp
  fboss/cli/fboss2/commands/delete/interface/pfc_config/CmdDeleteInterfacePfcConfig.h
  fboss/cli/fboss2/commands/delete/interface/sflow/CmdDeleteInterfaceSflow.cpp
  fboss/cli/fboss2/commands/delete/interface/sflow/CmdDeleteInterfaceSflow.h
  fboss/cli/fboss2/commands/delete/load_balancing/CmdDeleteLoadBalancing.cpp
  fboss/cli/fboss2/commands/delete/load_balancing/CmdDeleteLoadBalancing.h
  fboss/cli/fboss2/commands/delete/protocol/CmdDeleteProtocol.cpp
  fboss/cli/fboss2/commands/delete/protocol/bgp/CmdDeleteProtocolBgp.cpp
  fboss/cli/fboss2/commands/delete/protocol/bgp/CmdDeleteProtocolBgp.h
  fboss/cli/fboss2/commands/delete/protocol/bgp/neighbor/CmdDeleteProtocolBgpNeighbor.cpp
  fboss/cli/fboss2/commands/delete/protocol/bgp/neighbor/CmdDeleteProtocolBgpNeighbor.h
  fboss/cli/fboss2/commands/delete/protocol/bgp/peer-group/CmdDeleteProtocolBgpPeerGroup.cpp
  fboss/cli/fboss2/commands/delete/protocol/bgp/peer-group/CmdDeleteProtocolBgpPeerGroup.h
  fboss/cli/fboss2/commands/delete/protocol/bgp/policy/CmdDeleteProtocolBgpPolicy.cpp
  fboss/cli/fboss2/commands/delete/protocol/bgp/policy/CmdDeleteProtocolBgpPolicy.h
  fboss/cli/fboss2/commands/delete/protocol/bgp/policy/as-path-list/CmdDeleteProtocolBgpPolicyAsPathList.cpp
  fboss/cli/fboss2/commands/delete/protocol/bgp/policy/as-path-list/CmdDeleteProtocolBgpPolicyAsPathList.h
  fboss/cli/fboss2/commands/delete/protocol/bgp/policy/community-list/CmdDeleteProtocolBgpPolicyCommunityList.cpp
  fboss/cli/fboss2/commands/delete/protocol/bgp/policy/community-list/CmdDeleteProtocolBgpPolicyCommunityList.h
  fboss/cli/fboss2/commands/delete/protocol/bgp/policy/prefix-list/CmdDeleteProtocolBgpPolicyPrefixList.cpp
  fboss/cli/fboss2/commands/delete/protocol/bgp/policy/prefix-list/CmdDeleteProtocolBgpPolicyPrefixList.h
  fboss/cli/fboss2/commands/delete/protocol/bgp/policy/routing-policy/CmdDeleteProtocolBgpPolicyRoutingPolicy.cpp
  fboss/cli/fboss2/commands/delete/protocol/bgp/policy/routing-policy/CmdDeleteProtocolBgpPolicyRoutingPolicy.h
  fboss/cli/fboss2/commands/delete/protocol/bgp/policy/routing-policy/term/CmdDeleteProtocolBgpPolicyRoutingPolicyTerm.cpp
  fboss/cli/fboss2/commands/delete/protocol/bgp/policy/routing-policy/term/CmdDeleteProtocolBgpPolicyRoutingPolicyTerm.h
  fboss/cli/fboss2/commands/delete/protocol/CmdDeleteProtocol.h
  fboss/cli/fboss2/commands/delete/protocol/static/CmdDeleteProtocolStatic.cpp
  fboss/cli/fboss2/commands/delete/protocol/static/CmdDeleteProtocolStatic.h
  fboss/cli/fboss2/commands/delete/protocol/static/route/CmdDeleteProtocolStaticRoute.cpp
  fboss/cli/fboss2/commands/delete/protocol/static/route/CmdDeleteProtocolStaticRoute.h
  fboss/cli/fboss2/commands/delete/arp/CmdDeleteArp.cpp
  fboss/cli/fboss2/commands/delete/arp/CmdDeleteArp.h
  fboss/cli/fboss2/commands/delete/copp/CmdDeleteCopp.cpp
  fboss/cli/fboss2/commands/delete/copp/CmdDeleteCopp.h
  fboss/cli/fboss2/commands/delete/copp/queue/CmdDeleteCoppQueue.cpp
  fboss/cli/fboss2/commands/delete/copp/queue/CmdDeleteCoppQueue.h
  fboss/cli/fboss2/commands/delete/copp/reason/CmdDeleteCoppReason.cpp
  fboss/cli/fboss2/commands/delete/copp/reason/CmdDeleteCoppReason.h
  fboss/cli/fboss2/commands/delete/qos/policy/CmdDeleteQosPolicy.cpp
  fboss/cli/fboss2/commands/delete/qos/policy/CmdDeleteQosPolicy.h
  fboss/cli/fboss2/commands/delete/qos/policy/CmdDeleteQosPolicyMap.cpp
  fboss/cli/fboss2/commands/delete/qos/policy/CmdDeleteQosPolicyMap.h
  fboss/cli/fboss2/commands/delete/qos/priority_group_policy/CmdDeleteQosPriorityGroupPolicy.cpp
  fboss/cli/fboss2/commands/delete/qos/priority_group_policy/CmdDeleteQosPriorityGroupPolicy.h
  fboss/cli/fboss2/commands/delete/mirror/CmdDeleteMirror.cpp
  fboss/cli/fboss2/commands/delete/mirror/CmdDeleteMirror.h
  fboss/cli/fboss2/commands/delete/switch/CmdDeleteSwitch.cpp
  fboss/cli/fboss2/commands/delete/switch/CmdDeleteSwitch.h
  fboss/cli/fboss2/commands/delete/switch/admin_distance/CmdDeleteAdminDistance.cpp
  fboss/cli/fboss2/commands/delete/switch/admin_distance/CmdDeleteAdminDistance.h
  fboss/cli/fboss2/commands/delete/switch/icmpv4_unavailable_src_addr/CmdDeleteIcmpV4UnavailableSrcAddr.cpp
  fboss/cli/fboss2/commands/delete/switch/icmpv4_unavailable_src_addr/CmdDeleteIcmpV4UnavailableSrcAddr.h
  fboss/cli/fboss2/commands/delete/sflow_collector/CmdDeleteSflowCollector.cpp
  fboss/cli/fboss2/commands/delete/sflow_collector/CmdDeleteSflowCollector.h
  fboss/cli/fboss2/commands/delete/traffic_counter/CmdDeleteTrafficCounter.cpp
  fboss/cli/fboss2/commands/delete/traffic_counter/CmdDeleteTrafficCounter.h
  fboss/cli/fboss2/commands/delete/tunnel/CmdDeleteTunnel.cpp
  fboss/cli/fboss2/commands/delete/tunnel/CmdDeleteTunnel.h
  fboss/cli/fboss2/commands/delete/tunnel/ip_in_ip/CmdDeleteTunnelIpInIp.cpp
  fboss/cli/fboss2/commands/delete/tunnel/ip_in_ip/CmdDeleteTunnelIpInIp.h
  fboss/cli/fboss2/commands/delete/tunnel/ip_in_ip/TunnelIpInIpDeleteUtils.cpp
  fboss/cli/fboss2/commands/delete/tunnel/ip_in_ip/TunnelIpInIpDeleteUtils.h
  fboss/cli/fboss2/commands/delete/tunnel/ip_in_ip/decap/CmdDeleteTunnelIpInIpDecap.cpp
  fboss/cli/fboss2/commands/delete/tunnel/ip_in_ip/decap/CmdDeleteTunnelIpInIpDecap.h
  fboss/cli/fboss2/commands/delete/tunnel/ip_in_ip/encap/CmdDeleteTunnelIpInIpEncap.cpp
  fboss/cli/fboss2/commands/delete/tunnel/ip_in_ip/encap/CmdDeleteTunnelIpInIpEncap.h
  fboss/cli/fboss2/commands/delete/tunnel/srv6/CmdDeleteTunnelSrv6.cpp
  fboss/cli/fboss2/commands/delete/tunnel/srv6/CmdDeleteTunnelSrv6.h
  fboss/cli/fboss2/commands/delete/tunnel/srv6/TunnelSrv6DeleteUtils.cpp
  fboss/cli/fboss2/commands/delete/tunnel/srv6/TunnelSrv6DeleteUtils.h
  fboss/cli/fboss2/commands/delete/tunnel/srv6/decap/CmdDeleteTunnelSrv6Decap.cpp
  fboss/cli/fboss2/commands/delete/tunnel/srv6/decap/CmdDeleteTunnelSrv6Decap.h
  fboss/cli/fboss2/commands/delete/tunnel/srv6/encap/CmdDeleteTunnelSrv6Encap.cpp
  fboss/cli/fboss2/commands/delete/tunnel/srv6/encap/CmdDeleteTunnelSrv6Encap.h
  fboss/cli/fboss2/commands/delete/vlan/CmdDeleteVlan.cpp
  fboss/cli/fboss2/commands/delete/vlan/CmdDeleteVlan.h
  fboss/cli/fboss2/session/AgentConfigDomain.cpp
  fboss/cli/fboss2/session/AgentConfigDomain.h
  fboss/cli/fboss2/session/AgentServiceController.cpp
  fboss/cli/fboss2/session/AgentServiceController.h
  fboss/cli/fboss2/session/BgpConfigDomain.cpp
  fboss/cli/fboss2/session/BgpConfigDomain.h
  fboss/cli/fboss2/session/BgpServiceController.h
  fboss/cli/fboss2/session/ConfigDomain.h
  fboss/cli/fboss2/session/ConfigDomainRegistry.cpp
  fboss/cli/fboss2/session/ConfigDomainRegistry.h
  fboss/cli/fboss2/session/ConfigFileManager.cpp
  fboss/cli/fboss2/session/ConfigFileManager.h
  fboss/cli/fboss2/session/ConfigSession.cpp
  fboss/cli/fboss2/session/ConfigSession.h
  fboss/cli/fboss2/session/Git.cpp
  fboss/cli/fboss2/session/Git.h
  fboss/cli/fboss2/session/RestartOnlyConfigDomain-defs.h
  fboss/cli/fboss2/session/RestartOnlyConfigDomain.h
  fboss/cli/fboss2/session/RestartOnlyServiceController.cpp
  fboss/cli/fboss2/session/RestartOnlyServiceController.h
  fboss/cli/fboss2/session/SystemdInterface.cpp
  fboss/cli/fboss2/session/SystemdInterface.h
  fboss/cli/fboss2/session/SystemdSequencer.cpp
  fboss/cli/fboss2/session/SystemdSequencer.h
  fboss/cli/fboss2/session/TypedConfigDomain-defs.h
  fboss/cli/fboss2/session/TypedConfigDomain.h
  fboss/cli/fboss2/utils/InterfaceList.cpp
  fboss/cli/fboss2/utils/InterfaceList.h
  fboss/cli/fboss2/utils/SessionPortMap.cpp
  fboss/cli/fboss2/utils/SessionPortMap.h
  fboss/cli/fboss2/CmdListConfig.cpp
)

target_link_libraries(fboss2_config_lib
  cli_metadata
  fboss2_lib
  fboss2_config_file_utils
  fboss_agent_config_utils
  agent_dir_util
  common_file_utils
  switch_config_cpp2
  bgp_config_cpp2
  switchinfo_utils
  platform_mapping
  Boost::regex
  Folly::folly
)

add_executable(fboss2-dev
  fboss/cli/fboss2/Main.cpp
  fboss/cli/fboss2/oss/config/CmdListImpl.cpp
  fboss/cli/fboss2/utils/CmdInitUtils.cpp
)

target_link_libraries(fboss2-dev
  fboss2_config_lib
  fboss2_lib
  Folly::folly
)

install(TARGETS fboss2-dev)
