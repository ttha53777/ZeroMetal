configure_file(core/version_config.hpp.in "${CMAKE_CURRENT_BINARY_DIR}/generated/zerometal/version_config.hpp" @ONLY)

add_library(zerometal_core core/version.cpp)
add_library(zerometal::core ALIAS zerometal_core)

target_include_directories(
  zerometal_core
  PUBLIC "${PROJECT_SOURCE_DIR}/include"
  PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")
target_compile_features(zerometal_core PUBLIC cxx_std_20)
target_link_libraries(zerometal_core PRIVATE zerometal_warnings)
zerometal_enable_static_analysis(zerometal_core)
