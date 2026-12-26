# SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
# SPDX-License-Identifier: Apache-2.0
#
# One honest pledge joins while strangers send the join server whatever a
# plain link carries: the door and the join server with the host's and the
# radio's times (ztest, native_sim). A suite of its own: it does some
# thousand P-256 operations. Run: make -C firmware/join test

cmake_minimum_required(VERSION 3.20.0)

list(APPEND EXTRA_ZEPHYR_MODULES ${CMAKE_CURRENT_SOURCE_DIR}/../..)
find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})

project(onrp_join_stranger_test)

target_sources(app PRIVATE src/test_stranger.c ../flow/src/harness.c)
target_include_directories(app PRIVATE ../flow/src ../common)
