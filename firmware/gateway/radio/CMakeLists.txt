# SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
# SPDX-License-Identifier: Apache-2.0

cmake_minimum_required(VERSION 3.20.0)

# Shared modules of this monorepo (no west manifest, no submodules).
list(APPEND EXTRA_ZEPHYR_MODULES
  ${CMAKE_CURRENT_SOURCE_DIR}/../../stack
  ${CMAKE_CURRENT_SOURCE_DIR}/../../tybus
)

# The settings file: no radio without one.
set(ONRP_CONF_PART radio)
include(${CMAKE_CURRENT_SOURCE_DIR}/../../conf/conf.cmake)

find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})

project(onrp_gateway_radio)

# CONFIGURE_DEPENDS: a new .c under src/ is picked up by the next build.
file(GLOB_RECURSE app_sources CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/*.c")
if(NOT CONFIG_SHELL)
  list(FILTER app_sources EXCLUDE REGEX ".*_shell\\.c$")
endif()
# Diagnostics: the stack's state as onrp.diag messages
# (firmware/stack/src/diag/) next to our generated diagnostics_001.pb.h.
list(APPEND app_sources ${CMAKE_CURRENT_SOURCE_DIR}/../../stack/src/diag/diag_pb.c)
target_sources(app PRIVATE ${app_sources})

set(ONRP_PROTO_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../../../proto)
list(APPEND CMAKE_MODULE_PATH ${ZEPHYR_BASE}/modules/nanopb)
include(nanopb)
set(NANOPB_IMPORT_DIRS ${ONRP_PROTO_DIR})
zephyr_nanopb_sources(app ${ONRP_PROTO_DIR}/diagnostics_001.proto)
# What the radio was built with, for the cloud (gw_settings.c).
zephyr_nanopb_sources(app ${ONRP_PROTO_DIR}/settings_001.proto)

# The firmware's version for the diagnostics: git describe at configure
# time, from the newest gateway/<semver> tag (as the host's, ../host).
execute_process(COMMAND git describe --tags --always --dirty --abbrev=7 --match gateway/*
                WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
                OUTPUT_VARIABLE ONRP_RADIO_FW_VERSION
                OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
string(REGEX REPLACE "^gateway/" "" ONRP_RADIO_FW_VERSION "${ONRP_RADIO_FW_VERSION}")
# A version name of one's own, as the host's: ONRP_GW_VERSION.
if(NOT "$ENV{ONRP_GW_VERSION}" STREQUAL "")
  set(ONRP_RADIO_FW_VERSION "$ENV{ONRP_GW_VERSION}")
endif()
zephyr_compile_definitions(ONRP_RADIO_FW_VERSION="${ONRP_RADIO_FW_VERSION}")

target_include_directories(app PRIVATE
  src
  src/app
  src/modules/link
  src/modules/mac
)
