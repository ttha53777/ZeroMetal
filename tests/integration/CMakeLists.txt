# Process-level checks of the built executable.
add_test(NAME cli.version COMMAND zerometal --version)
set_tests_properties(cli.version PROPERTIES PASS_REGULAR_EXPRESSION "^zerometal ${PROJECT_VERSION}\n$" LABELS
                                                                    integration)

add_test(NAME cli.unknown_command_fails COMMAND zerometal unknown)
set_tests_properties(cli.unknown_command_fails PROPERTIES WILL_FAIL TRUE LABELS integration)

add_executable(zerometal_simulation_tests driving_test.cpp simulated_vehicle_test.cpp)
target_include_directories(zerometal_simulation_tests PRIVATE "${PROJECT_SOURCE_DIR}/tests/support")
target_link_libraries(zerometal_simulation_tests PRIVATE zerometal_ecus zerometal::fault zerometal_warnings GTest::gtest_main)
zerometal_enable_static_analysis(zerometal_simulation_tests)
gtest_discover_tests(zerometal_simulation_tests PROPERTIES LABELS integration)

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  add_executable(zerometal_runtime_tests runtime_test.cpp)
  target_link_libraries(zerometal_runtime_tests PRIVATE zerometal::runtime zerometal_warnings GTest::gtest_main)
  target_include_directories(zerometal_runtime_tests PRIVATE "${PROJECT_SOURCE_DIR}/tests/support")
  zerometal_enable_static_analysis(zerometal_runtime_tests)
  gtest_discover_tests(zerometal_runtime_tests PROPERTIES LABELS integration)

  add_executable(zerometal_control_tests control_socket_test.cpp)
  target_link_libraries(zerometal_control_tests PRIVATE zerometal_cli_lib zerometal_warnings GTest::gtest_main)
  zerometal_enable_static_analysis(zerometal_control_tests)
  gtest_discover_tests(zerometal_control_tests PROPERTIES LABELS integration TIMEOUT 30)

  add_executable(zerometal_socketcan_tests cli_process_test.cpp ecu_process_test.cpp gateway_process_test.cpp
                                           milestone_test.cpp socketcan_transport_test.cpp)
  target_link_libraries(
    zerometal_socketcan_tests PRIVATE zerometal_cli_lib zerometal::ecu zerometal::runtime zerometal_warnings
                                      nlohmann_json::nlohmann_json GTest::gtest_main)
  target_compile_definitions(
    zerometal_socketcan_tests
    PRIVATE ZEROMETAL_BRAKING_ECU="$<TARGET_FILE:zerometal-braking>"
            ZEROMETAL_PROPULSION_ECU="$<TARGET_FILE:zerometal-propulsion>"
            ZEROMETAL_SAFETY_ECU="$<TARGET_FILE:zerometal-safety>"
            ZEROMETAL_CONFIGS="${PROJECT_SOURCE_DIR}/configs"
            ZEROMETAL_CLI="$<TARGET_FILE:zerometal>"
            ZEROMETAL_CRUISE_CONTROL="$<TARGET_FILE:cruise-control>"
            ZEROMETAL_SPEED_SENSOR="$<TARGET_FILE:speed-sensor>")
  add_dependencies(zerometal_socketcan_tests cruise-control speed-sensor zerometal zerometal-braking zerometal-gateway zerometal-plant zerometal-propulsion
                   zerometal-safety)
  target_include_directories(zerometal_socketcan_tests PRIVATE "${PROJECT_SOURCE_DIR}/tests/support")
  zerometal_enable_static_analysis(zerometal_socketcan_tests)

  # The tests share one bus, so they must not run at the same time as each other. The longest takes 30 s;
  # the timeout also ends a test whose output is held open by a process that was left behind.
  gtest_discover_tests(zerometal_socketcan_tests PROPERTIES LABELS integration RESOURCE_LOCK can_interface TIMEOUT 90)

  # Checks that the measurements run, not their values.
  add_test(NAME measure.quick COMMAND sh -c "[ -n \"$ZEROMETAL_TEST_CAN_INTERFACE\" ] || exit 77
                                             exec \"$0\" \"$ZEROMETAL_TEST_CAN_INTERFACE\" --quick" $<TARGET_FILE:zerometal-measure>)
  set_tests_properties(measure.quick PROPERTIES LABELS integration RESOURCE_LOCK can_interface TIMEOUT 90
                                                SKIP_RETURN_CODE 77)
endif()
