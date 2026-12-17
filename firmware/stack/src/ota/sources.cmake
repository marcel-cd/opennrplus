# SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
# SPDX-License-Identifier: Apache-2.0
#
# The software update, TS 103 874-4 (onrp/ota.h, onrp/ota_msg.h;
# doc/stack/update.org): the formats and the entity. Plain C, no OS;
# shared by the module (../../CMakeLists.txt), the PC tests and the
# plain-C check (../../Makefile).

# The formats: messages, OTA Control Element, OTA file header, CRC-16.
set(ONRP_OTA_FMT_SOURCES
  ${CMAKE_CURRENT_LIST_DIR}/ota_msg.c
  ${CMAKE_CURRENT_LIST_DIR}/ota_ctl.c
  ${CMAKE_CURRENT_LIST_DIR}/ota_file.c
)
# The entity: control and states, retrieve, distribute, the store.
set(ONRP_OTA_SOURCES
  ${CMAKE_CURRENT_LIST_DIR}/ota.c
  ${CMAKE_CURRENT_LIST_DIR}/ota_pull.c
  ${CMAKE_CURRENT_LIST_DIR}/ota_pull_ctl.c
  ${CMAKE_CURRENT_LIST_DIR}/ota_runs.c
  ${CMAKE_CURRENT_LIST_DIR}/ota_pass.c
  ${CMAKE_CURRENT_LIST_DIR}/ota_serve.c
  ${CMAKE_CURRENT_LIST_DIR}/ota_fill.c
  ${CMAKE_CURRENT_LIST_DIR}/ota_io.c
)
