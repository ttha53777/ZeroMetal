add_library(zerometal_benchmark_summary summary.cpp)
target_include_directories(zerometal_benchmark_summary PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(
  zerometal_benchmark_summary
  PUBLIC zerometal::core
  PRIVATE zerometal_warnings)
zerometal_enable_static_analysis(zerometal_benchmark_summary)

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  find_package(Threads REQUIRED)

  # Starts the ECU executables from its own directory.
  set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}/bin")

  add_executable(zerometal-measure measure.cpp)
  target_link_libraries(zerometal-measure PRIVATE zerometal_benchmark_summary zerometal_ecus zerometal::runtime
                                                  zerometal_warnings Threads::Threads)
  target_compile_definitions(zerometal-measure PRIVATE ZEROMETAL_BUILD_TYPE="$<CONFIG>")
  add_dependencies(zerometal-measure zerometal-braking zerometal-gateway zerometal-propulsion zerometal-safety)
  zerometal_enable_static_analysis(zerometal-measure)
endif()
