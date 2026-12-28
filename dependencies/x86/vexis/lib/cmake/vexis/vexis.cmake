if(VEXIS_BUILDING_SOURCE_TREE)
  set(CMAKE_CXX_STANDARD 17)
  set(CMAKE_CXX_STANDARD_REQUIRED ON)
endif()


get_filename_component(CMAKE_CURRENT_LIST_DIR "${CMAKE_CURRENT_LIST_FILE}" DIRECTORY)
get_filename_component(_VEXIS_SDK_PREFIX
  "${CMAKE_CURRENT_LIST_DIR}/../../.." ABSOLUTE)

# Original IDL files are development resources used when a custom IDL imports
# Vexis/ROS 2 common definitions (for example Time, UUID and Action status).
# Support both an installed SDK and direct use from the Vexis source tree.
if(NOT DEFINED VEXIS_IDL_DIR OR VEXIS_IDL_DIR STREQUAL "")
  if(EXISTS "${_VEXIS_SDK_PREFIX}/share/vexis/idl")
    set(VEXIS_IDL_DIR "${_VEXIS_SDK_PREFIX}/share/vexis/idl")
  elseif(EXISTS "${_VEXIS_SDK_PREFIX}/idl")
    set(VEXIS_IDL_DIR "${_VEXIS_SDK_PREFIX}/idl")
  else()
    set(VEXIS_IDL_DIR "${_VEXIS_SDK_PREFIX}/share/vexis/idl")
  endif()
endif()

set(DEPENDS_DIR "${CMAKE_CURRENT_LIST_DIR}/../../../dependencies")

if(NOT DEFINED VEXIS_TARGET_PROCESSOR OR VEXIS_TARGET_PROCESSOR STREQUAL "")
    set(VEXIS_TARGET_PROCESSOR "${CMAKE_SYSTEM_PROCESSOR}")
endif()
if(VEXIS_TARGET_PROCESSOR MATCHES "^(aarch64|arm64)$")
    set(VEXIS_TARGET_PROCESSOR "aarch64")
elseif(VEXIS_TARGET_PROCESSOR MATCHES "^(x86_64|amd64|AMD64)$")
    set(VEXIS_TARGET_PROCESSOR "x86_64")
endif()

if(NOT VEXIS_BUILDING_SOURCE_TREE)
  include("${CMAKE_CURRENT_LIST_DIR}/vexis-components.cmake" OPTIONAL)
endif()

# Shared dependency ownership for source builds and installed SDK targets.
# Do not expose every directory in dependencies/: that hides missing component
# dependencies in a full checkout and makes trimmed SDKs fail downstream.
set(_VEXIS_DEPENDENCIES_MESSAGES fastdds)
set(_VEXIS_DEPENDENCIES_DDS fastdds)
set(_VEXIS_PRIVATE_DEPENDENCIES_DDS asio tinyxml2)
set(_VEXIS_DEPENDENCIES_ZENOH zenoh msgpack)
set(_VEXIS_DEPENDENCIES_LCM lcm)
set(_VEXIS_PRIVATE_DEPENDENCIES_LCM lcm)
set(_VEXIS_DEPENDENCIES_TF eigen)
set(_VEXIS_DEPENDENCIES_LOG log4cplus)
set(_VEXIS_DEPENDENCIES_UTILS)
set(_VEXIS_DEPENDENCIES_MCAP mcap)
set(_VEXIS_RUNTIME_LIBS_MCAP zstd)
set(_VEXIS_PRIVATE_DEPENDENCIES_MCAP zstd toml)
set(_VEXIS_DEPENDENCIES_DATABASE)
set(_VEXIS_RUNTIME_LIBS_DATABASE hiredis)
set(_VEXIS_PRIVATE_DEPENDENCIES_DATABASE hiredis)
set(_VEXIS_DEPENDENCIES_TOOLS)
set(_VEXIS_PRIVATE_DEPENDENCIES_TOOLS toml)

set(_VEXIS_DEPENDENCY_ROOT "${DEPENDS_DIR}")
if(IS_DIRECTORY "${DEPENDS_DIR}/${VEXIS_TARGET_PROCESSOR}")
  set(_VEXIS_DEPENDENCY_ROOT "${DEPENDS_DIR}/${VEXIS_TARGET_PROCESSOR}")
endif()
set(_VEXIS_ACTIVE_INCLUDE_DEPENDENCIES "")
set(_VEXIS_ACTIVE_LIB_DEPENDENCIES "")
foreach(_component MESSAGES DDS ZENOH LCM TF LOG UTILS MCAP DATABASE TOOLS)
  string(TOLOWER "${_component}" _library)
  if(VEXIS_BUILDING_SOURCE_TREE)
    set(_enabled "${VEXIS_BUILD_${_component}}")
    if(_component STREQUAL "MESSAGES" AND (VEXIS_BUILD_DDS OR VEXIS_BUILD_ZENOH))
      set(_enabled ON)
    endif()
  else()
    set(_enabled OFF)
    if(_component STREQUAL "LOG")
      if((NOT DEFINED _VEXIS_BUILT_LOG OR _VEXIS_BUILT_LOG) AND
         EXISTS "${_VEXIS_DEPENDENCY_ROOT}/log4cplus/lib")
        set(_enabled ON)
      endif()
    elseif(EXISTS "${_VEXIS_SDK_PREFIX}/lib/libvexis_${_library}.so")
      set(_enabled ON)
    endif()
  endif()
  if(_enabled)
    list(APPEND _VEXIS_ACTIVE_INCLUDE_DEPENDENCIES
         ${_VEXIS_DEPENDENCIES_${_component}})
    list(APPEND _VEXIS_ACTIVE_LIB_DEPENDENCIES
         ${_VEXIS_DEPENDENCIES_${_component}}
         ${_VEXIS_RUNTIME_LIBS_${_component}})
    if(VEXIS_BUILDING_SOURCE_TREE)
      list(APPEND _VEXIS_ACTIVE_INCLUDE_DEPENDENCIES
           ${_VEXIS_PRIVATE_DEPENDENCIES_${_component}})
      list(APPEND _VEXIS_ACTIVE_LIB_DEPENDENCIES
           ${_VEXIS_PRIVATE_DEPENDENCIES_${_component}})
    endif()
  endif()
