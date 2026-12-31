# Process-level checks of the built executable.
add_test(NAME cli.version COMMAND zerometal --version)
set_tests_properties(cli.version PROPERTIES PASS_REGULAR_EXPRESSION "^zerometal ${PROJECT_VERSION}\n$" LABELS
                                                                    integration)

add_test(NAME cli.unknown_command_fails COMMAND zerometal boot)
set_tests_properties(cli.unknown_command_fails PROPERTIES WILL_FAIL TRUE LABELS integration)

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  add_executable(zerometal_socketcan_tests socketcan_transport_test.cpp)
  target_link_libraries(zerometal_socketcan_tests PRIVATE zerometal::transport zerometal_warnings GTest::gtest_main)
  zerometal_enable_static_analysis(zerometal_socketcan_tests)

  # The tests share one bus, so they must not run at the same time as each other.
  gtest_discover_tests(zerometal_socketcan_tests PROPERTIES LABELS integration RESOURCE_LOCK can_interface)
endif()
