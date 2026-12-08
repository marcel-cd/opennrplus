# SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
# SPDX-License-Identifier: Apache-2.0

cmake_minimum_required(VERSION 3.20.0)

# Shared modules of this monorepo (no west manifest, no submodules).
list(APPEND EXTRA_ZEPHYR_MODULES
  ${CMAKE_CURRENT_SOURCE_DIR}/../../stack
  ${CMAKE_CURRENT_SOURCE_DIR}/../../tybus
  ${CMAKE_CURRENT_SOURCE_DIR}/../../join
)

# The settings file (plan 4.10): no node without one.
set(ONRP_CONF_PART node)
include(${CMAKE_CURRENT_SOURCE_DIR}/../../conf/conf.cmake)

find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})

project(onrp_node)

# CONFIGURE_DEPENDS: a new .c under src/ is picked up by the next build.
file(GLOB_RECURSE app_sources CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/*.c")
# Shell front-ends (*_shell.c) only with a shell (not in MEAS=floor).
if(NOT CONFIG_SHELL)
  list(FILTER app_sources EXCLUDE REGEX ".*_shell\\.c$")
endif()
# Stored MAC keys and autostart only with CONFIG_ONRP_NODE_MAC_STORE (not
# in the measurement builds; node_mac_store.h has the stubs).
if(NOT CONFIG_ONRP_NODE_MAC_STORE)
  list(FILTER app_sources EXCLUDE REGEX ".*/node_mac_store\\.c$")
endif()
# The join button, the shell and the node's own looking for a network,
# the reports every member sends and what the backend sends it, only with
# the stack's joining (CONFIG_ONRP_NODE_JOIN; join_button.h, join_auto.h,
# report.h, downlink.h have the stubs).
if(NOT CONFIG_ONRP_NODE_JOIN)
  list(FILTER app_sources EXCLUDE REGEX ".*/modules/(join|report|downlink|about)/.*\\.c$")
endif()
# The demo node's sensors and its RGB LED only with
# CONFIG_ONRP_NODE_SENSOR_APP (sensor_app.h and led.h have the stubs);
# without it, with joining, one plain LED (led_gpio.c).
if(NOT CONFIG_ONRP_NODE_SENSOR_APP)
  list(FILTER app_sources EXCLUDE REGEX ".*/modules/(sensor_app/.*|led/led)\\.c$")
endif()
if(CONFIG_ONRP_NODE_SENSOR_APP OR NOT CONFIG_ONRP_NODE_JOIN)
  list(FILTER app_sources EXCLUDE REGEX ".*/modules/led/led_gpio\\.c$")
endif()
if(NOT CONFIG_ONRP_NODE_IDENTITY_STORE)
  list(FILTER app_sources EXCLUDE REGEX ".*/identity_(store|key)\\.c$")
endif()
# Diagnostics on command (plan 6.2) only with CONFIG_ONRP_NODE_DIAG
# (node_diag.h has the stub); the stack's state as their messages from
# firmware/stack/src/diag/, next to our generated diagnostics_001.pb.h.
# The source the firmware was built from (the diagnostics, the node's
# info): git describe at configure time.
execute_process(COMMAND git describe --always --dirty --abbrev=7
                WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
                OUTPUT_VARIABLE ONRP_NODE_FW_VERSION
                OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
zephyr_compile_definitions(ONRP_NODE_FW_VERSION="${ONRP_NODE_FW_VERSION}")
# The image names its hardware model (plan 01 7.1a, doc/node/update.org):
# MCUboot's TLV 0xa0, one octet, from CONFIG_MCUBOOT_EXTRA_IMGTOOL_ARGS in
# boards/<board>.conf. It is in the signed part of the image; an update
# for another model is refused. It must be the model the code has.
if(CONFIG_BOOTLOADER_MCUBOOT)
  math(EXPR onrp_hw_hex "${CONFIG_ONRP_NODE_HW_MODEL}" OUTPUT_FORMAT HEXADECIMAL)
  string(TOLOWER "${CONFIG_MCUBOOT_EXTRA_IMGTOOL_ARGS}" onrp_imgtool_args)
  string(FIND "${onrp_imgtool_args} " "--custom-tlv 0xa0 ${onrp_hw_hex} " onrp_tlv_at)
  if(onrp_tlv_at EQUAL -1)
    message(FATAL_ERROR "CONFIG_MCUBOOT_EXTRA_IMGTOOL_ARGS must carry "
            "'--custom-tlv 0xa0 ${onrp_hw_hex}' (CONFIG_ONRP_NODE_HW_MODEL "
            "${CONFIG_ONRP_NODE_HW_MODEL}), see boards/<board>.conf")
  endif()
endif()
if(CONFIG_ONRP_NODE_DIAG)
  list(APPEND app_sources ${CMAKE_CURRENT_SOURCE_DIR}/../../stack/src/diag/diag_pb.c)
else()
  list(FILTER app_sources EXCLUDE REGEX ".*/modules/diag/.*\\.c$")
endif()
target_sources(app PRIVATE ${app_sources})

# The mesh Envelope (proto/ at the repository root, shared with the
# gateway host and the cloud), generated with nanopb at build time:
# `mac report` (modules/mac/node_report.c). The .options file next to
# the .proto sets the sizes.
set(ONRP_PROTO_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../../../proto)
list(APPEND CMAKE_MODULE_PATH ${ZEPHYR_BASE}/modules/nanopb)
include(nanopb)
set(NANOPB_IMPORT_DIRS ${ONRP_PROTO_DIR})
zephyr_nanopb_sources(app ${ONRP_PROTO_DIR}/mesh-messages_001.proto
                      ${ONRP_PROTO_DIR}/diagnostics_001.proto)

target_include_directories(app PRIVATE
  src
  src/app
  src/modules/identity
  src/modules/join
  src/modules/pingpong
  src/modules/mac
  src/modules/diag
  src/modules/radio
  src/modules/report
  src/modules/about
  src/modules/downlink
  src/modules/led
  src/modules/sensor_app
)
