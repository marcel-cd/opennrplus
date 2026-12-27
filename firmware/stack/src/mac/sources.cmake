# SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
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
  ${CMAKE_CURRENT_LIST_DIR}/pdu/ie_load.c
  ${CMAKE_CURRENT_LIST_DIR}/pdu/codes.c
)

# Configuration (C2): the settings, their check and their names. Plain C,
# nothing of the PHY or the core (the tests of the codec check them too).
set(ONRP_MAC_CFG_SOURCES
  ${CMAKE_CURRENT_LIST_DIR}/config/cfg_defaults.c
  ${CMAKE_CURRENT_LIST_DIR}/config/cfg_keys.c
  ${CMAKE_CURRENT_LIST_DIR}/config/cfg_airtime.c
  ${CMAKE_CURRENT_LIST_DIR}/config/cfg_airtime_keys.c
  ${CMAKE_CURRENT_LIST_DIR}/config/cfg_airtime_std.c
)

# The MAC core with its configuration: plain C, no OS. The core seals and
# opens association signalling, so it needs ONRP_MAC_SEC_SOURCES too.
set(ONRP_MAC_CORE_SOURCES
  ${ONRP_MAC_CFG_SOURCES}
  ${CMAKE_CURRENT_LIST_DIR}/config/cfg_derive.c
  ${CMAKE_CURRENT_LIST_DIR}/config/cfg_fixed.c
  ${CMAKE_CURRENT_LIST_DIR}/core/core.c
  ${CMAKE_CURRENT_LIST_DIR}/core/status.c
  ${CMAKE_CURRENT_LIST_DIR}/core/chan.c
  ${CMAKE_CURRENT_LIST_DIR}/core/ft.c
  ${CMAKE_CURRENT_LIST_DIR}/core/ft_scan.c
  ${CMAKE_CURRENT_LIST_DIR}/core/ft_scan_listen.c
  ${CMAKE_CURRENT_LIST_DIR}/core/ft_scan_run.c
  ${CMAKE_CURRENT_LIST_DIR}/core/ft_quiet.c
  ${CMAKE_CURRENT_LIST_DIR}/core/ft_beacon.c
  ${CMAKE_CURRENT_LIST_DIR}/core/ft_nbc.c
  ${CMAKE_CURRENT_LIST_DIR}/core/ft_join.c
  ${CMAKE_CURRENT_LIST_DIR}/core/beacon_rx.c
  ${CMAKE_CURRENT_LIST_DIR}/core/pt.c
  ${CMAKE_CURRENT_LIST_DIR}/core/pt_search.c
  ${CMAKE_CURRENT_LIST_DIR}/core/pt_look.c
  ${CMAKE_CURRENT_LIST_DIR}/core/pt_look_eval.c
  ${CMAKE_CURRENT_LIST_DIR}/core/pt_cheaper.c
  ${CMAKE_CURRENT_LIST_DIR}/core/pt_try.c
  ${CMAKE_CURRENT_LIST_DIR}/core/pt_ra_ft.c
  ${CMAKE_CURRENT_LIST_DIR}/core/pt_trust.c
  ${CMAKE_CURRENT_LIST_DIR}/core/mesh_sr.c
  ${CMAKE_CURRENT_LIST_DIR}/core/pt_cb.c
  ${CMAKE_CURRENT_LIST_DIR}/core/pt_select.c
  ${CMAKE_CURRENT_LIST_DIR}/core/pt_grid.c
  ${CMAKE_CURRENT_LIST_DIR}/core/pt_word.c
  ${CMAKE_CURRENT_LIST_DIR}/core/fmap.c
  ${CMAKE_CURRENT_LIST_DIR}/core/alloc.c
  ${CMAKE_CURRENT_LIST_DIR}/core/tb.c
  ${CMAKE_CURRENT_LIST_DIR}/core/updu.c
  ${CMAKE_CURRENT_LIST_DIR}/core/rd_cap.c
  ${CMAKE_CURRENT_LIST_DIR}/core/assoc_api.c
  ${CMAKE_CURRENT_LIST_DIR}/core/keys.c
  ${CMAKE_CURRENT_LIST_DIR}/core/status_assoc.c
  ${CMAKE_CURRENT_LIST_DIR}/core/ft_follow.c
  ${CMAKE_CURRENT_LIST_DIR}/core/ft_plan.c
  ${CMAKE_CURRENT_LIST_DIR}/core/ft_resv.c
  ${CMAKE_CURRENT_LIST_DIR}/core/ft_resv_map.c
  ${CMAKE_CURRENT_LIST_DIR}/core/mesh_cost.c
  ${CMAKE_CURRENT_LIST_DIR}/core/ft_route.c
  ${CMAKE_CURRENT_LIST_DIR}/core/ft_hold.c
  ${CMAKE_CURRENT_LIST_DIR}/core/ft_busy.c
  ${CMAKE_CURRENT_LIST_DIR}/core/ft_claim.c
  ${CMAKE_CURRENT_LIST_DIR}/core/ft_move.c
  ${CMAKE_CURRENT_LIST_DIR}/core/la.c
  ${CMAKE_CURRENT_LIST_DIR}/core/ft_chmove.c
  ${CMAKE_CURRENT_LIST_DIR}/core/pt_chmove.c
  ${CMAKE_CURRENT_LIST_DIR}/core/pt_route.c
  ${CMAKE_CURRENT_LIST_DIR}/core/pt_ask.c
  ${CMAKE_CURRENT_LIST_DIR}/core/pt_lost.c
  ${CMAKE_CURRENT_LIST_DIR}/core/pt_move.c
  ${CMAKE_CURRENT_LIST_DIR}/core/pt_claim.c
  ${CMAKE_CURRENT_LIST_DIR}/core/ft_work.c
  ${CMAKE_CURRENT_LIST_DIR}/core/ft_lms.c
  ${CMAKE_CURRENT_LIST_DIR}/core/ft_utx.c
  ${CMAKE_CURRENT_LIST_DIR}/core/ft_ra.c
  ${CMAKE_CURRENT_LIST_DIR}/core/airtime.c
  ${CMAKE_CURRENT_LIST_DIR}/core/frames.c
  ${CMAKE_CURRENT_LIST_DIR}/core/ft_child.c
  ${CMAKE_CURRENT_LIST_DIR}/core/ft_pledge.c
  ${CMAKE_CURRENT_LIST_DIR}/core/ft_assoc.c
  ${CMAKE_CURRENT_LIST_DIR}/core/ft_assoc_pdu.c
  ${CMAKE_CURRENT_LIST_DIR}/core/ft_alloc.c
  ${CMAKE_CURRENT_LIST_DIR}/core/pt_ra.c
  ${CMAKE_CURRENT_LIST_DIR}/core/pt_noresp.c
  ${CMAKE_CURRENT_LIST_DIR}/core/pt_ra_data.c
  ${CMAKE_CURRENT_LIST_DIR}/core/pt_lis.c
  ${CMAKE_CURRENT_LIST_DIR}/core/pt_ra_plan.c
  ${CMAKE_CURRENT_LIST_DIR}/core/pt_assoc.c
  ${CMAKE_CURRENT_LIST_DIR}/core/pt_resp.c
  ${CMAKE_CURRENT_LIST_DIR}/core/pt_listen.c
  ${CMAKE_CURRENT_LIST_DIR}/core/dpdu.c
  ${CMAKE_CURRENT_LIST_DIR}/core/dpdu_open.c
  ${CMAKE_CURRENT_LIST_DIR}/core/harq_dup.c
  ${CMAKE_CURRENT_LIST_DIR}/core/data_api.c
  ${CMAKE_CURRENT_LIST_DIR}/core/data_wait.c
  ${CMAKE_CURRENT_LIST_DIR}/core/status_data.c
  ${CMAKE_CURRENT_LIST_DIR}/core/status_dl.c
  ${CMAKE_CURRENT_LIST_DIR}/core/ft_resp.c
  ${CMAKE_CURRENT_LIST_DIR}/core/ft_word.c
  ${CMAKE_CURRENT_LIST_DIR}/core/ft_dl.c
  ${CMAKE_CURRENT_LIST_DIR}/core/ft_data.c
  ${CMAKE_CURRENT_LIST_DIR}/core/ft_occ.c
  ${CMAKE_CURRENT_LIST_DIR}/core/pt_data.c
  ${CMAKE_CURRENT_LIST_DIR}/core/pt_harq.c
  ${CMAKE_CURRENT_LIST_DIR}/core/pt_loss.c
  ${CMAKE_CURRENT_LIST_DIR}/core/pt_dl.c
  ${CMAKE_CURRENT_LIST_DIR}/core/pt_t2.c
  ${CMAKE_CURRENT_LIST_DIR}/core/ft_win.c
  ${CMAKE_CURRENT_LIST_DIR}/core/ft_win_pick.c
  ${CMAKE_CURRENT_LIST_DIR}/core/win_status.c
  ${CMAKE_CURRENT_LIST_DIR}/core/ft_xfer.c
  ${CMAKE_CURRENT_LIST_DIR}/core/ft_xfer_api.c
  ${CMAKE_CURRENT_LIST_DIR}/core/ft_xtx.c
  ${CMAKE_CURRENT_LIST_DIR}/core/pt_xfer.c
  ${CMAKE_CURRENT_LIST_DIR}/core/ft_win_tell.c
  ${CMAKE_CURRENT_LIST_DIR}/core/ft_win_tx.c
  ${CMAKE_CURRENT_LIST_DIR}/core/pt_win.c
  ${CMAKE_CURRENT_LIST_DIR}/core/pt_win_rx.c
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

# The core on Zephyr: the node's ports (CONFIG_ONRP_MAC_ZEPHYR).
set(ONRP_MAC_ZEPHYR_SOURCES
  ${CMAKE_CURRENT_LIST_DIR}/zephyr/mac_zephyr_port.c
  ${CMAKE_CURRENT_LIST_DIR}/zephyr/mac_zephyr_env.c
  ${CMAKE_CURRENT_LIST_DIR}/zephyr/mac_zephyr_clock.c
)
