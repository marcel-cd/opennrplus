# SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
# SPDX-License-Identifier: Apache-2.0
#
# OpenNR+ join security: EDHOC, OSCORE and the crypto port they use
# (doc/architecture.org K1, doc/join/library.org). Plain C; the crypto
# backend is PSA (gateway host, PC tests) or nrf_oberon (the node).

# The gateway host (ESP-IDF): a component named after this folder, the
# PSA backend on ESP-IDF's mbedTLS (host/CMakeLists.txt adds the folder).
if(ESP_PLATFORM)
  include(${CMAKE_CURRENT_LIST_DIR}/src/sources.cmake)
  idf_component_register(
    SRCS ${ONRP_JOIN_SOURCES} ${ONRP_JOIN_PSA_SOURCES}
    INCLUDE_DIRS include
    PRIV_REQUIRES mbedtls)
  return()
endif()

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
