# OpenNR+ gateway — ESP32 host (ESP-IDF)
#
#   make host-build host-flash host-monitor   (from firmware/gateway)

cmake_minimum_required(VERSION 3.16)

# The join library shared with the node (firmware/join, component "join").
set(EXTRA_COMPONENT_DIRS ${CMAKE_CURRENT_LIST_DIR}/../../join)

# The settings file (firmware/conf/): no host without one; its
# part after the build profile's defaults (Makefile: SDKCONFIG_DEFAULTS).
# ESP-IDF takes defaults only into a new sdkconfig: after a change of the
# file the check below asks for `make host-config`.
set(ONRP_CONF_PART host)
include(${CMAKE_CURRENT_LIST_DIR}/../../conf/conf.cmake)
if(NOT "$ENV{SDKCONFIG_DEFAULTS}" STREQUAL "")
    set(SDKCONFIG_DEFAULTS "$ENV{SDKCONFIG_DEFAULTS}")
else()
    set(SDKCONFIG_DEFAULTS sdkconfig.defaults)
endif()
list(APPEND SDKCONFIG_DEFAULTS ${ONRP_CONF_FRAGMENT})

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
# One lock of the managed components per chip: the boards take different
# Ethernet drivers (main/idf_component.yml).
idf_build_set_property(DEPENDENCIES_LOCK dependencies.lock.${IDF_TARGET})

# Monorepo: version from the newest gateway/<semver> tag only —
# ESP-IDF's default `git describe` would also match the node's tags.
# -dirty only for changes in the gateway's inputs.
execute_process(
    COMMAND git describe --tags --always --match gateway/*
    WORKING_DIRECTORY ${CMAKE_CURRENT_LIST_DIR}
    OUTPUT_VARIABLE PROJECT_VER
    OUTPUT_STRIP_TRAILING_WHITESPACE
    ERROR_QUIET)
string(REGEX REPLACE "^gateway/" "" PROJECT_VER "${PROJECT_VER}")
execute_process(
    COMMAND git diff-index --quiet HEAD -- .. ../../../proto
    WORKING_DIRECTORY ${CMAKE_CURRENT_LIST_DIR}
    RESULT_VARIABLE _ver_dirty
    OUTPUT_QUIET ERROR_QUIET)
if(NOT _ver_dirty EQUAL 0)
    set(PROJECT_VER "${PROJECT_VER}-dirty")
endif()
# A version name of one's own in place of git's: ONRP_GW_VERSION in the
# environment (a maker's builds, a bench's images of the same commit).
if(NOT "$ENV{ONRP_GW_VERSION}" STREQUAL "")
    set(PROJECT_VER "$ENV{ONRP_GW_VERSION}")
endif()
# The cloud shows it: a new commit configures anew.
execute_process(
    COMMAND git rev-parse --path-format=absolute --git-path logs/HEAD
    WORKING_DIRECTORY ${CMAKE_CURRENT_LIST_DIR}
    OUTPUT_VARIABLE _git_head
    OUTPUT_STRIP_TRAILING_WHITESPACE
    ERROR_QUIET)
if(EXISTS "${_git_head}")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_git_head}")
endif()

project(onrp_gateway_host)

# Every value of the settings file in the build as written.
include(${CMAKE_CURRENT_LIST_DIR}/../../conf/conf_verify.cmake)
onrp_conf_verify()
