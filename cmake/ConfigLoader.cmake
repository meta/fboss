thrift_add_library(
  config_control_cpp2
  fboss/lib/config_loader/if/config_control.thrift
  LANGUAGE cpp2
  OPTIONS
    json
)

add_library(thrift_config_utils
  fboss/configs/platforms/generic/forwarding_stack/utils/ThriftConfigUtils.cpp
  fboss/configs/platforms/generic/forwarding_stack/utils/ThriftConfigUtils.h
)

target_link_libraries(thrift_config_utils
  PUBLIC
    fboss_error
    Folly::folly
    thrift::rpc
)

add_library(config_loader
  fboss/lib/config_loader/ConfigLoader.cpp
  fboss/lib/config_loader/ConfigLoader.h
)

target_link_libraries(config_loader
  PUBLIC
    config_control_cpp2
    thrift_config_utils
  PRIVATE
    Folly::folly
)

add_library(config_control_flag
  fboss/lib/config_loader/ConfigControlFlag.cpp
  fboss/lib/config_loader/ConfigControlFlag.h
)

target_link_libraries(config_control_flag PUBLIC gflags)
