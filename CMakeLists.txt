cmake_minimum_required(VERSION 3.25)

project(
  ZeroMetal
  VERSION 0.1.0
  DESCRIPTION "Hardware-free development and testing environment for distributed embedded systems"
  LANGUAGES CXX)

option(ZEROMETAL_BUILD_TESTS "Build the test suite" ${PROJECT_IS_TOP_LEVEL})
option(ZEROMETAL_WARNINGS_AS_ERRORS "Treat warnings in project code as errors" OFF)
option(ZEROMETAL_ENABLE_CLANG_TIDY "Run clang-tidy while compiling project code" OFF)
set(ZEROMETAL_SANITIZERS "" CACHE STRING "Semicolon-separated sanitizers: address;undefined or thread")

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

list(APPEND CMAKE_MODULE_PATH "${PROJECT_SOURCE_DIR}/cmake")

include(CompilerWarnings)
include(Sanitizers)
include(StaticAnalysis)

# Applied before any target is declared so that dependencies are instrumented too.
zerometal_enable_sanitizers("${ZEROMETAL_SANITIZERS}")

include(FetchJson)

add_subdirectory(src)
add_subdirectory(ecus)
add_subdirectory(gateway)
add_subdirectory(cli)
add_subdirectory(benchmarks)

# The example can also be built on its own, as a project that uses ZeroMetal.
if(ZEROMETAL_BUILD_TESTS AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
  add_subdirectory(examples/custom-controller)
  foreach(target IN ITEMS cruise-control speed-sensor)
    target_link_libraries(${target} PRIVATE zerometal_warnings)
    zerometal_enable_static_analysis(${target})
  endforeach()
endif()

if(ZEROMETAL_BUILD_TESTS)
  enable_testing()
  include(GoogleTest)
  include(FetchGoogleTest)
  add_subdirectory(tests)
endif()
