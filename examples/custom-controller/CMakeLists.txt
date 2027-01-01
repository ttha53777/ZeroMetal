cmake_minimum_required(VERSION 3.25)
project(custom_controller LANGUAGES CXX)

# ZeroMetal's own build adds this directory too, and then has the libraries already. A project outside
# the repository can use FetchContent or a submodule instead of this relative path.
if(NOT TARGET zerometal::ecu)
  add_subdirectory(../.. zerometal)
endif()

add_executable(cruise-control cruise_control.cpp)
target_link_libraries(cruise-control PRIVATE zerometal::ecu zerometal::safety)

add_executable(speed-sensor speed_sensor.cpp)
target_link_libraries(speed-sensor PRIVATE zerometal::ecu zerometal::safety)