endforeach()
list(REMOVE_DUPLICATES _VEXIS_ACTIVE_INCLUDE_DEPENDENCIES)
list(REMOVE_DUPLICATES _VEXIS_ACTIVE_LIB_DEPENDENCIES)
set(DEPENDS_INCLUDE_PATH "")
set(DEPENDS_LIB_PATH "")
foreach(_dependency IN LISTS _VEXIS_ACTIVE_INCLUDE_DEPENDENCIES)
  set(_dir "${_VEXIS_DEPENDENCY_ROOT}/${_dependency}")
  if(IS_DIRECTORY "${_dir}/include")
    list(APPEND DEPENDS_INCLUDE_PATH "${_dir}/include")
  endif()
endforeach()
foreach(_dependency IN LISTS _VEXIS_ACTIVE_LIB_DEPENDENCIES)
  set(_dir "${_VEXIS_DEPENDENCY_ROOT}/${_dependency}")
  if(IS_DIRECTORY "${_dir}/lib")
    list(APPEND DEPENDS_LIB_PATH "${_dir}/lib")
  endif()
endforeach()

SET(ALL_IDL_DIR "")
FILE(GLOB IDL_INCLUDE_DIRS "${CMAKE_CURRENT_LIST_DIR}/../../../include/vexis_idl/*")
foreach(IDL_INCLUDE_DIR ${IDL_INCLUDE_DIRS})
  if(IS_DIRECTORY "${IDL_INCLUDE_DIR}")
    if(EXISTS ${IDL_INCLUDE_DIR}/msg)
      SET(ALL_IDL_DIR ${ALL_IDL_DIR} ${IDL_INCLUDE_DIR}/msg)
    elseif(EXISTS ${IDL_INCLUDE_DIR}/srv)
      SET(ALL_IDL_DIR ${ALL_IDL_DIR} ${IDL_INCLUDE_DIR}/srv)
    elseif(EXISTS ${IDL_INCLUDE_DIR}/action)
      SET(ALL_IDL_DIR ${ALL_IDL_DIR} ${IDL_INCLUDE_DIR}/action)
    endif()
  endif()
endforeach()

function(_vexis_target_dependencies TARGET_NAME VISIBILITY COMPONENT)
  string(TOUPPER "${COMPONENT}" _component)
  target_compile_features(${TARGET_NAME} ${VISIBILITY} cxx_std_17)
  if(_component STREQUAL "MESSAGES")
    target_compile_definitions(${TARGET_NAME} ${VISIBILITY} ${VEXIS_COMPILE_DEFINITIONS})
  endif()
  target_include_directories(${TARGET_NAME} ${VISIBILITY}
    "${_VEXIS_SDK_PREFIX}/include")
  if(_component STREQUAL "MESSAGES")
    target_include_directories(${TARGET_NAME} ${VISIBILITY}
      "${_VEXIS_SDK_PREFIX}/include/vexis_idl")
    # Keep bare header names available to SDK and add_subdirectory consumers.
    # Our own targets use qualified includes so a new package need not change
    # every message compiler command.
    if(VEXIS_BUILDING_SOURCE_TREE)
      target_include_directories(${TARGET_NAME} INTERFACE
        "$<$<NOT:$<BOOL:$<TARGET_PROPERTY:VEXIS_INTERNAL_BUILD>>>:${ALL_IDL_DIR}>")
    else()
      target_include_directories(${TARGET_NAME} INTERFACE ${ALL_IDL_DIR})
    endif()
  endif()
  if(_component STREQUAL "ZENOH")
    target_compile_definitions(${TARGET_NAME} ${VISIBILITY} MSGPACK_NO_BOOST)
  endif()
  foreach(_dependency IN LISTS _VEXIS_DEPENDENCIES_${_component})
    set(_dir "${_VEXIS_DEPENDENCY_ROOT}/${_dependency}")
    if(_dependency STREQUAL "fastdds" AND NOT VEXIS_BUILDING_SOURCE_TREE)
      # ROS 2 Humble exports its Fast CDR 1 headers as system includes. Keep
      # Vexis's private Fast CDR 2 headers first in mixed SDK consumers.
      target_compile_options(${TARGET_NAME} ${VISIBILITY} "-I${_dir}/include")
    else()
      target_include_directories(${TARGET_NAME} SYSTEM ${VISIBILITY} "${_dir}/include")
    endif()
    if(IS_DIRECTORY "${_dir}/lib")
      target_link_directories(${TARGET_NAME} ${VISIBILITY} "${_dir}/lib")
      if(NOT VEXIS_BUILDING_SOURCE_TREE)
        target_link_options(${TARGET_NAME} ${VISIBILITY}
          "-Wl,-rpath,${_dir}/lib"
          "-Wl,-rpath-link,${_dir}/lib")
      endif()
    endif()
  endforeach()
  if(VEXIS_BUILDING_SOURCE_TREE)
    foreach(_dependency IN LISTS _VEXIS_PRIVATE_DEPENDENCIES_${_component})
      set(_priv_dir "${_VEXIS_DEPENDENCY_ROOT}/${_dependency}")
      if(IS_DIRECTORY "${_priv_dir}/include")
        target_include_directories(${TARGET_NAME} SYSTEM PRIVATE
          "${_priv_dir}/include")
      endif()
      if(IS_DIRECTORY "${_priv_dir}/lib")
        target_link_directories(${TARGET_NAME} PRIVATE "${_priv_dir}/lib")
      endif()
    endforeach()
  else()
    foreach(_dependency IN LISTS _VEXIS_RUNTIME_LIBS_${_component})
      set(_rt_dir "${_VEXIS_DEPENDENCY_ROOT}/${_dependency}")
      if(IS_DIRECTORY "${_rt_dir}/lib")
        target_link_options(${TARGET_NAME} ${VISIBILITY}
          "-Wl,-rpath,${_rt_dir}/lib"
          "-Wl,-rpath-link,${_rt_dir}/lib")
      endif()
    endforeach()
  endif()
