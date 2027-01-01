# Not part of the main build: cmake -S experiments/canopen -B <build directory>
cmake_minimum_required(VERSION 3.25)
project(canopen_proof LANGUAGES CXX)

add_subdirectory(../.. zerometal)

add_executable(canopen-gateway gateway.cpp)
target_link_libraries(canopen-gateway PRIVATE zerometal::fault zerometal::transport)
