# SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
# SPDX-License-Identifier: Apache-2.0
#
# The node on Zephyr (plan 4.5n-2, onrp/node_zephyr.h; CONFIG_ONRP_NODE).

set(ONRP_NODE_ZEPHYR_SOURCES
  ${CMAKE_CURRENT_LIST_DIR}/zephyr/node_zephyr.c
  ${CMAKE_CURRENT_LIST_DIR}/zephyr/node_zephyr_store.c
)