endfunction()

SET(VEXIS_LIB_PATH ${DEPENDS_LIB_PATH} ${CMAKE_CURRENT_LIST_DIR}/../..)
list(REMOVE_DUPLICATES VEXIS_LIB_PATH)

set(FASTDDS_VERSION 3)
set(VEXIS_FASTDDS_ABI vexis-fastdds3)
set(VEXIS_COMPILE_DEFINITIONS
    FASTDDS_VERSION=${FASTDDS_VERSION}
    eprosima=vexis_eprosima VEXIS_FASTDDS_ISOLATED_ABI=1)

set(VEXIS_CORE_LIBS -lpthread)
set(VEXIS_FASTCDR_LIBS -lvexis_fastcdr)
set(VEXIS_DDS_LIBS -lvexis_fastdds ${VEXIS_FASTCDR_LIBS})
set(VEXIS_ZENOH_LIBS -lzenohc)
set(VEXIS_LCM_LIBS -llcm)
set(VEXIS_DATABASE_LIBS -lhiredis)
set(VEXIS_LOG_LIBS -llog4cplus)
set(VEXIS_MCAP_LIBS -lzstd)
set(VEXIS_TOOLS_LIBS)

set(VEXIS_PUBLIC_DEPENDS_LIB
    ${VEXIS_CORE_LIBS} ${VEXIS_DATABASE_LIBS}
    ${VEXIS_LOG_LIBS} ${VEXIS_MCAP_LIBS})
set(VEXIS_SHARED_DEPENDS_LIB ${VEXIS_DDS_LIBS} ${VEXIS_ZENOH_LIBS})
set(VEXIS_DEPENDS_LIB ${VEXIS_SHARED_DEPENDS_LIB} ${VEXIS_PUBLIC_DEPENDS_LIB})
set(VEXIS_PRIVATE_DEPENDS_LIB ${VEXIS_DEPENDS_LIB})

