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

# The update taken into use on a member (CONFIG_ONRP_NODE_UPDATE, rule O1;
# doc/stack/update.org, "On a Zephyr node"). Its platform-free part —
# headers, decryption through upd_crypt.h, LZMA2 with the dictionary on the
# slot — is shared with the PC test (tests/update); the node adds the
# store, the slot, the records, the take, the confirmation, the shell, and
# nrf_oberon as the crypto.
set(ONRP_NODE_UNPACK_SOURCES
  ${CMAKE_CURRENT_LIST_DIR}/zephyr/update/upd_unpack.c
  ${CMAKE_CURRENT_LIST_DIR}/zephyr/update/upd_dict.c
)
set(ONRP_NODE_UPDATE_SOURCES
  ${ONRP_NODE_UNPACK_SOURCES}
  ${CMAKE_CURRENT_LIST_DIR}/zephyr/update/upd_crypt_oberon.c
  ${CMAKE_CURRENT_LIST_DIR}/zephyr/update/node_upd.c
  ${CMAKE_CURRENT_LIST_DIR}/zephyr/update/node_upd_store.c
  ${CMAKE_CURRENT_LIST_DIR}/zephyr/update/node_upd_say.c
  ${CMAKE_CURRENT_LIST_DIR}/zephyr/update/node_upd_slot.c
  ${CMAKE_CURRENT_LIST_DIR}/zephyr/update/node_upd_rec.c
  ${CMAKE_CURRENT_LIST_DIR}/zephyr/update/node_upd_take.c
  ${CMAKE_CURRENT_LIST_DIR}/zephyr/update/node_upd_confirm.c
)
set(ONRP_NODE_UPDATE_SHELL_SOURCES
  ${CMAKE_CURRENT_LIST_DIR}/zephyr/update/node_upd_shell.c
)
