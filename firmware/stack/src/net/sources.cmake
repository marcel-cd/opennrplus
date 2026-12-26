# SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
# SPDX-License-Identifier: Apache-2.0
#
# DLC / CVG source lists (doc/stack/dlc.org), shared by the module
# (../../CMakeLists.txt), the PC tests (../../tests/net, ../../tests/sim)
# and the plain-C check (../../Makefile). Plain C, no OS.

# The codecs: DLC header and routing header (TS 103 636-5 5.3), CVG IEs (6.3).
set(ONRP_DLC_CVG_SOURCES
  ${CMAKE_CURRENT_LIST_DIR}/../dlc/dlc_pdu.c
  ${CMAKE_CURRENT_LIST_DIR}/../dlc/dlc_route.c
  ${CMAKE_CURRENT_LIST_DIR}/../dlc/dlc_ext.c
  ${CMAKE_CURRENT_LIST_DIR}/../cvg/cvg_pdu.c
  ${CMAKE_CURRENT_LIST_DIR}/../cvg/cvg_enc.c
  ${CMAKE_CURRENT_LIST_DIR}/../cvg/cvg_arq.c
)

# The data service on top (onrp/net.h, onrp/id.h); net_mac.c needs the MAC core.
set(ONRP_NET_SOURCES
  ${CMAKE_CURRENT_LIST_DIR}/net.c
  ${CMAKE_CURRENT_LIST_DIR}/net_ep.c
  ${CMAKE_CURRENT_LIST_DIR}/net_flow.c
  ${CMAKE_CURRENT_LIST_DIR}/net_seg.c
  ${CMAKE_CURRENT_LIST_DIR}/net_reasm.c
  ${CMAKE_CURRENT_LIST_DIR}/net_arq.c
  ${CMAKE_CURRENT_LIST_DIR}/net_fmt.c
  ${CMAKE_CURRENT_LIST_DIR}/id.c
)
set(ONRP_NET_MAC_SOURCES
  ${CMAKE_CURRENT_LIST_DIR}/net_mac.c
  ${CMAKE_CURRENT_LIST_DIR}/net_send.c
  ${CMAKE_CURRENT_LIST_DIR}/net_mac_done.c
  ${CMAKE_CURRENT_LIST_DIR}/net_share.c
  ${CMAKE_CURRENT_LIST_DIR}/net_mac_rx.c
  ${CMAKE_CURRENT_LIST_DIR}/net_arq_mac.c
  ${CMAKE_CURRENT_LIST_DIR}/net_fwd.c
  ${CMAKE_CURRENT_LIST_DIR}/net_fwdq.c
  ${CMAKE_CURRENT_LIST_DIR}/net_route.c
  ${CMAKE_CURRENT_LIST_DIR}/net_down.c
  ${CMAKE_CURRENT_LIST_DIR}/net_dl.c
  ${CMAKE_CURRENT_LIST_DIR}/net_relay.c
  ${CMAKE_CURRENT_LIST_DIR}/net_bcast.c
  ${CMAKE_CURRENT_LIST_DIR}/net_cell.c
  ${CMAKE_CURRENT_LIST_DIR}/net_one.c
)
