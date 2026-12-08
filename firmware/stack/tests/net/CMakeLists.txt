# SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
# SPDX-License-Identifier: Apache-2.0
#
# DLC / CVG codec and data service unit tests (ztest, native_sim; 4.3a,
# doc/stack/dlc.org); the codecs of CDD and of the update (7.1c). The MAC side (net_mac.c) runs in tests/sim.
# Run: make -C firmware/stack test

cmake_minimum_required(VERSION 3.20.0)

# The simulator tests' settings file (plan 4.10): the stack's defaults.
if(NOT DEFINED ONRP_CONF AND "$ENV{ONRP_CONF}" STREQUAL "")
  set(ONRP_CONF test)
endif()
set(ONRP_CONF_PART sim)
include(${CMAKE_CURRENT_SOURCE_DIR}/../../../conf/conf.cmake)

find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})

project(onrp_net_test)

set(ONRP_STACK ${CMAKE_CURRENT_SOURCE_DIR}/../..)
include(${ONRP_STACK}/src/net/sources.cmake)
include(${ONRP_STACK}/src/cdd/sources.cmake)
include(${ONRP_STACK}/src/ota/sources.cmake)

file(GLOB test_sources CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/src/*.c)
target_sources(app PRIVATE ${ONRP_DLC_CVG_SOURCES} ${ONRP_NET_SOURCES} ${ONRP_CDD_SOURCES}
  ${ONRP_OTA_FMT_SOURCES} ${ONRP_OTA_SOURCES} ${test_sources})
target_include_directories(app PRIVATE
  ${ONRP_STACK}/include
  ${ONRP_STACK}/src/net  # net_priv.h: the flows are tested on their own too
  src
)
