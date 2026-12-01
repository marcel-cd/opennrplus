# OpenNR+ gateway — ESP32 host (ESP-IDF)
#
#   make host-build host-flash host-monitor   (from firmware/gateway)

cmake_minimum_required(VERSION 3.16)

# The join library shared with the node (firmware/join, component "join").
set(EXTRA_COMPONENT_DIRS ${CMAKE_CURRENT_LIST_DIR}/../../join)

include($ENV{IDF_PATH}/tools/cmake/project.cmake)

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

project(onrp_gateway_host)
