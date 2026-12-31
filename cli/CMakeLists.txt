# Command handling lives in a library so it can be unit tested without spawning a process.
add_library(zerometal_cli_lib cli.cpp)
target_include_directories(zerometal_cli_lib PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(
  zerometal_cli_lib
  PUBLIC zerometal::core
  PRIVATE zerometal_warnings)
zerometal_enable_static_analysis(zerometal_cli_lib)

add_executable(zerometal main.cpp)
target_link_libraries(zerometal PRIVATE zerometal_cli_lib zerometal_warnings)
zerometal_enable_static_analysis(zerometal)
