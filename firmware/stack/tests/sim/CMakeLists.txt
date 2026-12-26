# SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
# SPDX-License-Identifier: Apache-2.0
#
# Simulator tests (ztest, native_sim): the sim PHY backend, the channel
# model, the MAC core and the DLC / CVG data service on simulated radios.
# Run: make -C firmware/stack test

cmake_minimum_required(VERSION 3.20.0)

# The simulator tests' settings file: the stack's defaults.
if(NOT DEFINED ONRP_CONF AND "$ENV{ONRP_CONF}" STREQUAL "")
  set(ONRP_CONF test)
endif()
set(ONRP_CONF_PART sim)
include(${CMAKE_CURRENT_SOURCE_DIR}/../../../conf/conf.cmake)

find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})

project(onrp_sim_test)

# The same source lists the module and the plain-C check use. The
# simulator and the MAC core are plain C; only the tests use ztest.
set(ONRP_STACK ${CMAKE_CURRENT_SOURCE_DIR}/../..)
include(${ONRP_STACK}/src/phy/sources.cmake)
include(${ONRP_STACK}/src/mac/sources.cmake)
include(${ONRP_STACK}/src/net/sources.cmake)
include(${ONRP_STACK}/src/cdd/sources.cmake)
include(${ONRP_STACK}/src/ota/sources.cmake)
include(${ONRP_STACK}/src/node/sources.cmake)
include(${ONRP_STACK}/sim/sources.cmake)

file(GLOB test_sources CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/src/*.c)
target_sources(app PRIVATE
  ${ONRP_PHY_PORT_SOURCES}
  ${ONRP_MAC_PDU_SOURCES}
  ${ONRP_MAC_CORE_SOURCES}
  ${ONRP_MAC_SEC_SOURCES}
  ${ONRP_DLC_CVG_SOURCES}
  ${ONRP_NET_SOURCES}
  ${ONRP_NET_MAC_SOURCES}
  ${ONRP_CDD_SOURCES}
  ${ONRP_OTA_FMT_SOURCES}
  ${ONRP_OTA_SOURCES}
  ${ONRP_NODE_SOURCES}
  ${ONRP_SIM_SOURCES}
  ${test_sources}
)
target_include_directories(app PRIVATE ${ONRP_STACK}/include ${ONRP_SIM_INCLUDE} src)
# The MAC takes its frame counts back every 41 s or so instead of every 124
# days (src/mac/core/frames.c): every test here runs across it.
target_compile_definitions(app PRIVATE MAC_FRAMES_MAX=4096UL MAC_FRAMES_KEEP=1100UL)

# The MAC configuration as protobuf: generated here as the
# stack module does it on a device.
list(APPEND CMAKE_MODULE_PATH ${ZEPHYR_BASE}/modules/nanopb)
include(nanopb)
set(NANOPB_IMPORT_DIRS ${ONRP_STACK}/../../proto)
zephyr_nanopb_sources(app ${ONRP_STACK}/../../proto/mac-config_001.proto)
target_sources(app PRIVATE ${ONRP_STACK}/src/mac/config/cfg_pb.c)
