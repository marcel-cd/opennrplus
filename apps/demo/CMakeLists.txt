# SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
# SPDX-License-Identifier: Apache-2.0

cmake_minimum_required(VERSION 3.20.0)

# Built as every node app is (../app.cmake): the stack's modules, the
# settings file, ../node.conf and the board's part.
include(${CMAKE_CURRENT_SOURCE_DIR}/../app.cmake)

find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})

project(demo)
onrp_node_app()

# CONFIGURE_DEPENDS: a new .c under src/ is picked up by the next build.
file(GLOB_RECURSE app_sources CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/*.c")
# Shell front-ends (*_shell.c) only with a shell (not in MEAS=floor).
if(NOT CONFIG_SHELL)
  list(FILTER app_sources EXCLUDE REGEX ".*_shell\\.c$")
endif()
# The join button, the reports every member sends and what the backend
# sends it, only with the stack's joining (CONFIG_ONRP_NODE_JOIN;
# join_button.h, report.h, downlink.h have the stubs). What the node is and its
# diagnostics are the stack's (CONFIG_ONRP_NODE_DIAG).
if(NOT CONFIG_ONRP_NODE_JOIN)
  list(FILTER app_sources EXCLUDE REGEX ".*/modules/(join|report|downlink)/.*\\.c$")
endif()
# The demo node's sensors and its RGB LED only with
# CONFIG_ONRP_NODE_SENSOR_APP (sensor_app.h and led.h have the stubs);
# without it, with joining, one plain LED (led_gpio.c).
if(NOT CONFIG_ONRP_NODE_SENSOR_APP)
  list(FILTER app_sources EXCLUDE REGEX ".*/modules/(sensor_app/.*|led/led)\\.c$")
endif()
if(CONFIG_ONRP_NODE_SENSOR_APP OR NOT CONFIG_ONRP_NODE_JOIN)
  list(FILTER app_sources EXCLUDE REGEX ".*/modules/led/led_gpio\\.c$")
endif()
target_sources(app PRIVATE ${app_sources})

# The mesh Envelope (the sensor app's messages) and the
# diagnostics' messages are the stack's (CONFIG_ONRP_MESH_PB): their
# headers are on the include path.

target_include_directories(app PRIVATE
  src
  src/app
  src/modules/join
  src/modules/mac
  src/modules/report
  src/modules/downlink
  src/modules/led
  src/modules/sensor_app
)
