# SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
# SPDX-License-Identifier: Apache-2.0
#
# MAC PDU codec + MAC security mode 1 unit tests (ztest, native_sim).
# Run: make -C firmware/stack test

cmake_minimum_required(VERSION 3.20.0)

find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})

project(onrp_mac_test)

# The sources under test, from the same list the module builds. The
# module itself (CONFIG_ONRP_STACK) needs the nRF modem library, so the
# MAC files are compiled in directly.
set(ONRP_STACK ${CMAKE_CURRENT_SOURCE_DIR}/../..)
include(${ONRP_STACK}/src/mac/sources.cmake)

file(GLOB test_sources CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/src/*.c)
target_sources(app PRIVATE ${ONRP_MAC_PDU_SOURCES} ${ONRP_MAC_SEC_SOURCES} ${test_sources})
target_include_directories(app PRIVATE
  ${ONRP_STACK}/include
  ${ONRP_STACK}/src/mac/sec  # crypto.h: the backend is tested on its own too
  src
)
