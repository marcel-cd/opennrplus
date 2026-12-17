# SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
# SPDX-License-Identifier: Apache-2.0
#
# PHY source lists, shared by the module (../../CMakeLists.txt), the
# simulator tests (../../tests/sim) and the plain-C check (../../Makefile).

# The port's helpers: plain C, no radio access, no Zephyr.
set(ONRP_PHY_PORT_SOURCES
  ${CMAKE_CURRENT_LIST_DIR}/mux.c
  ${CMAKE_CURRENT_LIST_DIR}/mux_ctrl.c
  ${CMAKE_CURRENT_LIST_DIR}/plcf.c
  ${CMAKE_CURRENT_LIST_DIR}/tbs.c
  ${CMAKE_CURRENT_LIST_DIR}/timing.c
  ${CMAKE_CURRENT_LIST_DIR}/tx_plcf.c
  ${CMAKE_CURRENT_LIST_DIR}/util.c
)

# The nrf91 backend (CONFIG_ONRP_PHY_NRF91): Zephyr + nrf_modem_dect_phy.
set(ONRP_PHY_NRF91_SOURCES
  ${CMAKE_CURRENT_LIST_DIR}/nrf91/nrf91_instance.c
  ${CMAKE_CURRENT_LIST_DIR}/nrf91/nrf91_caps.c
  ${CMAKE_CURRENT_LIST_DIR}/nrf91/nrf91_core.c
  ${CMAKE_CURRENT_LIST_DIR}/nrf91/nrf91_ctrl.c
  ${CMAKE_CURRENT_LIST_DIR}/nrf91/nrf91_evt.c
  ${CMAKE_CURRENT_LIST_DIR}/nrf91/nrf91_harq.c
  ${CMAKE_CURRENT_LIST_DIR}/nrf91/nrf91_ops.c
  ${CMAKE_CURRENT_LIST_DIR}/nrf91/nrf91_power.c
  ${CMAKE_CURRENT_LIST_DIR}/nrf91/nrf91_result.c
  ${CMAKE_CURRENT_LIST_DIR}/nrf91/nrf91_rx.c
)
