# Command handling lives in a library so it can be tested without spawning a process.
add_library(zerometal_cli_lib boot_options.cpp checks.cpp cli.cpp config_file.cpp event.cpp event_log.cpp machine_monitor.cpp output_file.cpp trace.cpp vehicle_config.cpp vehicle_status.cpp)
target_include_directories(zerometal_cli_lib PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(
  zerometal_cli_lib
  PUBLIC zerometal::ecu zerometal::fault zerometal::safety
  PRIVATE nlohmann_json::nlohmann_json zerometal_ecus zerometal_warnings)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  target_sources(zerometal_cli_lib PRIVATE boot.cpp control.cpp bus_watcher.cpp control_socket.cpp recorder.cpp replay.cpp status.cpp
                                           stop_signal.cpp supervisor.cpp trace_bus.cpp)
  target_link_libraries(zerometal_cli_lib PRIVATE zerometal::runtime)
endif()
zerometal_enable_static_analysis(zerometal_cli_lib)

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}/bin")

add_executable(zerometal main.cpp)
target_link_libraries(zerometal PRIVATE zerometal_cli_lib zerometal_warnings)
zerometal_enable_static_analysis(zerometal)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  add_dependencies(zerometal zerometal-braking zerometal-gateway zerometal-plant zerometal-propulsion zerometal-safety)
endif()
