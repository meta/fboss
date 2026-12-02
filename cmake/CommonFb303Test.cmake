# CMake to build tests in common/fb303/cpp/test

# In general, libraries and binaries in fboss/foo/bar are built by
# cmake/FooBar.cmake

add_executable(fb303_facebook_base2_test
  fboss/util/oss/TestMain.cpp
  common/fb303/cpp/test/FacebookBase2Test.cpp
)

target_link_libraries(fb303_facebook_base2_test
  fb303_cpp2
  fb303::fb303
  FBThrift::thriftcpp2
  Folly::folly
  ${GTEST}
  ${LIBGMOCK_LIBRARIES}
)

gtest_discover_tests(fb303_facebook_base2_test)
