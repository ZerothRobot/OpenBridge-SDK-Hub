cmake_minimum_required(VERSION 3.16)

if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  project(open_bridge_robot_client_demo VERSION 0.11.0 LANGUAGES CXX)
  find_package(open_bridge_sdk 0.11.0 CONFIG REQUIRED)
endif()

add_executable(robot_client_demo src/main.cpp)
target_link_libraries(robot_client_demo PRIVATE open_bridge::sdk)
target_compile_options(robot_client_demo PRIVATE -Wall -Wextra -Wpedantic)
if(COMMAND open_bridge_runtime)
  open_bridge_runtime(robot_client_demo)
endif()
