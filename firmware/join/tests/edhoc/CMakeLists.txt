# SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
# SPDX-License-Identifier: Apache-2.0
#
# EDHOC against RFC 9529 trace 2, by-value joins and failures, external
# authorization data from a second endpoint (ztest, native_sim).
# Run: make -C firmware/join test

cmake_minimum_required(VERSION 3.20.0)

list(APPEND EXTRA_ZEPHYR_MODULES ${CMAKE_CURRENT_SOURCE_DIR}/../..)
find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})

project(onrp_join_edhoc_test)

file(GLOB test_sources CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/src/*.c)
target_sources(app PRIVATE ${test_sources})
# ../../src: the library's own limits (edhoc/edhoc_priv.h), for test_ead.c.
target_include_directories(app PRIVATE src ../common ../../src)
