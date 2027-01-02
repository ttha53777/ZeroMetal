add_executable(
  zerometal_unit_tests
  actuator_controller_test.cpp
  boot_options_test.cpp
  can_frame_test.cpp
  can_log_test.cpp
  capture_test.cpp
  checks_test.cpp
  cli_test.cpp
  config_file_test.cpp
  duration_histogram_test.cpp
  duration_test.cpp
  ecu_report_test.cpp
  ecu_test.cpp
  event_test.cpp
  fault_test.cpp
  faulty_transport_test.cpp
  file_descriptor_test.cpp
  in_memory_transport_test.cpp
  machine_monitor_test.cpp
  output_file_test.cpp
  periodic_schedule_test.cpp
  protocol_test.cpp
  replay_test.cpp
  safety_state_machine_test.cpp
  simulated_clock_test.cpp
  summary_test.cpp
  trace_test.cpp
  value_monitor_test.cpp
  vehicle_model_test.cpp
  vehicle_status_test.cpp
  version_test.cpp)
target_link_libraries(
  zerometal_unit_tests
  PRIVATE zerometal::ecu
          zerometal::fault
          zerometal::safety
          zerometal::transport
          zerometal_benchmark_summary
          zerometal_cli_lib
          zerometal_ecus
          zerometal_warnings
          GTest::gtest_main)
target_compile_definitions(zerometal_unit_tests PRIVATE ZEROMETAL_EXPECTED_VERSION="${PROJECT_VERSION}"
                                                        ZEROMETAL_CONFIGS="${PROJECT_SOURCE_DIR}/configs")
zerometal_enable_static_analysis(zerometal_unit_tests)

gtest_discover_tests(zerometal_unit_tests PROPERTIES LABELS unit)
