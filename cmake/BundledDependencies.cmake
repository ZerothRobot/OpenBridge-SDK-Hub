include_guard(GLOBAL)
get_filename_component(OPEN_BRIDGE_SOURCE_ROOT "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
if(OPEN_BRIDGE_CROSS_COMPILE_AARCH64 OR CMAKE_SYSTEM_PROCESSOR MATCHES "^(aarch64|arm64)$")
  set(OPEN_BRIDGE_TARGET_AARCH64 ON)
  set(OPEN_BRIDGE_ARCH aarch64)
elseif(CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|amd64|AMD64)$")
  set(OPEN_BRIDGE_TARGET_AARCH64 OFF)
  set(OPEN_BRIDGE_ARCH x86)
else()
  message(FATAL_ERROR "OpenBridge dependencies support x86_64 and aarch64")
endif()

set(_open_bridge_default_deps "${OPEN_BRIDGE_SOURCE_ROOT}/dependencies")
if(NOT EXISTS "${_open_bridge_default_deps}/${OPEN_BRIDGE_ARCH}" AND
   EXISTS "${OPEN_BRIDGE_SOURCE_ROOT}/../../openbridge_sdk/dependencies/${OPEN_BRIDGE_ARCH}")
  get_filename_component(_open_bridge_default_deps
    "${OPEN_BRIDGE_SOURCE_ROOT}/../../openbridge_sdk/dependencies" ABSOLUTE)
endif()
set(OPEN_BRIDGE_DEPENDENCIES_DIR "${_open_bridge_default_deps}"
    CACHE PATH "Directory containing common, x86 and aarch64 dependency bundles")
get_filename_component(OPEN_BRIDGE_DEPENDENCY_ROOT
  "${OPEN_BRIDGE_DEPENDENCIES_DIR}/${OPEN_BRIDGE_ARCH}" REALPATH)
get_filename_component(OPEN_BRIDGE_COMMON_DEPENDENCY_ROOT
  "${OPEN_BRIDGE_DEPENDENCIES_DIR}/common" REALPATH)

set(_open_bridge_vexis_root "${OPEN_BRIDGE_DEPENDENCY_ROOT}/vexis")
set(_open_bridge_comms_root "${OPEN_BRIDGE_DEPENDENCY_ROOT}/open_bridge_comms")
if(OPEN_BRIDGE_PACKAGE_APP STREQUAL "deploy")
  set(_open_bridge_vexis_root "/opt/vexis-${OPEN_BRIDGE_ARCH}")
  set(_open_bridge_comms_root "/opt/vexis-open-bridge-comms-${OPEN_BRIDGE_ARCH}")
endif()
set(VEXIS_SDK_ROOT "${_open_bridge_vexis_root}" CACHE PATH "Vexis SDK")
set(open_bridge_comms_DIR "${_open_bridge_comms_root}/lib/cmake/open_bridge_comms"
    CACHE PATH "OpenBridge communication SDK")

if(EXISTS "${OPEN_BRIDGE_COMMON_DEPENDENCY_ROOT}/eigen/share/eigen3/cmake")
  set(_open_bridge_default_eigen_dir "${OPEN_BRIDGE_COMMON_DEPENDENCY_ROOT}/eigen/share/eigen3/cmake")
else()
  set(_open_bridge_default_eigen_dir "${OPEN_BRIDGE_DEPENDENCY_ROOT}/eigen/share/eigen3/cmake")
endif()
set(Eigen3_DIR "${_open_bridge_default_eigen_dir}" CACHE PATH "Eigen CMake package")

if(EXISTS "${OPEN_BRIDGE_COMMON_DEPENDENCY_ROOT}/toml/include")
  set(_open_bridge_default_toml_dir "${OPEN_BRIDGE_COMMON_DEPENDENCY_ROOT}/toml/include")
else()
  set(_open_bridge_default_toml_dir "${OPEN_BRIDGE_DEPENDENCY_ROOT}/toml/include")
endif()
set(OPEN_BRIDGE_TOML_INCLUDE_DIR "${_open_bridge_default_toml_dir}" CACHE PATH "toml11 include directory")

# SDK core dependencies only: zero Vexis::Utils, zero Vexis::Log, zero Vexis::Tools.
find_package(Threads REQUIRED)
find_package(Eigen3 CONFIG REQUIRED PATHS "${Eigen3_DIR}" NO_DEFAULT_PATH NO_CMAKE_FIND_ROOT_PATH)
find_package(open_bridge_comms 0.11.0 CONFIG REQUIRED PATHS "${open_bridge_comms_DIR}"
             NO_DEFAULT_PATH NO_CMAKE_FIND_ROOT_PATH)

if(OPEN_BRIDGE_ARCH STREQUAL "aarch64")
  if(COMMAND _vexis_comms_strip_sdk_rpath)
    _vexis_comms_strip_sdk_rpath()
  endif()
endif()

include("${CMAKE_CURRENT_LIST_DIR}/RuntimePaths.cmake")
