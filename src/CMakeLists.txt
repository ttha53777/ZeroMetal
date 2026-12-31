configure_file(core/version_config.hpp.in "${CMAKE_CURRENT_BINARY_DIR}/generated/zerometal/version_config.hpp" @ONLY)

add_library(zerometal_core core/can_frame.cpp core/file_descriptor.cpp core/simulated_clock.cpp core/version.cpp)
add_library(zerometal::core ALIAS zerometal_core)

target_include_directories(
  zerometal_core
  PUBLIC "${PROJECT_SOURCE_DIR}/include"
  PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")
target_compile_features(zerometal_core PUBLIC cxx_std_20)
target_link_libraries(zerometal_core PRIVATE zerometal_warnings)
zerometal_enable_static_analysis(zerometal_core)

add_library(zerometal_transport transport/in_memory_transport.cpp)
add_library(zerometal::transport ALIAS zerometal_transport)

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  target_sources(zerometal_transport PRIVATE transport/socketcan_transport.cpp)
endif()

target_link_libraries(
  zerometal_transport
  PUBLIC zerometal::core
  PRIVATE zerometal_warnings)
zerometal_enable_static_analysis(zerometal_transport)

add_library(zerometal_safety safety/safety_state_machine.cpp)
add_library(zerometal::safety ALIAS zerometal_safety)

target_link_libraries(
  zerometal_safety
  PUBLIC zerometal::core
  PRIVATE zerometal_warnings)
zerometal_enable_static_analysis(zerometal_safety)