# Consumers of an installed SDK link component targets assembled below. The
# source tree creates real component targets after this helper has been read.
if(NOT VEXIS_BUILDING_SOURCE_TREE AND NOT TARGET vexis_sdk)
  # This target describes an installed SDK; marking it IMPORTED allows
  # downstream shared libraries to reference it from their own install exports.
  add_library(vexis_sdk INTERFACE IMPORTED GLOBAL)
  add_library(vexis::sdk ALIAS vexis_sdk)
  add_library(vexis::vexis ALIAS vexis_sdk)
  target_compile_definitions(vexis_sdk INTERFACE
    ${VEXIS_COMPILE_DEFINITIONS})
  set(_VEXIS_INSTALLED_COMPONENT_TARGETS "")

  function(_vexis_add_installed_component COMPONENT TARGET_NAME LIBRARY_NAME)
    if(EXISTS "${CMAKE_CURRENT_LIST_DIR}/../../lib${LIBRARY_NAME}.so" OR
       EXISTS "${CMAKE_CURRENT_LIST_DIR}/../../${LIBRARY_NAME}.so")
      add_library(${TARGET_NAME} INTERFACE IMPORTED GLOBAL)
      _vexis_target_dependencies(${TARGET_NAME} INTERFACE ${COMPONENT})
      target_link_directories(${TARGET_NAME} INTERFACE "${_VEXIS_SDK_PREFIX}/lib")
      target_link_options(${TARGET_NAME} INTERFACE
        "-Wl,--disable-new-dtags"
        "-Wl,-rpath,${_VEXIS_SDK_PREFIX}/lib"
        "-Wl,-rpath-link,${_VEXIS_SDK_PREFIX}/lib")
      target_link_libraries(${TARGET_NAME} INTERFACE -l${LIBRARY_NAME})
      set(vexis_${COMPONENT}_FOUND TRUE PARENT_SCOPE)
      set(_VEXIS_INSTALLED_COMPONENT_TARGETS
          ${_VEXIS_INSTALLED_COMPONENT_TARGETS} ${TARGET_NAME} PARENT_SCOPE)
    else()
      set(vexis_${COMPONENT}_FOUND FALSE PARENT_SCOPE)
    endif()
  endfunction()

  _vexis_add_installed_component(Core vexis_core_sdk vexis_core)
  _vexis_add_installed_component(Messages vexis_messages_sdk vexis_messages)
  _vexis_add_installed_component(SHM vexis_shm_sdk vexis_shm)
  _vexis_add_installed_component(DDS vexis_dds_sdk vexis_dds)
  _vexis_add_installed_component(Zenoh vexis_zenoh_sdk vexis_zenoh)
  _vexis_add_installed_component(LCM vexis_lcm_sdk vexis_lcm)
  _vexis_add_installed_component(TF vexis_tf_sdk vexis_tf)
  _vexis_add_installed_component(Utils vexis_utils_sdk vexis_utils)
  _vexis_add_installed_component(Mcap vexis_mcap_sdk vexis_mcap)
  _vexis_add_installed_component(Database vexis_database_sdk vexis_database)
  _vexis_add_installed_component(Tools vexis_tools_sdk vexis_tools)

  if(TARGET vexis_core_sdk)
    add_library(vexis::core ALIAS vexis_core_sdk)
    add_library(Vexis::Core ALIAS vexis_core_sdk)
  endif()
  if(TARGET vexis_core_sdk AND
     (NOT DEFINED _VEXIS_BUILT_COMMS OR _VEXIS_BUILT_COMMS))
    add_library(vexis_comms_sdk INTERFACE IMPORTED GLOBAL)
    target_compile_features(vexis_comms_sdk INTERFACE cxx_std_17)
    target_compile_definitions(vexis_comms_sdk INTERFACE
      VEXIS_COMPONENT_COMMS=1)
    target_link_libraries(vexis_comms_sdk INTERFACE vexis_core_sdk)
    set(vexis_Comms_FOUND TRUE)
    list(APPEND _VEXIS_INSTALLED_COMPONENT_TARGETS vexis_comms_sdk)
    add_library(vexis::comms ALIAS vexis_comms_sdk)
    add_library(Vexis::Comms ALIAS vexis_comms_sdk)
  else()
    set(vexis_Comms_FOUND FALSE)
  endif()
  if(TARGET vexis_core_sdk AND
     (NOT DEFINED _VEXIS_BUILT_LOG OR _VEXIS_BUILT_LOG) AND
     EXISTS "${_VEXIS_DEPENDENCY_ROOT}/log4cplus/lib")
    add_library(vexis_log_sdk INTERFACE IMPORTED GLOBAL)
    target_compile_definitions(vexis_log_sdk INTERFACE
      VEXIS_COMPONENT_LOG=1)
    _vexis_target_dependencies(vexis_log_sdk INTERFACE Log)
    target_link_libraries(vexis_log_sdk INTERFACE
      vexis_core_sdk ${VEXIS_LOG_LIBS})
    set(vexis_Log_FOUND TRUE)
    list(APPEND _VEXIS_INSTALLED_COMPONENT_TARGETS vexis_log_sdk)
    add_library(vexis::log ALIAS vexis_log_sdk)
    add_library(Vexis::Log ALIAS vexis_log_sdk)
  else()
    set(vexis_Log_FOUND FALSE)
  endif()
  if(TARGET vexis_messages_sdk)
    target_compile_definitions(vexis_messages_sdk INTERFACE
      VEXIS_COMPONENT_MESSAGES=1)
    target_link_libraries(vexis_messages_sdk INTERFACE
      vexis_core_sdk ${VEXIS_FASTCDR_LIBS})
    add_library(vexis::messages ALIAS vexis_messages_sdk)
    add_library(Vexis::Messages ALIAS vexis_messages_sdk)
  endif()

  if(TARGET vexis_shm_sdk)
    target_compile_definitions(vexis_shm_sdk INTERFACE VEXIS_COMPONENT_SHM=1)
    target_link_libraries(vexis_shm_sdk INTERFACE vexis_core_sdk)
    add_library(vexis::shm ALIAS vexis_shm_sdk)
    add_library(Vexis::SHM ALIAS vexis_shm_sdk)
  endif()
  if(TARGET vexis_dds_sdk)
    target_compile_definitions(vexis_dds_sdk INTERFACE VEXIS_COMPONENT_DDS=1)
    target_link_libraries(vexis_dds_sdk INTERFACE
      vexis_core_sdk vexis_messages_sdk ${VEXIS_DDS_LIBS})
    add_library(vexis::dds ALIAS vexis_dds_sdk)
    add_library(Vexis::DDS ALIAS vexis_dds_sdk)
  endif()
  if(TARGET vexis_zenoh_sdk)
    target_compile_definitions(vexis_zenoh_sdk INTERFACE
      VEXIS_COMPONENT_ZENOH=1)
    target_link_libraries(vexis_zenoh_sdk INTERFACE
      vexis_core_sdk vexis_messages_sdk ${VEXIS_ZENOH_LIBS}
      ${VEXIS_FASTCDR_LIBS})
    add_library(vexis::zenoh ALIAS vexis_zenoh_sdk)
    add_library(Vexis::Zenoh ALIAS vexis_zenoh_sdk)
  endif()
  if(TARGET vexis_lcm_sdk)
    target_compile_definitions(vexis_lcm_sdk INTERFACE VEXIS_COMPONENT_LCM=1)
    target_link_libraries(vexis_lcm_sdk INTERFACE
      vexis_core_sdk ${VEXIS_LCM_LIBS})
    target_link_options(vexis_lcm_sdk INTERFACE
      "-Wl,-rpath-link,${_VEXIS_DEPENDENCY_ROOT}/lcm/lib")
    add_library(vexis::lcm ALIAS vexis_lcm_sdk)
    add_library(Vexis::LCM ALIAS vexis_lcm_sdk)
  endif()
  if(TARGET vexis_tf_sdk)
    target_compile_definitions(vexis_tf_sdk INTERFACE VEXIS_COMPONENT_TF=1)
    target_link_libraries(vexis_tf_sdk INTERFACE vexis_core_sdk)
    if(TARGET vexis_messages_sdk)
      target_link_libraries(vexis_tf_sdk INTERFACE vexis_messages_sdk)
    endif()
    if(EXISTS "${_VEXIS_DEPENDENCY_ROOT}/fastdds/lib")
      target_link_options(vexis_tf_sdk INTERFACE
        "-Wl,-rpath-link,${_VEXIS_DEPENDENCY_ROOT}/fastdds/lib")
    endif()
    add_library(vexis::tf ALIAS vexis_tf_sdk)
    add_library(Vexis::TF ALIAS vexis_tf_sdk)
  endif()
  if(TARGET vexis_utils_sdk)
    target_compile_definitions(vexis_utils_sdk INTERFACE
      VEXIS_COMPONENT_UTILS=1)
    target_link_libraries(vexis_utils_sdk INTERFACE vexis_core_sdk)
    if(TARGET vexis_log_sdk)
      target_link_libraries(vexis_utils_sdk INTERFACE vexis_log_sdk)
    endif()
    add_library(vexis::utils ALIAS vexis_utils_sdk)
    add_library(Vexis::Utils ALIAS vexis_utils_sdk)
  endif()
  if(TARGET vexis_mcap_sdk)
    target_compile_definitions(vexis_mcap_sdk INTERFACE VEXIS_COMPONENT_MCAP=1)
    target_link_libraries(vexis_mcap_sdk INTERFACE vexis_core_sdk)
    add_library(vexis::mcap ALIAS vexis_mcap_sdk)
    add_library(Vexis::Mcap ALIAS vexis_mcap_sdk)
  endif()
  if(TARGET vexis_database_sdk)
    target_compile_definitions(vexis_database_sdk INTERFACE
      VEXIS_COMPONENT_DATABASE=1)
    target_link_libraries(vexis_database_sdk INTERFACE vexis_core_sdk)
    add_library(vexis::database ALIAS vexis_database_sdk)
    add_library(Vexis::Database ALIAS vexis_database_sdk)
  endif()
  if(TARGET vexis_tools_sdk)
    target_compile_definitions(vexis_tools_sdk INTERFACE
      VEXIS_COMPONENT_TOOLS=1)
    target_link_libraries(vexis_tools_sdk INTERFACE
      vexis_core_sdk vexis_dds_sdk ${VEXIS_TOOLS_LIBS})
    if(TARGET vexis_tf_sdk)
      target_link_libraries(vexis_tools_sdk INTERFACE vexis_tf_sdk)
    endif()
    add_library(vexis::tools ALIAS vexis_tools_sdk)
    add_library(Vexis::Tools ALIAS vexis_tools_sdk)
  endif()

  target_link_libraries(vexis_sdk INTERFACE
    ${_VEXIS_INSTALLED_COMPONENT_TARGETS})
