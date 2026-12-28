#----------------------------------------------------------------
# Generated CMake target import file for configuration "Release".
#----------------------------------------------------------------

# Commands may need to know the format version.
set(CMAKE_IMPORT_FILE_VERSION 1)

# Import target "vexis::open_bridge_comms" for configuration "Release"
set_property(TARGET vexis::open_bridge_comms APPEND PROPERTY IMPORTED_CONFIGURATIONS RELEASE)
set_target_properties(vexis::open_bridge_comms PROPERTIES
  IMPORTED_LOCATION_RELEASE "${_IMPORT_PREFIX}/lib/libvexis_open_bridge_comms.so.0.11.0"
  IMPORTED_SONAME_RELEASE "libvexis_open_bridge_comms.so.0.11"
  )

list(APPEND _IMPORT_CHECK_TARGETS vexis::open_bridge_comms )
list(APPEND _IMPORT_CHECK_FILES_FOR_vexis::open_bridge_comms "${_IMPORT_PREFIX}/lib/libvexis_open_bridge_comms.so.0.11.0" )

# Commands beyond this point should not need to know the version.
set(CMAKE_IMPORT_FILE_VERSION)
