configure_file(core/version_config.hpp.in "${CMAKE_CURRENT_BINARY_DIR}/generated/zerometal/version_config.hpp" @ONLY)

add_library(zerometal_core core/can_frame.cpp core/duration.cpp core/file_descriptor.cpp core/simulated_clock.cpp core/version.cpp)
add_library(zerometal::core ALIAS zerometal_core)

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  target_sources(zerometal_core PRIVATE core/message_socket.cpp)
endif()

target_include_directories(
  zerometal_core
  PUBLIC "${PROJECT_SOURCE_DIR}/include"
  PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")
target_compile_features(zerometal_core PUBLIC cxx_std_20)
target_link_libraries(zerometal_core PRIVATE zerometal_warnings)
zerometal_enable_static_analysis(zerometal_core)

add_library(zerometal_transport transport/can_log.cpp transport/in_memory_transport.cpp)
add_library(zerometal::transport ALIAS zerometal_transport)

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  target_sources(zerometal_transport PRIVATE transport/socketcan_transport.cpp)
endif()

target_link_libraries(
  zerometal_transport
  PUBLIC zerometal::core
  PRIVATE zerometal_warnings)
zerometal_enable_static_analysis(zerometal_transport)

add_library(zerometal_fault fault/fault.cpp fault/faulty_transport.cpp)
add_library(zerometal::fault ALIAS zerometal_fault)

target_link_libraries(
  zerometal_fault
  PUBLIC zerometal::transport
  PRIVATE zerometal_warnings)
zerometal_enable_static_analysis(zerometal_fault)

add_library(zerometal_safety safety/safety_state_machine.cpp safety/value_monitor.cpp)
add_library(zerometal::safety ALIAS zerometal_safety)

target_link_libraries(
  zerometal_safety
  PUBLIC zerometal::core
  PRIVATE zerometal_warnings)
zerometal_enable_static_analysis(zerometal_safety)

add_library(zerometal_observability observability/duration_histogram.cpp)
add_library(zerometal::observability ALIAS zerometal_observability)

target_link_libraries(
  zerometal_observability
  PUBLIC zerometal::core
  PRIVATE zerometal_warnings)
zerometal_enable_static_analysis(zerometal_observability)

add_library(zerometal_ecu ecu/capture.cpp ecu/ecu.cpp ecu/ecu_report.cpp ecu/periodic_schedule.cpp ecu/protocol.cpp
                          ecu/replay.cpp)
add_library(zerometal::ecu ALIAS zerometal_ecu)

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  target_sources(zerometal_ecu PRIVATE ecu/ecu_main.cpp)
endif()
target_link_libraries(
  zerometal_ecu
  PUBLIC zerometal::fault zerometal::observability zerometal::transport
  PRIVATE zerometal_warnings)
zerometal_enable_static_analysis(zerometal_ecu)

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  add_library(zerometal_runtime runtime/child_process.cpp runtime/runtime.cpp)
  add_library(zerometal::runtime ALIAS zerometal_runtime)

  target_link_libraries(
    zerometal_runtime
    PUBLIC zerometal::core
    PRIVATE zerometal_warnings)
  zerometal_enable_static_analysis(zerometal_runtime)
endif()