endif()

if(NOT VEXIS_BUILDING_SOURCE_TREE AND NOT TARGET vexis::builtin_channels)
  add_library(vexis::builtin_channels ALIAS vexis_sdk)
endif()

if(NOT VEXIS_BUILDING_SOURCE_TREE AND TARGET vexis_sdk AND
   NOT TARGET Vexis::Vexis)
  add_library(Vexis::Vexis ALIAS vexis_sdk)
endif()

set(VEXIS_LIB vexis::vexis)
set(VEXIS_BUILTIN_CHANNELS_LIB vexis::vexis)

function(vexis_configure_target TARGET_NAME)
  if(NOT TARGET ${TARGET_NAME})
    message(FATAL_ERROR "vexis_configure_target: unknown target ${TARGET_NAME}")
  endif()
  target_compile_definitions(${TARGET_NAME} PRIVATE
    ${VEXIS_COMPILE_DEFINITIONS})
endfunction()

function(_vexis_find_fastddsgen OUT_VAR)
    set(_candidates
    # 安装后布局（make install 时 arch 层已被剥离）：/opt/vexis/dependencies/fastdds/bin
    "${DEPENDS_DIR}/fastdds/bin/fastddsgen"
    # 源码树布局：dependencies/<arch>/fastdds/bin
    "${DEPENDS_DIR}/${VEXIS_TARGET_PROCESSOR}/fastdds/bin/fastddsgen"
    "${DEPENDS_DIR}/x86_64/fastdds/bin/fastddsgen"
    "${DEPENDS_DIR}/aarch64/fastdds/bin/fastddsgen"
  )
  foreach(_candidate IN LISTS _candidates)
    if(EXISTS "${_candidate}")
      set(${OUT_VAR} "${_candidate}" PARENT_SCOPE)
      return()
    endif()
  endforeach()

  find_program(_vexis_fastddsgen fastddsgen)
  if(_vexis_fastddsgen)
    set(${OUT_VAR} "${_vexis_fastddsgen}" PARENT_SCOPE)
  else()
    message(FATAL_ERROR "fastddsgen not found. Set PATH or install Vexis dependencies.")
  endif()
endfunction()

# These headers are read by other helpers during configure, before file(GENERATE)
# would run. Preserve mtimes when their contents are unchanged.
function(_vexis_write_if_changed path content)
  if(EXISTS "${path}")
    file(READ "${path}" previous)
    if(previous STREQUAL content)
      return()
    endif()
  endif()
  file(WRITE "${path}" "${content}")
endfunction()

# Publish a complete set of generated text files. An output directory may also
# contain handwritten files or output from another generator target.
function(_vexis_publish_generated output owner stage)
  set(manifest "${output}/.vexis-${owner}.files")
  set(files)
  if(stage)
    file(GLOB_RECURSE files RELATIVE "${stage}" "${stage}/*")
    foreach(path IN LISTS files)
      file(READ "${stage}/${path}" content)
      _vexis_write_if_changed("${output}/${path}" "${content}")
    endforeach()
    file(REMOVE_RECURSE "${stage}")
  endif()
  if(EXISTS "${manifest}")
    file(STRINGS "${manifest}" previous)
    foreach(path IN LISTS previous)
      if(NOT path IN_LIST files AND path MATCHES "^(include|src)/" AND
         NOT path MATCHES "/[.][.](/|$)")
        file(REMOVE "${output}/${path}")
      endif()
    endforeach()
  endif()
  if(stage)
    string(REPLACE ";" "\n" contents "${files}")
    _vexis_write_if_changed("${manifest}" "${contents}\n")
  else()
    file(REMOVE "${manifest}")
  endif()
