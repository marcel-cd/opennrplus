# SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
# SPDX-License-Identifier: Apache-2.0

cmake_minimum_required(VERSION 3.20.0)

# Built as every node app is (../app.cmake): the stack's modules, the
# settings file, ../node.conf and the board's part.
# OpenNR+: where make says (ONRP_ROOT), else the folder above this one's.
if(DEFINED ENV{ONRP_ROOT})
  include($ENV{ONRP_ROOT}/apps/app.cmake)
else()
  include(${CMAKE_CURRENT_SOURCE_DIR}/../app.cmake)
endif()

find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})

project(sensor)
onrp_node_app()

# Every .c under src/: the same files `make sim` builds for the simulator.
file(GLOB_RECURSE app_sources CONFIGURE_DEPENDS src/*.c)
target_sources(app PRIVATE ${app_sources})
