# SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
# SPDX-License-Identifier: Apache-2.0
#
# Taking an update file into use, the platform-free part (ztest,
# native_sim; doc/stack/update.org, "On a Zephyr node"): files packed by
# the node's tool with a test key (gen_vector.py), unpacked by NCS
# nrf_compress, crypto by PSA on mbedTLS.
# Run: make -C firmware/stack test

cmake_minimum_required(VERSION 3.20.0)

find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})

project(onrp_update_test)

set(ONRP_STACK ${CMAKE_CURRENT_SOURCE_DIR}/../..)
include(${ONRP_STACK}/src/ota/sources.cmake)
include(${ONRP_STACK}/src/node/sources_zephyr.cmake)

# The vector: an update file packed by firmware/node/tools/ota/onrp_ota.py
# (needs Python's cryptography, as the tool does).
set(VEC_DIR ${CMAKE_CURRENT_BINARY_DIR}/vector)
execute_process(
  COMMAND ${PYTHON_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/gen_vector.py ${VEC_DIR}
  RESULT_VARIABLE vec_result OUTPUT_QUIET)
if(NOT vec_result EQUAL 0)
  message(FATAL_ERROR "gen_vector.py failed (${vec_result})")
endif()
foreach(f file bad junk image)
  generate_inc_file_for_target(app ${VEC_DIR}/${f}.bin ${VEC_DIR}/${f}.inc)
endforeach()

file(GLOB test_sources CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/src/*.c)
target_sources(app PRIVATE ${ONRP_OTA_FMT_SOURCES} ${ONRP_NODE_UNPACK_SOURCES} ${test_sources})
target_include_directories(app PRIVATE
  ${ONRP_STACK}/include
  ${ONRP_STACK}/src/node/zephyr/update
  ${VEC_DIR}
  src
)
