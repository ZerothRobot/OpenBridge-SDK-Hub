set(CPACK_GENERATOR DEB)
set(CPACK_PACKAGING_INSTALL_PREFIX "/root/open_bridge/deploy")
set(CPACK_PACKAGE_NAME "open-bridge-deploy-aarch64")
set(CPACK_PACKAGE_VERSION "${OPEN_BRIDGE_SDK_VERSION}")
set(CPACK_PACKAGE_FILE_NAME "${CPACK_PACKAGE_NAME}.v${CPACK_PACKAGE_VERSION}.arm64")
set(CPACK_PACKAGE_DIRECTORY "${CMAKE_BINARY_DIR}")
set(CPACK_DEBIAN_FILE_NAME "${CPACK_PACKAGE_FILE_NAME}.deb")
set(CPACK_DEBIAN_PACKAGE_ARCHITECTURE arm64)
set(CPACK_PACKAGE_CONTACT "robot.cn")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "OpenBridge user Walk application and motion SDK runtime")
execute_process(COMMAND git symbolic-ref --short HEAD
  WORKING_DIRECTORY "${CMAKE_CURRENT_LIST_DIR}"
  OUTPUT_VARIABLE _ob_git_branch OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
if(NOT _ob_git_branch)
  execute_process(COMMAND git rev-parse --abbrev-ref HEAD
    WORKING_DIRECTORY "${CMAKE_CURRENT_LIST_DIR}"
    OUTPUT_VARIABLE _ob_git_branch OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
endif()
execute_process(COMMAND git rev-parse --short HEAD
  WORKING_DIRECTORY "${CMAKE_CURRENT_LIST_DIR}"
  OUTPUT_VARIABLE _ob_git_commit OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
execute_process(COMMAND git status --porcelain --untracked-files=no
  WORKING_DIRECTORY "${CMAKE_CURRENT_LIST_DIR}"
  OUTPUT_VARIABLE _ob_git_dirty OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
if(_ob_git_commit AND _ob_git_dirty)
  string(APPEND _ob_git_commit "-dirty")
endif()
if(NOT _ob_git_branch)
  set(_ob_git_branch "unknown")
endif()
if(NOT _ob_git_commit)
  set(_ob_git_commit "uncommitted")
endif()
string(TIMESTAMP _ob_build_time "%Y-%m-%dT%H:%M:%SZ" UTC)
string(CONCAT CPACK_DEBIAN_PACKAGE_DESCRIPTION
  "OpenBridge user Walk example application, model assets and SDK runtime.\n"
  "X-Robot-Suite: robot\n"
  "X-Robot-Component: deploy\n"
  "X-Robot-Install-Path: ${CPACK_PACKAGING_INSTALL_PREFIX}\n"
  "X-Robot-Git-Branch: ${_ob_git_branch}\n"
  "X-Robot-Git-Commit: ${_ob_git_commit}\n"
  "X-Robot-Build-Time: ${_ob_build_time}")
set(CPACK_DEBIAN_PACKAGE_DEPENDS "vexis-aarch64 (>= 0.11.0), vexis-open-bridge-comms-aarch64 (>= 0.11.0)")
set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS OFF)
set(CPACK_DEBIAN_PACKAGE_CONTROL_STRICT_PERMISSION TRUE)
set(CPACK_DEBIAN_PACKAGE_CONTROL_EXTRA "${CMAKE_CURRENT_LIST_DIR}/postinst")
