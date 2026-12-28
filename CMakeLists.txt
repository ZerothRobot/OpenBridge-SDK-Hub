cmake_minimum_required(VERSION 3.16)
set(OPEN_BRIDGE_SDK_VERSION 0.11.0)
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  option(OPEN_BRIDGE_CROSS_COMPILE_AARCH64
         "Cross-compile for AArch64 using standard aarch64-linux-gnu toolchain" OFF)
  if(OPEN_BRIDGE_CROSS_COMPILE_AARCH64 AND NOT CMAKE_TOOLCHAIN_FILE)
    set(CMAKE_TOOLCHAIN_FILE "${CMAKE_CURRENT_SOURCE_DIR}/cmake/aarch64.cmake"
        CACHE FILEPATH "AArch64 cross-compilation toolchain" FORCE)
  endif()
  project(open_bridge_sdk VERSION ${OPEN_BRIDGE_SDK_VERSION} LANGUAGES CXX)
endif()

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)
include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/BundledDependencies.cmake")
include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/OnnxRuntime.cmake")
option(OPEN_BRIDGE_INSTALL_SDK "Install SDK headers, libraries and CMake package" ON)
option(OPEN_BRIDGE_BUILD_DEPLOY "Build the Deploy example" OFF)
option(OPEN_BRIDGE_BUILD_ROBOT_CLIENT_DEMO "Build the high-level robot client example" OFF)
if(NOT open_bridge_comms_HAS_VR_TELEOP)
  message(FATAL_ERROR "SDK requires OpenBridge Comms with VR observation and teleop endpoints")
endif()
set(_open_bridge_audio_available OFF)
if(open_bridge_comms_HAS_AUDIO_VAD AND open_bridge_comms_HAS_AUDIO_RAW_PCM AND open_bridge_comms_HAS_AUDIO_RAW_INFO
   AND open_bridge_comms_HAS_AUDIO_SPEAK)
  set(_open_bridge_audio_available ON)
endif()
option(OPEN_BRIDGE_BUILD_AUDIO "Build the SDK audio client" ${_open_bridge_audio_available})
option(OPEN_BRIDGE_BUILD_AUDIO_DEMO "Build the Audio example" OFF)
set(OPEN_BRIDGE_PACKAGE_APP "" CACHE STRING "Select the example DEB to build")
set_property(CACHE OPEN_BRIDGE_PACKAGE_APP PROPERTY STRINGS "" deploy)
if(OPEN_BRIDGE_PACKAGE_APP)
  if(NOT OPEN_BRIDGE_PACKAGE_APP STREQUAL "deploy" OR NOT OPEN_BRIDGE_TARGET_AARCH64)
    message(FATAL_ERROR "OPEN_BRIDGE_PACKAGE_APP=deploy requires an AArch64 build")
  endif()
  set(OPEN_BRIDGE_BUILD_DEPLOY ON)
  set(OPEN_BRIDGE_INSTALL_SDK OFF)
endif()

# Core SDK (Layers 01 Safety + 02 Data + 03 Motion/Kinematics):
# Zero Vexis::Utils, zero Vexis::Log, zero Vexis::Tools, zero ONNX Runtime dependency.
add_library(open_bridge_sdk STATIC
  dependencies/common/tinyxml2/tinyxml2.cpp
  src/control.cpp
  src/data.cpp
  src/development_robot.cpp
  src/events.cpp
  src/full_body_fk.cpp
  src/pose_planner.cpp
  src/collision.cpp
  src/joint_mapping.cpp
  src/kinematics.cpp
  src/logging.cpp
  src/motion.cpp
  src/motion_config.cpp
  src/motion_runtime.cpp
  src/motion_safety.cpp
  src/motor_layout.cpp
  src/robot_client.cpp
  src/robot_model.cpp
  src/runtime.cpp
  src/sdk.cpp
  src/standard_robot.cpp
  src/transport.cpp)
# Keep the embedded parser private even in clients linking their own TinyXML2.
set_source_files_properties(dependencies/common/tinyxml2/tinyxml2.cpp src/full_body_fk.cpp
  PROPERTIES COMPILE_DEFINITIONS "tinyxml2=open_bridge_sdk_xml")
