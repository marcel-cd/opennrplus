# SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
# SPDX-License-Identifier: Apache-2.0
#
# The radio's test tools on a node (CONFIG_ONRP_BENCH_RADIO, bench.h): the
# ping-pong tool and the `radio` command, on the shell.

set(ONRP_BENCH_SOURCES
  ${CMAKE_CURRENT_LIST_DIR}/bench.c
  ${CMAKE_CURRENT_LIST_DIR}/pingpong.c
  ${CMAKE_CURRENT_LIST_DIR}/pingpong_anchor.c
  ${CMAKE_CURRENT_LIST_DIR}/pingpong_cfg.c
  ${CMAKE_CURRENT_LIST_DIR}/pingpong_ft.c
  ${CMAKE_CURRENT_LIST_DIR}/pingpong_msg.c
  ${CMAKE_CURRENT_LIST_DIR}/pingpong_ping.c
  ${CMAKE_CURRENT_LIST_DIR}/pingpong_pong.c
  ${CMAKE_CURRENT_LIST_DIR}/pingpong_pt.c
  ${CMAKE_CURRENT_LIST_DIR}/pingpong_run.c
  ${CMAKE_CURRENT_LIST_DIR}/pingpong_stats.c
  ${CMAKE_CURRENT_LIST_DIR}/pingpong_shell.c
  ${CMAKE_CURRENT_LIST_DIR}/pingpong_info_shell.c
  ${CMAKE_CURRENT_LIST_DIR}/pingpong_set_shell.c
  ${CMAKE_CURRENT_LIST_DIR}/radio_gap.c
  ${CMAKE_CURRENT_LIST_DIR}/radio_shell.c
)
