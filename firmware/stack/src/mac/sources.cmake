# SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
# SPDX-License-Identifier: Apache-2.0
#
# MAC source lists, shared by the module (../../CMakeLists.txt), the PC
# tests (../../tests/mac, ../../tests/sim) and the plain-C check
# (../../Makefile), so all of them build the same files.

set(ONRP_MAC_PDU_SOURCES
  ${CMAKE_CURRENT_LIST_DIR}/pdu/hdr.c
  ${CMAKE_CURRENT_LIST_DIR}/pdu/mux.c
  ${CMAKE_CURRENT_LIST_DIR}/pdu/pdu.c
  ${CMAKE_CURRENT_LIST_DIR}/pdu/msg_beacon.c
  ${CMAKE_CURRENT_LIST_DIR}/pdu/msg_assoc.c
  ${CMAKE_CURRENT_LIST_DIR}/pdu/sec_info.c
  ${CMAKE_CURRENT_LIST_DIR}/pdu/ie_resource.c
  ${CMAKE_CURRENT_LIST_DIR}/pdu/ie_capability.c
  ${CMAKE_CURRENT_LIST_DIR}/pdu/ie_control.c
  ${CMAKE_CURRENT_LIST_DIR}/pdu/codes.c
)

# Configuration (C2) and the MAC core: plain C, no OS.
set(ONRP_MAC_CORE_SOURCES
  ${CMAKE_CURRENT_LIST_DIR}/config/cfg_defaults.c
  ${CMAKE_CURRENT_LIST_DIR}/config/cfg_derive.c
  ${CMAKE_CURRENT_LIST_DIR}/config/cfg_keys.c
  ${CMAKE_CURRENT_LIST_DIR}/core/core.c
  ${CMAKE_CURRENT_LIST_DIR}/core/status.c
  ${CMAKE_CURRENT_LIST_DIR}/core/chan.c
  ${CMAKE_CURRENT_LIST_DIR}/core/ft.c
  ${CMAKE_CURRENT_LIST_DIR}/core/ft_scan.c
  ${CMAKE_CURRENT_LIST_DIR}/core/ft_beacon.c
  ${CMAKE_CURRENT_LIST_DIR}/core/beacon_rx.c
  ${CMAKE_CURRENT_LIST_DIR}/core/pt.c
  ${CMAKE_CURRENT_LIST_DIR}/core/pt_select.c
  ${CMAKE_CURRENT_LIST_DIR}/core/pt_grid.c
)

# MAC security mode 1 (CONFIG_ONRP_MAC_SEC): plain C, with the portable
# AES backend (aes_soft.c, always built: the default and the reference).
set(ONRP_MAC_SEC_SOURCES
  ${CMAKE_CURRENT_LIST_DIR}/sec/sec.c
  ${CMAKE_CURRENT_LIST_DIR}/sec/sec_ctr.c
  ${CMAKE_CURRENT_LIST_DIR}/sec/crypto.c
  ${CMAKE_CURRENT_LIST_DIR}/sec/aes_soft.c
)
# The nrf_oberon AES backend (CONFIG_ONRP_MAC_SEC_AES_OBERON, sec/oberon.cmake).
set(ONRP_MAC_SEC_OBERON_SOURCES
  ${CMAKE_CURRENT_LIST_DIR}/sec/aes_oberon.c
)

# The core's Zephyr shell (CONFIG_ONRP_MAC_ZEPHYR).
set(ONRP_MAC_ZEPHYR_SOURCES
  ${CMAKE_CURRENT_LIST_DIR}/zephyr/mac_zephyr.c
  ${CMAKE_CURRENT_LIST_DIR}/zephyr/mac_zephyr_env.c
  ${CMAKE_CURRENT_LIST_DIR}/zephyr/mac_zephyr_clock.c
)