add_library(open_bridge::sdk ALIAS open_bridge_sdk)
add_library(open_bridge::open_bridge_sdk ALIAS open_bridge_sdk)
set_target_properties(open_bridge_sdk PROPERTIES
  EXPORT_NAME sdk
  POSITION_INDEPENDENT_CODE ON)
target_compile_features(open_bridge_sdk PUBLIC cxx_std_17)
target_include_directories(open_bridge_sdk
  PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>
  PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${CMAKE_CURRENT_SOURCE_DIR}/dependencies/common/tinyxml2
    ${OPEN_BRIDGE_TOML_INCLUDE_DIR})
target_link_directories(open_bridge_sdk
  PUBLIC
    "$<BUILD_INTERFACE:${VEXIS_LIB_PATH}>")
target_link_libraries(open_bridge_sdk
  PRIVATE
    vexis::open_bridge_comms
    $<BUILD_INTERFACE:Eigen3::Eigen>
  PUBLIC
    Threads::Threads)
target_compile_options(open_bridge_sdk PRIVATE -Wall -Wextra -Wpedantic)

add_library(open_bridge_sdk_vr STATIC src/vr.cpp)
add_library(open_bridge::sdk_vr ALIAS open_bridge_sdk_vr)
set_target_properties(open_bridge_sdk_vr PROPERTIES EXPORT_NAME sdk_vr POSITION_INDEPENDENT_CODE ON)
target_compile_features(open_bridge_sdk_vr PUBLIC cxx_std_17)
target_include_directories(open_bridge_sdk_vr
  PUBLIC $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include> $<INSTALL_INTERFACE:include>
  PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(open_bridge_sdk_vr PUBLIC open_bridge_sdk PRIVATE vexis::open_bridge_comms)
target_compile_options(open_bridge_sdk_vr PRIVATE -Wall -Wextra -Wpedantic)

# Optional ONNX inference module (Model base class + ONNX Runtime wrapper).
add_library(open_bridge_sdk_onnx STATIC
  src/onnx_runner.cpp
  src/model.cpp)
add_library(open_bridge::sdk_onnx ALIAS open_bridge_sdk_onnx)
set_target_properties(open_bridge_sdk_onnx PROPERTIES
  EXPORT_NAME sdk_onnx
  POSITION_INDEPENDENT_CODE ON)
target_compile_features(open_bridge_sdk_onnx PUBLIC cxx_std_17)
target_include_directories(open_bridge_sdk_onnx
  PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>
  PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(open_bridge_sdk_onnx
  PUBLIC
    open_bridge_sdk
  PRIVATE
    vexis::open_bridge_comms
    $<BUILD_INTERFACE:Eigen3::Eigen>
    "$<BUILD_INTERFACE:open_bridge_onnxruntime>"
    "$<INSTALL_INTERFACE:open_bridge::onnxruntime>")
target_compile_options(open_bridge_sdk_onnx PRIVATE -Wall -Wextra -Wpedantic)

if(OPEN_BRIDGE_BUILD_AUDIO)
  if(NOT _open_bridge_audio_available)
    message(FATAL_ERROR "SDK Audio requires OpenBridge Comms with VAD, raw microphone and Speak support")
  endif()
  add_library(open_bridge_sdk_audio STATIC src/audio.cpp src/audio_mount.cpp)
  add_library(open_bridge::sdk_audio ALIAS open_bridge_sdk_audio)
  set_target_properties(open_bridge_sdk_audio PROPERTIES
    EXPORT_NAME sdk_audio
    POSITION_INDEPENDENT_CODE ON)
  target_compile_features(open_bridge_sdk_audio PUBLIC cxx_std_17)
  target_include_directories(open_bridge_sdk_audio
    PUBLIC
      $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
      $<INSTALL_INTERFACE:include>
    PRIVATE
      ${CMAKE_CURRENT_SOURCE_DIR}/src
      ${OPEN_BRIDGE_TOML_INCLUDE_DIR})
  target_link_libraries(open_bridge_sdk_audio PRIVATE vexis::open_bridge_comms Threads::Threads)
  target_link_directories(open_bridge_sdk_audio PUBLIC "$<BUILD_INTERFACE:${VEXIS_LIB_PATH}>")
  target_compile_options(open_bridge_sdk_audio PRIVATE -Wall -Wextra -Wpedantic)
endif()

if(OPEN_BRIDGE_INSTALL_SDK)
  install(TARGETS open_bridge_sdk open_bridge_sdk_onnx open_bridge_sdk_vr EXPORT open_bridgeSdkTargets
          ARCHIVE DESTINATION lib)
  install(EXPORT open_bridgeSdkTargets NAMESPACE open_bridge:: DESTINATION lib/cmake/open_bridge_sdk)
  if(TARGET open_bridge_sdk_audio)
    install(TARGETS open_bridge_sdk_audio EXPORT open_bridgeSdkAudioTargets ARCHIVE DESTINATION lib)
    install(EXPORT open_bridgeSdkAudioTargets NAMESPACE open_bridge:: DESTINATION lib/cmake/open_bridge_sdk)
    install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/docs/audio.md" DESTINATION share/open_bridge/docs)
  endif()
  install(DIRECTORY include/open_bridge DESTINATION include PATTERN internal EXCLUDE)
  install(FILES dependencies/common/tinyxml2/LICENSE.txt DESTINATION share/open_bridge/licenses/tinyxml2)
  install(FILES docs/status.md docs/ros2_api.md docs/vr.md DESTINATION share/open_bridge/docs)
  install(DIRECTORY ros2/open_bridge_msgs ros2/open_bridge_vr_msgs DESTINATION share/open_bridge/ros2)
  install(DIRECTORY "${ONNXRUNTIME_ROOT}/include/" DESTINATION include/open_bridge_onnxruntime)
  install(DIRECTORY "${ONNXRUNTIME_ROOT}/lib/" DESTINATION lib
    FILES_MATCHING PATTERN "libonnxruntime*.so*" PATTERN cmake EXCLUDE PATTERN pkgconfig EXCLUDE)
  install(FILES "${ONNXRUNTIME_ROOT}/LICENSE" "${ONNXRUNTIME_ROOT}/ThirdPartyNotices.txt"
          DESTINATION share/open_bridge/licenses/onnxruntime)
  configure_package_config_file(cmake/open_bridge_sdkConfig.cmake.in
    ${CMAKE_CURRENT_BINARY_DIR}/open_bridge_sdkConfig.cmake
    INSTALL_DESTINATION lib/cmake/open_bridge_sdk)
  write_basic_package_version_file(${CMAKE_CURRENT_BINARY_DIR}/open_bridge_sdkConfigVersion.cmake
    VERSION ${OPEN_BRIDGE_SDK_VERSION} COMPATIBILITY SameMajorVersion)
  install(FILES
    ${CMAKE_CURRENT_BINARY_DIR}/open_bridge_sdkConfig.cmake
    ${CMAKE_CURRENT_BINARY_DIR}/open_bridge_sdkConfigVersion.cmake
    DESTINATION lib/cmake/open_bridge_sdk)
endif()

if(OPEN_BRIDGE_BUILD_DEPLOY)
  set(OPEN_BRIDGE_SDK_ROOT "${CMAKE_CURRENT_SOURCE_DIR}")
  add_subdirectory(apps/deploy)
endif()

if(OPEN_BRIDGE_BUILD_ROBOT_CLIENT_DEMO)
  add_subdirectory(apps/robot_client_demo)
endif()

if(OPEN_BRIDGE_BUILD_AUDIO_DEMO)
  if(NOT TARGET open_bridge::sdk_audio)
    message(FATAL_ERROR "Audio Demo requires OPEN_BRIDGE_BUILD_AUDIO=ON")
  endif()
  add_subdirectory(apps/audio_demo)
endif()

if(OPEN_BRIDGE_PACKAGE_APP STREQUAL "deploy")
  include(apps/deploy/packaging/cpack.cmake)
  include(CPack)
endif()
