# SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
# SPDX-License-Identifier: Apache-2.0
#
# The node on Zephyr (plan 4.5n-2, onrp/node_zephyr.h; CONFIG_ONRP_NODE).

set(ONRP_NODE_ZEPHYR_SOURCES
  ${CMAKE_CURRENT_LIST_DIR}/zephyr/node_zephyr.c
  ${CMAKE_CURRENT_LIST_DIR}/zephyr/node_zephyr_store.c
  ${CMAKE_CURRENT_LIST_DIR}/zephyr/node_id.c
)

# Joining (CONFIG_ONRP_NODE_JOIN, onrp/node_join.h): the identity's key
# pair and the join, on the join library (firmware/join).
set(ONRP_NODE_JOIN_SOURCES
  ${CMAKE_CURRENT_LIST_DIR}/zephyr/node_id_key.c
  ${CMAKE_CURRENT_LIST_DIR}/zephyr/join/node_join.c
  ${CMAKE_CURRENT_LIST_DIR}/zephyr/join/node_join_run.c
  ${CMAKE_CURRENT_LIST_DIR}/zephyr/join/node_join_member.c
  ${CMAKE_CURRENT_LIST_DIR}/zephyr/join/node_join_store.c
  ${CMAKE_CURRENT_LIST_DIR}/zephyr/join/node_join_update.c
  ${CMAKE_CURRENT_LIST_DIR}/zephyr/join/node_join_keys.c
)