endfunction()

function(vexis_generate_idl)
  set(_options TYPEOBJECT)
  set(_one_value_args TARGET IDL_ROOT OUTPUT_DIR AGGREGATE_HEADER)
  set(_multi_value_args PACKAGES IDL_FILES INCLUDE_DIRS FASTDDSGEN_ARGS)
  cmake_parse_arguments(VEXIS_IDL
    "${_options}" "${_one_value_args}" "${_multi_value_args}" ${ARGN})

  if(NOT VEXIS_IDL_TARGET)
    message(FATAL_ERROR "vexis_generate_idl requires TARGET")
  endif()
  if(NOT VEXIS_IDL_IDL_ROOT AND NOT VEXIS_IDL_IDL_FILES)
    message(FATAL_ERROR "vexis_generate_idl requires IDL_ROOT/PACKAGES or IDL_FILES")
  endif()

  _vexis_find_fastddsgen(_fastddsgen)

  # 默认落到工程目录下、与 include/src 并列的 idl_gen/，而不是 build 目录：
  # 这样 cmake 配置阶段生成完，文件就是稳定的真实文件，IDE 能解析、写 include 不再“盲写”。
  if(VEXIS_IDL_OUTPUT_DIR)
    set(_out_dir "${VEXIS_IDL_OUTPUT_DIR}")
  else()
    set(_out_dir "${CMAKE_CURRENT_SOURCE_DIR}/idl_gen")
  endif()
  # 头文件与源文件分类存放：
  #   <out>/include/<pkg>/msg/  —— .h / .hpp / .ipp（-I=<out>/include，按 <pkg>/msg/... 引用）
  #   <out>/src/                —— 平铺的 .cxx（编进 .so，不进 include 树）
  set(_include_out "${_out_dir}/include")
  set(_src_out "${_out_dir}/src")

  set(_idl_files ${VEXIS_IDL_IDL_FILES})
  foreach(_package IN LISTS VEXIS_IDL_PACKAGES)
    file(GLOB _package_idls CONFIGURE_DEPENDS
      "${VEXIS_IDL_IDL_ROOT}/${_package}/*.idl")
    list(APPEND _idl_files ${_package_idls})
  endforeach()
  list(REMOVE_DUPLICATES _idl_files)

  set(_include_args)
  if(VEXIS_IDL_IDL_ROOT)
    list(APPEND _include_args -I "${VEXIS_IDL_IDL_ROOT}")
  endif()
  foreach(_include_dir IN LISTS VEXIS_IDL_INCLUDE_DIRS)
    list(APPEND _include_args -I "${_include_dir}")
  endforeach()
  if(EXISTS "${VEXIS_IDL_DIR}")
    list(APPEND _include_args -I "${VEXIS_IDL_DIR}")
  endif()

  set(_extra_args)
  if(NOT VEXIS_IDL_TYPEOBJECT)
    list(APPEND _extra_args -no-typeobjectsupport)
  endif()
  list(APPEND _extra_args ${VEXIS_IDL_FASTDDSGEN_ARGS})

  set(_idl_sources)
  set(_idl_header_dirs)
  set(_configure_deps)
  string(RANDOM _id)
  set(_stage "${CMAKE_CURRENT_BINARY_DIR}/CMakeFiles/vexis-idl-${_id}")
  file(MAKE_DIRECTORY "${_stage}/src" "${_stage}/include")
  foreach(_idl IN LISTS _idl_files)
    get_filename_component(_idl_abs "${_idl}" ABSOLUTE)
    get_filename_component(_idl_dir "${_idl_abs}" DIRECTORY)
    if(VEXIS_IDL_IDL_ROOT)
      file(RELATIVE_PATH _rel_dir "${VEXIS_IDL_IDL_ROOT}" "${_idl_dir}")
      if(_rel_dir MATCHES "^\\.\\.")
        set(_rel_dir "")
      endif()
    else()
      set(_rel_dir "")
    endif()

    set(_idl_out_dir "${_stage}/include/${_rel_dir}")
    get_filename_component(_idl_name "${_idl_abs}" NAME_WE)

    # fastddsgen (-cs -typeros2 -public-members) 为每个 idl 生成两个 .cxx：类型定义 + PubSubTypes。
    # 这些 .cxx 含构造/析构及 fastcdr 序列化实现，必须被编译进库，
    # 否则使用方会报一堆 undefined reference。生成在 include 目录后，统一挪到 src/。
    set(_cxx_names "${_idl_name}.cxx" "${_idl_name}PubSubTypes.cxx")
    if(VEXIS_IDL_TYPEOBJECT)
      list(APPEND _cxx_names "${_idl_name}TypeObjectSupport.cxx")
    endif()

    # —— 在 configure 阶段（cmake ..）直接生成，make 时只编译 ——
    file(MAKE_DIRECTORY "${_idl_out_dir}")
    execute_process(
      COMMAND "${_fastddsgen}" -cs -typeros2 -public-members ${_extra_args}
              ${_include_args} -d "${_idl_out_dir}" -flat-output-dir -replace "${_idl_abs}"
      RESULT_VARIABLE _gen_rc
      OUTPUT_VARIABLE _gen_out
      ERROR_VARIABLE  _gen_out)
    if(NOT _gen_rc EQUAL 0)
      file(REMOVE_RECURSE "${_stage}")
      message(FATAL_ERROR "vexis_generate_idl: fastddsgen 失败 (${_idl_abs}):\n${_gen_out}")
    endif()

    # 把 .cxx 从 include 目录移到 src/（头文件 .h/.hpp/.ipp 留在 include 目录）
    foreach(_cxx_name IN LISTS _cxx_names)
      if(EXISTS "${_idl_out_dir}/${_cxx_name}")
        file(RENAME "${_idl_out_dir}/${_cxx_name}" "${_stage}/src/${_cxx_name}")
      endif()
      list(APPEND _idl_sources "${_src_out}/${_cxx_name}")
    endforeach()
    list(APPEND _idl_header_dirs "${_include_out}/${_rel_dir}")
    list(APPEND _configure_deps "${_idl_abs}")
  endforeach()
  list(REMOVE_DUPLICATES _idl_header_dirs)

  # 编辑任意 .idl 后重新 cmake 即会重新生成（让 cmake 把 .idl 纳入 reconfigure 触发条件）。
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${_configure_deps})

  # 聚合总头：把所有生成的类型头收进一个稳定的头（思路同 00_idl_gen.sh 的 gen_types.h）。
  # 使用方只 `#include "idl_types.h"` 即可，新增/删除 idl 不必再改代码里的 include。
  # 默认名用 idl_types.h（不与内置 vexis_idl/gen_types.h 撞名；可用 AGGREGATE_HEADER 改）。
  set(_agg_name "idl_types.h")
  if(VEXIS_IDL_AGGREGATE_HEADER)
    set(_agg_name "${VEXIS_IDL_AGGREGATE_HEADER}")
  endif()
  file(GLOB_RECURSE _all_headers RELATIVE "${_stage}/include" "${_stage}/include/*.h")
  list(SORT _all_headers)
  set(_agg_body "// Auto-generated by vexis_generate_idl(); do not edit.\n#pragma once\n")
  foreach(_h IN LISTS _all_headers)
    if(NOT _h STREQUAL "${_agg_name}")
      string(APPEND _agg_body "#include \"${_h}\"\n")
    endif()
  endforeach()
  file(WRITE "${_stage}/include/${_agg_name}" "${_agg_body}")
  _vexis_publish_generated("${_out_dir}" "idl-${VEXIS_IDL_TARGET}" "${_stage}")

  # 生成已在 configure 完成；保留一个空 target 以兼容 add_dependencies(... IDL_TARGET) 的写法。
  add_custom_target(${VEXIS_IDL_TARGET})

  set(${VEXIS_IDL_TARGET}_IDL_OUTPUT_DIR "${_out_dir}" PARENT_SCOPE)
  set(${VEXIS_IDL_TARGET}_IDL_INCLUDE_DIR "${_include_out}" PARENT_SCOPE)
  set(${VEXIS_IDL_TARGET}_IDL_SRC_DIR "${_src_out}" PARENT_SCOPE)
  # 聚合总头的引用名（使用方 #include 它即可）。
  set(${VEXIS_IDL_TARGET}_IDL_AGGREGATE_HEADER "${_agg_name}" PARENT_SCOPE)
  # 导出生成的 .cxx 列表，供 vexis_add_channel_library 编进库。
  set(${VEXIS_IDL_TARGET}_IDL_SOURCES "${_idl_sources}" PARENT_SCOPE)
  # 导出每个包的头文件目录，平铺 .cxx 需靠它解析 bare-name include。
  set(${VEXIS_IDL_TARGET}_IDL_HEADER_DIRS "${_idl_header_dirs}" PARENT_SCOPE)
