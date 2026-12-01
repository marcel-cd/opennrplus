# SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
# SPDX-License-Identifier: Apache-2.0
#
# OpenNR+ join security: EDHOC, OSCORE and the crypto port they use
# (doc/architecture.md K1, doc/join/library.md). Plain C; the crypto
# backend is PSA (gateway host, PC tests) or nrf_oberon (the node).

if(CONFIG_ONRP_JOIN)
  zephyr_include_directories(include)
  zephyr_library()
  include(${CMAKE_CURRENT_LIST_DIR}/src/sources.cmake)
  zephyr_library_sources(${ONRP_JOIN_SOURCES})

  if(CONFIG_ONRP_JOIN_CRYPTO_OBERON)
    zephyr_library_sources(${ONRP_JOIN_OBERON_SOURCES})
    include(${CMAKE_CURRENT_LIST_DIR}/src/crypto/oberon.cmake)
    onrp_join_link_oberon(${ZEPHYR_CURRENT_LIBRARY})
  else()
    zephyr_library_sources(${ONRP_JOIN_PSA_SOURCES})
  endif()

  # psa/crypto.h (both backends: Oberon takes its random numbers from
  # PSA): from mbedTLS / nrf_security, on TF-M builds the non-secure API.
  if(TARGET mbedTLS)
    zephyr_library_link_libraries(mbedTLS)
  endif()
  if(CONFIG_BUILD_WITH_TFM)
    zephyr_library_include_directories(
      $<TARGET_PROPERTY:tfm,TFM_BINARY_DIR>/api_ns/interface/include)
  endif()
endif()
