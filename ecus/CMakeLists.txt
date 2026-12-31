# Controllers are a library so that they can also run in simulation, without processes or CAN.
add_library(zerometal_ecus actuator_controller.cpp safety_controller.cpp)
target_include_directories(zerometal_ecus PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(
  zerometal_ecus
  PUBLIC zerometal::ecu zerometal::safety
  PRIVATE zerometal_warnings)
zerometal_enable_static_analysis(zerometal_ecus)

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  foreach(name IN ITEMS braking propulsion safety)
    add_executable(zerometal-${name} ${name}_main.cpp)
    target_link_libraries(zerometal-${name} PRIVATE zerometal_ecus zerometal_warnings)
    zerometal_enable_static_analysis(zerometal-${name})
  endforeach()
endif()
