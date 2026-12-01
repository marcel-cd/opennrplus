# SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
# SPDX-License-Identifier: Apache-2.0
#
# OpenNR+ join security: EDHOC, OSCORE and the crypto port they use
# (doc/architecture.md K1). Plain C on the PSA crypto API: the node on
# TF-M, the gateway host on ESP-IDF's mbedTLS 4.

if(CONFIG_ONRP_JOIN)
  zephyr_include_directories(include)
  zephyr_library()
  include(${CMAKE_CURRENT_LIST_DIR}/src/sources.cmake)
  zephyr_library_sources(${ONRP_JOIN_SOURCES} ${ONRP_JOIN_PSA_SOURCES})
  # psa/crypto.h: from mbedTLS, and on TF-M builds the non-secure API.
  zephyr_library_link_libraries(mbedTLS)
  if(CONFIG_BUILD_WITH_TFM)
    zephyr_library_include_directories(
      $<TARGET_PROPERTY:tfm,TFM_BINARY_DIR>/api_ns/interface/include)
  endif()
endif()
