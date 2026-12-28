cmake_minimum_required(VERSION 3.16)

if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  project(open_bridge_user_deploy VERSION 0.11.0 LANGUAGES CXX)
  find_package(open_bridge_sdk 0.11.0 CONFIG REQUIRED)
  find_path(OPEN_BRIDGE_TOML_INCLUDE_DIR toml/toml.hpp)
  if(NOT OPEN_BRIDGE_TOML_INCLUDE_DIR)
    message(FATAL_ERROR "Set OPEN_BRIDGE_TOML_INCLUDE_DIR to the toml11 include directory.")
  endif()
endif()

# Deploy application explicitly declares its own Vexis::Utils dependency (zero Log/Tools/NPZ).
if(NOT TARGET Vexis::Utils)
  find_package(vexis 0.11.0 CONFIG REQUIRED COMPONENTS Utils
    PATHS "${VEXIS_SDK_ROOT}" NO_DEFAULT_PATH NO_CMAKE_FIND_ROOT_PATH)
endif()

# Minimal public Walk model library: pure open_bridge::sdk_onnx (zero Vexis/comms/LogCtl).
add_library(open_bridge_walk STATIC
  src/models/walk.cpp
  src/models/detail/walk_policy.cpp)
add_library(open_bridge::walk ALIAS open_bridge_walk)
target_include_directories(open_bridge_walk PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_link_libraries(open_bridge_walk PUBLIC open_bridge::sdk_onnx)
set_target_properties(open_bridge_walk PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_compile_options(open_bridge_walk PRIVATE -Wall -Wextra -Wpedantic)

# Minimal public example app: uses OpenBridge SDK + Vexis::Utils (StateMachine/Rate);
# intentionally NO Vexis::Log / LogCtl and NO Vexis::Tools / AbnormalCtl.
add_executable(deploy
  src/main.cpp
  src/options.cpp
  src/run_walk.cpp
  src/application.cpp
  src/run_context.cpp)
target_include_directories(deploy PRIVATE "${OPEN_BRIDGE_TOML_INCLUDE_DIR}")
target_link_libraries(deploy PRIVATE
  open_bridge_walk
  Vexis::Utils)
target_compile_definitions(deploy PRIVATE OPEN_BRIDGE_MODELS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/models")
target_compile_options(deploy PRIVATE -Wall -Wextra -Wpedantic)
target_link_options(deploy PRIVATE "LINKER:--as-needed")
if(COMMAND open_bridge_runtime)
  open_bridge_runtime(deploy)
endif()

if(OPEN_BRIDGE_PACKAGE_APP STREQUAL "deploy")
  include(packaging/install.cmake)
endif()
