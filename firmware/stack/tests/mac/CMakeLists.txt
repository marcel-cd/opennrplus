# SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
# SPDX-License-Identifier: Apache-2.0
#
# MAC PDU codec, MAC security mode 1 and the check of the settings: unit
# tests (ztest, native_sim).
# Run: make -C firmware/stack test

cmake_minimum_required(VERSION 3.20.0)

# The simulator tests' settings file: the stack's defaults.
if(NOT DEFINED ONRP_CONF AND "$ENV{ONRP_CONF}" STREQUAL "")
  set(ONRP_CONF test)
endif()
set(ONRP_CONF_PART sim)
include(${CMAKE_CURRENT_SOURCE_DIR}/../../../conf/conf.cmake)

find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})

project(onrp_mac_test)

# The sources under test, from the same list the module builds,
# compiled in directly (no stack module, no PHY backend).
set(ONRP_STACK ${CMAKE_CURRENT_SOURCE_DIR}/../..)
include(${ONRP_STACK}/src/mac/sources.cmake)

file(GLOB test_sources CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/src/*.c)
target_sources(app PRIVATE ${ONRP_MAC_PDU_SOURCES} ${ONRP_MAC_SEC_SOURCES}
  ${ONRP_MAC_CFG_SOURCES} ${test_sources})
target_include_directories(app PRIVATE
  ${ONRP_STACK}/include
  ${ONRP_STACK}/src/mac/sec  # crypto.h, aes.h: the backends are tested on their own too
  src
)

# Scenario onrp.mac.oberon: the nrf_oberon AES backend next to the portable one.
if(CONFIG_ONRP_MAC_SEC_AES_OBERON)
  include(${ONRP_STACK}/src/mac/sec/oberon.cmake)
  target_sources(app PRIVATE ${ONRP_MAC_SEC_OBERON_SOURCES})
  onrp_link_oberon(app)
endif()
