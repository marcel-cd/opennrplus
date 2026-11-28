# SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
# SPDX-License-Identifier: Apache-2.0
#
# MAC source lists, shared by the module (../../CMakeLists.txt) and the
# PC tests (../../tests/mac), so both build the same files.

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

# MAC security mode 1; needs a PSA Crypto provider (CONFIG_ONRP_MAC_SEC).
set(ONRP_MAC_SEC_SOURCES
  ${CMAKE_CURRENT_LIST_DIR}/sec/sec.c
  ${CMAKE_CURRENT_LIST_DIR}/sec/sec_ctr.c
  ${CMAKE_CURRENT_LIST_DIR}/sec/crypto_psa.c
)
