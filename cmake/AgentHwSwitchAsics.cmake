# CMake to build libraries and binaries in fboss/agent/hw/switch_asics

# In general, libraries and binaries in fboss/foo/bar are built by
# cmake/FooBar.cmake

add_library(version_util
    fboss/agent/hw/sai/impl/util.cpp
)

add_library(switch_asics
  fboss/agent/hw/switch_asics/FakeAsic.h
  fboss/agent/hw/switch_asics/EbroAsic.cpp
  fboss/agent/hw/switch_asics/YubaAsic.cpp
  fboss/agent/hw/switch_asics/HwAsic.cpp
  fboss/agent/hw/switch_asics/HwAsic.h
  fboss/agent/hw/switch_asics/TomahawkUltra1Asic.cpp
  fboss/agent/hw/switch_asics/Tomahawk6Asic.cpp
  fboss/agent/hw/switch_asics/Tomahawk5Asic.cpp
  fboss/agent/hw/switch_asics/Tomahawk4Asic.cpp
  fboss/agent/hw/switch_asics/Tomahawk3Asic.cpp
  fboss/agent/hw/switch_asics/TomahawkAsic.cpp
  fboss/agent/hw/switch_asics/CredoPhyAsic.cpp
  fboss/agent/hw/switch_asics/Agera3PhyAsic.cpp
  fboss/agent/hw/switch_asics/Jericho2Asic.cpp
  fboss/agent/hw/switch_asics/Jericho3Asic.cpp
  fboss/agent/hw/switch_asics/Jericho4Asic.cpp
  fboss/agent/hw/switch_asics/RamonAsic.cpp
  fboss/agent/hw/switch_asics/Ramon3Asic.cpp
  fboss/agent/hw/switch_asics/ChenabAsic.cpp
  fboss/agent/hw/switch_asics/Chenab2Asic.cpp
  fboss/agent/hw/switch_asics/BroadcomXgsAsic.cpp
  fboss/agent/hw/switch_asics/G202xAsic.cpp
  fboss/agent/hw/switch_asics/P200Asic.cpp
  fboss/agent/hw/switch_asics/Qumran4DAsic.cpp
)

target_link_libraries(switch_asics
  agent_features
  fboss_error
  fboss_cpp2
  fboss_types
  phy_cpp2
  switch_config_cpp2
  version_util
)

add_executable(switch_asic_tests
  fboss/agent/hw/switch_asics/tests/AcceptedValuesTests.cpp
  fboss/agent/hw/switch_asics/tests/Jericho3AsicTests.cpp
  fboss/agent/hw/switch_asics/tests/MonitoredObjectFeatureTests.cpp
  fboss/agent/hw/switch_asics/tests/Qumran4DAsicTests.cpp
  fboss/agent/hw/switch_asics/tests/SaiSdkVersionTests.cpp
)

target_link_libraries(switch_asic_tests
  switch_asics
  agent_features
  switch_config_cpp2
  Folly::folly
  ${GTEST}
  ${LIBGMOCK_LIBRARIES}
)

gtest_discover_tests(switch_asic_tests)
