# SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
# SPDX-License-Identifier: Apache-2.0
#
# CDD, Configuration Data Distribution (TS 103 636-5 Annex C; onrp/cdd.h,
# doc/stack/cdd.org): the CDC and its PDUs, the entity. Plain C, no OS;
# shared by the module (../../CMakeLists.txt), the PC tests and the
# plain-C check (../../Makefile).

set(ONRP_CDD_SOURCES
  ${CMAKE_CURRENT_LIST_DIR}/cdd_pdu.c
  ${CMAKE_CURRENT_LIST_DIR}/cdd.c
)
