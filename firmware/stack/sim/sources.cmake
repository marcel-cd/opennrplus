# SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
# SPDX-License-Identifier: Apache-2.0
#
# Simulator sources (plain C), shared by the tests (../tests/sim) and the
# plain-C check (../Makefile). Needs the PHY port helpers and the MAC
# (src/phy/sources.cmake, src/mac/sources.cmake).

set(ONRP_SIM_INCLUDE ${CMAKE_CURRENT_LIST_DIR}/include)

set(ONRP_SIM_SOURCES
  ${CMAKE_CURRENT_LIST_DIR}/src/sim_queue.c
  ${CMAKE_CURRENT_LIST_DIR}/src/sim_world.c
  ${CMAKE_CURRENT_LIST_DIR}/src/sim_clock.c
  ${CMAKE_CURRENT_LIST_DIR}/src/sim_channel.c
  ${CMAKE_CURRENT_LIST_DIR}/src/sim_interf.c
  ${CMAKE_CURRENT_LIST_DIR}/src/sim_medium.c
  ${CMAKE_CURRENT_LIST_DIR}/src/sim_radio.c
  ${CMAKE_CURRENT_LIST_DIR}/src/sim_req.c
  ${CMAKE_CURRENT_LIST_DIR}/src/sim_ops.c
  ${CMAKE_CURRENT_LIST_DIR}/src/sim_rx.c
  ${CMAKE_CURRENT_LIST_DIR}/src/sim_harq.c
  ${CMAKE_CURRENT_LIST_DIR}/src/sim_rssi.c
  ${CMAKE_CURRENT_LIST_DIR}/src/sim_env.c
  ${CMAKE_CURRENT_LIST_DIR}/src/sim_node_env.c
  ${CMAKE_CURRENT_LIST_DIR}/src/sim_store.c
  ${CMAKE_CURRENT_LIST_DIR}/src/sim_stall.c
)
