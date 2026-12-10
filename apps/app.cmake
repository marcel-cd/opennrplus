# SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
# SPDX-License-Identifier: Apache-2.0
#
# The build of a node app (apps/<name>/, firmware/node/app, or an app in a
# repository of its own: apps/new-app.sh). In the app's
# CMakeLists.txt: include() this before find_package(Zephyr), then call
# onrp_node_app() after it. It brings
#  - the stack's Zephyr modules (firmware/stack, tybus, join),
#  - the settings file's node part (firmware/conf/conf.cmake),
#  - what every node is built with (node.conf) and the board's part
#    (boards/<board>.conf, .overlay): after the app's prj.conf and its own
#    boards/ files, before its extra files (EXTRA_CONF_FILE),
#  - the check that the image names the hardware model the code has.

get_filename_component(ONRP_APPS_DIR ${CMAKE_CURRENT_LIST_DIR} ABSOLUTE)
get_filename_component(ONRP_FIRMWARE_DIR ${ONRP_APPS_DIR}/../firmware ABSOLUTE)

# OpenNR+'s root, also for the app's Kconfig, which sources
# "$(ONRP_ROOT)/apps/Kconfig.node" — wherever the app lives.
get_filename_component(_onrp_root ${ONRP_APPS_DIR}/.. ABSOLUTE)
set(ENV{ONRP_ROOT} ${_onrp_root})

list(APPEND EXTRA_ZEPHYR_MODULES
  ${ONRP_FIRMWARE_DIR}/stack
  ${ONRP_FIRMWARE_DIR}/tybus
  ${ONRP_FIRMWARE_DIR}/join
)

# The settings file (plan 4.10): no node without one.
set(ONRP_CONF_PART node)
include(${ONRP_FIRMWARE_DIR}/conf/conf.cmake)

# The board, e.g. nrf9151dk/nrf9151/ns; its files are nrf9151dk_nrf9151_ns.*.
# Under sysbuild (every node app: MCUboot) it is in sysbuild's cache,
# which find_package() reads only later.
set(_onrp_target "${BOARD}")
if(NOT _onrp_target AND DEFINED SYSBUILD_CACHE)
  file(STRINGS "${SYSBUILD_CACHE}" _onrp_target REGEX "^BOARD:STRING=")
  string(REGEX REPLACE "^BOARD:STRING=" "" _onrp_target "${_onrp_target}")
endif()
if(NOT _onrp_target)
  message(FATAL_ERROR "apps/app.cmake: no board (west build -b <board>)")
endif()
string(REPLACE "/" "_" _onrp_board "${_onrp_target}")
set(_onrp_conf ${ONRP_APPS_DIR}/node.conf)
if(EXISTS ${ONRP_APPS_DIR}/boards/${_onrp_board}.conf)
  list(APPEND _onrp_conf ${ONRP_APPS_DIR}/boards/${_onrp_board}.conf)
endif()
list(PREPEND EXTRA_CONF_FILE ${_onrp_conf})
if(EXISTS ${ONRP_APPS_DIR}/boards/${_onrp_board}.overlay)
  list(APPEND EXTRA_DTC_OVERLAY_FILE ${ONRP_APPS_DIR}/boards/${_onrp_board}.overlay)
endif()

# After find_package(Zephyr). The image names its hardware model (plan 01
# 7.1a, doc/node/update.org): MCUboot's TLV 0xa0, one octet, from
# CONFIG_MCUBOOT_EXTRA_IMGTOOL_ARGS in boards/<board>.conf. It is in the
# signed part of the image; an update for another model is refused. It
# must be the model the code has (CONFIG_ONRP_NODE_HW_MODEL).
macro(onrp_node_app)
  if(CONFIG_BOOTLOADER_MCUBOOT)
    math(EXPR _onrp_hw "${CONFIG_ONRP_NODE_HW_MODEL}" OUTPUT_FORMAT HEXADECIMAL)
    string(TOLOWER "${CONFIG_MCUBOOT_EXTRA_IMGTOOL_ARGS}" _onrp_args)
    string(FIND "${_onrp_args} " "--custom-tlv 0xa0 ${_onrp_hw} " _onrp_at)
    if(_onrp_at EQUAL -1)
      message(FATAL_ERROR "CONFIG_MCUBOOT_EXTRA_IMGTOOL_ARGS must carry "
              "'--custom-tlv 0xa0 ${_onrp_hw}' (CONFIG_ONRP_NODE_HW_MODEL "
              "${CONFIG_ONRP_NODE_HW_MODEL}), see apps/boards/<board>.conf")
    endif()
  endif()
endmacro()
