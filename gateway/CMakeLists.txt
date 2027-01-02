# `zerometal boot` looks for the gateway in its own directory.
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}/bin")

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  add_executable(zerometal-gateway main.cpp)
  target_link_libraries(zerometal-gateway PRIVATE zerometal::ecu zerometal::fault zerometal::transport zerometal_warnings)
  zerometal_enable_static_analysis(zerometal-gateway)
endif()
