# SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
# SPDX-License-Identifier: Apache-2.0

if(CONFIG_ONRP_STACK)
  zephyr_include_directories(include)
  zephyr_library()
  zephyr_library_sources(
    src/phy/plcf.c
    src/phy/tbs.c
    src/phy/timing.c
    src/phy/util.c
    src/phy/nrf91_caps.c
    src/phy/nrf91_core.c
    src/phy/nrf91_ctrl.c
    src/phy/nrf91_evt.c
    src/phy/nrf91_harq.c
    src/phy/nrf91_ops.c
    src/phy/nrf91_power.c
    src/phy/nrf91_rx.c
  )
  # MAC PDU codec and MAC security mode 1 (src/mac/sources.cmake).
  include(${CMAKE_CURRENT_LIST_DIR}/src/mac/sources.cmake)
  zephyr_library_sources(${ONRP_MAC_PDU_SOURCES})
  zephyr_library_sources_ifdef(CONFIG_ONRP_MAC_SEC ${ONRP_MAC_SEC_SOURCES})
endif()
