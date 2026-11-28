# SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
# SPDX-License-Identifier: Apache-2.0

cmake_minimum_required(VERSION 3.20.0)

# Shared modules of this monorepo (no west manifest, no submodules).
list(APPEND EXTRA_ZEPHYR_MODULES
  ${CMAKE_CURRENT_SOURCE_DIR}/../../stack
  ${CMAKE_CURRENT_SOURCE_DIR}/../../tybus
)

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
target_sources(app PRIVATE ${app_sources})

target_include_directories(app PRIVATE
  src
  src/app
  src/modules/pingpong
  src/modules/mac
  src/modules/radio
)
