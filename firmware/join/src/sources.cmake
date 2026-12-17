# SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
# SPDX-License-Identifier: Apache-2.0
#
# The library's sources, for the module and the test apps.
# ONRP_JOIN_SOURCES: plain C, no platform header (make plain-check).
# ONRP_JOIN_PSA_SOURCES / ONRP_JOIN_OBERON_SOURCES: the crypto backend,
# one of the two (crypto.h).

set(ONRP_JOIN_DIR ${CMAKE_CURRENT_LIST_DIR})
# CONFIGURE_DEPENDS is refused in CMake's script mode (ESP-IDF's first pass).
if(CMAKE_SCRIPT_MODE_FILE)
  set(_onrp_join_dep "")
else()
  set(_onrp_join_dep CONFIGURE_DEPENDS)
endif()
file(GLOB ONRP_JOIN_SOURCES ${_onrp_join_dep}
  ${ONRP_JOIN_DIR}/cbor/*.c
  ${ONRP_JOIN_DIR}/coap/*.c
  ${ONRP_JOIN_DIR}/edhoc/*.c
  ${ONRP_JOIN_DIR}/oscore/*.c
  ${ONRP_JOIN_DIR}/cojp/*.c
  ${ONRP_JOIN_DIR}/jrc/*.c
  ${ONRP_JOIN_DIR}/pledge/*.c
  ${ONRP_JOIN_DIR}/member/*.c
  ${ONRP_JOIN_DIR}/crypto/hkdf.c
  ${ONRP_JOIN_DIR}/crypto/p256.c
)
set(ONRP_JOIN_PSA_SOURCES ${ONRP_JOIN_DIR}/crypto/crypto_psa.c)
set(ONRP_JOIN_OBERON_SOURCES ${ONRP_JOIN_DIR}/crypto/crypto_oberon.c)
