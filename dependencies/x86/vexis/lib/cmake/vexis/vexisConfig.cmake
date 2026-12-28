include("${CMAKE_CURRENT_LIST_DIR}/vexis.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/VexisCommsInterfaces.cmake" OPTIONAL)

set(vexis_FOUND TRUE)

# Archive packages cannot ask a package manager to install their dependencies.
# Detect an incomplete extraction here instead of producing a later linker
# error with an unexplained -lvexis_* name.
foreach(_vexis_requires_core Comms Log SHM LCM TF Utils Mcap Database Messages)
  if(vexis_${_vexis_requires_core}_FOUND AND NOT vexis_Core_FOUND)
    set(vexis_FOUND FALSE)
    set(vexis_NOT_FOUND_MESSAGE
        "Vexis ${_vexis_requires_core} is installed without required Core")
  endif()
endforeach()
if(vexis_DDS_FOUND AND
   (NOT vexis_Core_FOUND OR NOT vexis_Messages_FOUND))
  set(vexis_FOUND FALSE)
  set(vexis_NOT_FOUND_MESSAGE
      "Vexis DDS requires installed Core and Messages components")
endif()
if(vexis_Zenoh_FOUND AND
   (NOT vexis_Core_FOUND OR NOT vexis_Messages_FOUND))
  set(vexis_FOUND FALSE)
  set(vexis_NOT_FOUND_MESSAGE
      "Vexis Zenoh requires installed Core and Messages components")
endif()
if(vexis_Tools_FOUND AND
   (NOT vexis_Core_FOUND OR NOT vexis_Messages_FOUND OR NOT vexis_DDS_FOUND))
  set(vexis_FOUND FALSE)
  set(vexis_NOT_FOUND_MESSAGE
      "Vexis Tools requires installed Core, Messages and DDS components")
endif()

foreach(_vexis_component IN LISTS vexis_FIND_COMPONENTS)
  string(TOLOWER "${_vexis_component}" _vexis_component_lower)
  if(_vexis_component_lower STREQUAL "core")
    set(_vexis_component_canonical Core)
  elseif(_vexis_component_lower STREQUAL "comms")
    set(_vexis_component_canonical Comms)
  elseif(_vexis_component_lower STREQUAL "messages")
    set(_vexis_component_canonical Messages)
  elseif(_vexis_component_lower STREQUAL "shm")
    set(_vexis_component_canonical SHM)
  elseif(_vexis_component_lower STREQUAL "dds")
    set(_vexis_component_canonical DDS)
  elseif(_vexis_component_lower STREQUAL "zenoh")
    set(_vexis_component_canonical Zenoh)
  elseif(_vexis_component_lower STREQUAL "lcm")
    set(_vexis_component_canonical LCM)
  elseif(_vexis_component_lower STREQUAL "tf")
    set(_vexis_component_canonical TF)
  elseif(_vexis_component_lower STREQUAL "log")
    set(_vexis_component_canonical Log)
  elseif(_vexis_component_lower STREQUAL "utils")
    set(_vexis_component_canonical Utils)
  elseif(_vexis_component_lower STREQUAL "mcap")
    set(_vexis_component_canonical Mcap)
  elseif(_vexis_component_lower STREQUAL "database")
    set(_vexis_component_canonical Database)
  elseif(_vexis_component_lower STREQUAL "tools")
    set(_vexis_component_canonical Tools)
  else()
    set(vexis_FOUND FALSE)
    set(vexis_NOT_FOUND_MESSAGE
        "Unknown Vexis component: ${_vexis_component}")
    break()
  endif()
  if(NOT vexis_${_vexis_component_canonical}_FOUND)
    set(vexis_FOUND FALSE)
    set(vexis_NOT_FOUND_MESSAGE
        "Requested Vexis component is not installed: ${_vexis_component}")
    break()
  endif()
endforeach()