endfunction()

function(vexis_generate_lcm)
  cmake_parse_arguments(VEXIS_LCM "" "TARGET;LCM_ROOT;OUTPUT_DIR;AGGREGATE_HEADER"
                        "PACKAGES;LCM_FILES" ${ARGN})
  if(NOT VEXIS_LCM_TARGET)
    message(FATAL_ERROR "vexis_generate_lcm requires TARGET")
  endif()
  set(_out "${VEXIS_LCM_OUTPUT_DIR}")
  if(NOT _out)
    set(_out "${CMAKE_CURRENT_SOURCE_DIR}/lcm_gen")
  endif()
  get_filename_component(_out "${_out}" ABSOLUTE)
  set(_files ${VEXIS_LCM_LCM_FILES})
  foreach(_package IN LISTS VEXIS_LCM_PACKAGES)
    file(GLOB _package_files CONFIGURE_DEPENDS "${VEXIS_LCM_LCM_ROOT}/${_package}/*.lcm")
    list(APPEND _files ${_package_files})
  endforeach()
  list(REMOVE_DUPLICATES _files)
  # An existing package may become empty after removing its last schema.
  if(NOT _files AND (NOT VEXIS_LCM_PACKAGES OR
      NOT EXISTS "${_out}/.vexis-lcm-${VEXIS_LCM_TARGET}.files"))
    message(FATAL_ERROR "vexis_generate_lcm requires LCM_FILES or LCM_ROOT/PACKAGES")
  endif()

  # Unlike the Java DDS generator, lcm-gen is a native executable: select the
  # build HOST, not the cross-compilation target. Never execute an ARM binary
  # on an x86 host merely because the target SDK is AArch64.
  set(_host "${CMAKE_HOST_SYSTEM_PROCESSOR}")
  if(_host MATCHES "^(amd64|AMD64|x86_64)$")
    set(_host x86_64)
  elseif(_host MATCHES "^(aarch64|arm64)$")
    set(_host aarch64)
  endif()
  set(_generator "${VEXIS_LCM_GEN}")
  if(NOT _generator)
    set(_candidates "${_VEXIS_SDK_PREFIX}/dependencies/${_host}/lcm/bin/lcm-gen")
    if(_host STREQUAL VEXIS_TARGET_PROCESSOR)
      list(APPEND _candidates "${_VEXIS_SDK_PREFIX}/dependencies/lcm/bin/lcm-gen")
    endif()
    if(_host STREQUAL "x86_64")
      list(APPEND _candidates "/opt/vexis-x86/dependencies/lcm/bin/lcm-gen")
    endif()
    foreach(_candidate IN LISTS _candidates)
      if(EXISTS "${_candidate}")
        set(_generator "${_candidate}")
        break()
      endif()
    endforeach()
    if(NOT _generator)
      find_program(_generator_in_path lcm-gen)
      set(_generator "${_generator_in_path}")
    endif()
  endif()
  if(NOT _generator)
    message(FATAL_ERROR "Host lcm-gen not found; set VEXIS_LCM_GEN to a host executable")
  endif()
  set(_include "${_out}/include")
  string(RANDOM _id)
  set(_stage "${CMAKE_CURRENT_BINARY_DIR}/CMakeFiles/vexis-lcm-${_id}")
  file(MAKE_DIRECTORY "${_stage}/include")
  if(_files)
    execute_process(COMMAND "${_generator}" -x --cpp-std=c++11
                    --cpp-hpath "${_stage}/include" ${_files}
                    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
                    RESULT_VARIABLE _result OUTPUT_VARIABLE _stdout ERROR_VARIABLE _stderr)
    if(NOT _result EQUAL 0)
      file(REMOVE_RECURSE "${_stage}")
      message(FATAL_ERROR "lcm-gen failed: ${_stdout}\n${_stderr}")
    endif()
  endif()
  set(_aggregate "${VEXIS_LCM_AGGREGATE_HEADER}")
  if(NOT _aggregate)
    set(_aggregate lcm_types.h)
  endif()
  file(GLOB_RECURSE _headers RELATIVE "${_stage}/include" "${_stage}/include/*.hpp")
  list(SORT _headers)
  set(_body "// Auto-generated by vexis_generate_lcm(); do not edit.\n#pragma once\n")
  foreach(_header IN LISTS _headers)
    string(APPEND _body "#include \"${_header}\"\n")
  endforeach()
  file(WRITE "${_stage}/include/${_aggregate}" "${_body}")
  _vexis_publish_generated("${_out}" "lcm-${VEXIS_LCM_TARGET}" "${_stage}")
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${_files})
  add_custom_target(${VEXIS_LCM_TARGET})
  set(${VEXIS_LCM_TARGET}_LCM_INCLUDE_DIR "${_include}" PARENT_SCOPE)
  set(${VEXIS_LCM_TARGET}_LCM_OUTPUT_DIR "${_out}" PARENT_SCOPE)
