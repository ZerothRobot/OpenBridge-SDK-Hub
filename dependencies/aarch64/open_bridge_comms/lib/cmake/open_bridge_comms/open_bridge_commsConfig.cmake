
####### Expanded from @PACKAGE_INIT@ by configure_package_config_file() #######
####### Any changes to this file will be overwritten by the next CMake run ####
####### The input file was open_bridge_commsConfig.cmake.in                            ########

get_filename_component(PACKAGE_PREFIX_DIR "${CMAKE_CURRENT_LIST_DIR}/../../../" ABSOLUTE)

macro(set_and_check _var _file)
  set(${_var} "${_file}")
  if(NOT EXISTS "${_file}")
    message(FATAL_ERROR "File or directory ${_file} referenced by variable ${_var} does not exist !")
  endif()
endmacro()

macro(check_required_components _NAME)
  foreach(comp ${${_NAME}_FIND_COMPONENTS})
    if(NOT ${_NAME}_${comp}_FOUND)
      if(${_NAME}_FIND_REQUIRED_${comp})
        set(${_NAME}_FOUND FALSE)
      endif()
    endif()
  endforeach()
endmacro()

####################################################################################
include(CMakeFindDependencyMacro)
find_dependency(Threads)
if(NOT DEFINED VEXIS_SDK_ROOT)
  set(VEXIS_SDK_ROOT "/opt/vexis-aarch64")
endif()
find_dependency(vexis 0.11.0 COMPONENTS Comms DDS SHM CONFIG PATHS "${VEXIS_SDK_ROOT}"
                NO_DEFAULT_PATH NO_CMAKE_FIND_ROOT_PATH)
if(NOT TARGET open_bridge_comms_sdk)
  add_library(open_bridge_comms_sdk INTERFACE IMPORTED)
  set_target_properties(open_bridge_comms_sdk PROPERTIES
    INTERFACE_LINK_LIBRARIES "Vexis::Comms;Vexis::DDS;Vexis::SHM")
endif()
include("${CMAKE_CURRENT_LIST_DIR}/open_bridgeCommsTargets.cmake")
set(open_bridge_comms_HAS_VR_TELEOP TRUE)
set(open_bridge_comms_HAS_AUDIO TRUE)
set(open_bridge_comms_HAS_AUDIO_SPEAK TRUE)
set(open_bridge_comms_HAS_AUDIO_WAKE TRUE)
set(open_bridge_comms_HAS_AUDIO_VAD TRUE)
set(open_bridge_comms_HAS_AUDIO_RAW_PCM TRUE)
set(open_bridge_comms_HAS_AUDIO_RAW_INFO TRUE)
