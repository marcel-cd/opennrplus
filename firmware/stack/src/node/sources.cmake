# SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
# SPDX-License-Identifier: Apache-2.0
#
# The node's core (doc/stack/node.org): plain C over the MAC
# core and the data service; shared by the module (../../CMakeLists.txt),
# the simulator tests (../../tests/sim) and the plain-C check (../../Makefile).

set(ONRP_NODE_SOURCES
  ${CMAKE_CURRENT_LIST_DIR}/node.c
  ${CMAKE_CURRENT_LIST_DIR}/node_ind.c
  ${CMAKE_CURRENT_LIST_DIR}/node_evt.c
  ${CMAKE_CURRENT_LIST_DIR}/node_run.c
  ${CMAKE_CURRENT_LIST_DIR}/node_state.c
  ${CMAKE_CURRENT_LIST_DIR}/node_win.c
  ${CMAKE_CURRENT_LIST_DIR}/node_all.c
  ${CMAKE_CURRENT_LIST_DIR}/node_all_api.c
  ${CMAKE_CURRENT_LIST_DIR}/node_peer.c
  ${CMAKE_CURRENT_LIST_DIR}/node_peer_sink.c
  ${CMAKE_CURRENT_LIST_DIR}/node_peer_far.c
  ${CMAKE_CURRENT_LIST_DIR}/node_svc.c
  ${CMAKE_CURRENT_LIST_DIR}/node_pass.c
  ${CMAKE_CURRENT_LIST_DIR}/node_cfg.c
  ${CMAKE_CURRENT_LIST_DIR}/node_update.c
)