endfunction()

function(vexis_add_channel_library)
  set(_one_value_args TARGET IDL_TARGET IDL_OUTPUT_DIR)
  set(_multi_value_args SOURCES INCLUDE_DIRS LIBRARIES)
  cmake_parse_arguments(VEXIS_CH
    "" "${_one_value_args}" "${_multi_value_args}" ${ARGN})

  if(NOT VEXIS_CH_TARGET)
    message(FATAL_ERROR "vexis_add_channel_library requires TARGET")
  endif()

  # 把生成的 IDL .cxx 一并编进库（vexis_generate_idl 通过 <TARGET>_IDL_SOURCES 导出）。
  set(_ch_sources ${VEXIS_CH_SOURCES})
  if(VEXIS_CH_IDL_TARGET)
    list(APPEND _ch_sources ${${VEXIS_CH_IDL_TARGET}_IDL_SOURCES})
  endif()

  add_library(${VEXIS_CH_TARGET} SHARED ${_ch_sources})
  if(VEXIS_CH_IDL_TARGET)
    add_dependencies(${VEXIS_CH_TARGET} ${VEXIS_CH_IDL_TARGET})
  endif()
  # 生成代码沿用 Vexis 本体的 -fpermissive，规避 fastdds 生成码的告警当错误。
  target_compile_options(${VEXIS_CH_TARGET} PRIVATE -fpermissive)

  # 用户代码按包名引用生成类型（如 #include "my_msgs/msg/SensorStatePubSubTypes.h"）：
  # -I 指向 <out>/include。
  target_include_directories(${VEXIS_CH_TARGET} SYSTEM PUBLIC
    ${DEPENDS_INCLUDE_PATH}
  )
  target_include_directories(${VEXIS_CH_TARGET} PUBLIC
    ${CMAKE_CURRENT_LIST_DIR}/../../../include
    ${CMAKE_CURRENT_LIST_DIR}/../../../include/vexis_idl
    ${VEXIS_CH_IDL_OUTPUT_DIR}/include
    ${VEXIS_CH_INCLUDE_DIRS}
  )
  # 平铺到 src/ 的 .cxx 用 bare-name 引用头文件（如 #include "SensorState.h"），
  # 需把各包的头文件目录加进编译路径（仅本库编译用，PRIVATE）。
  if(VEXIS_CH_IDL_TARGET)
    target_include_directories(${VEXIS_CH_TARGET} PRIVATE
      ${${VEXIS_CH_IDL_TARGET}_IDL_HEADER_DIRS})
  endif()
  target_link_directories(${VEXIS_CH_TARGET} PUBLIC
    ${VEXIS_LIB_PATH})
  # Generated channel headers contain FastDDS/FastCDR types, so ordinary
  # consumers must inherit the private ABI definition. A mixed ROS 2 process
  # should link this library privately from its dedicated Vexis wrapper target.
  target_link_libraries(${VEXIS_CH_TARGET} PUBLIC
    ${VEXIS_LIB}
    ${VEXIS_CH_LIBRARIES})
endfunction()
