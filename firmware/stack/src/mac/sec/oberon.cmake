# SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
# SPDX-License-Identifier: Apache-2.0
#
# nrf_oberon for the AES backend aes_oberon.c (CONFIG_ONRP_MAC_SEC_AES_OBERON),
# used by the module (../../../CMakeLists.txt) and tests/mac. The archive
# for this CPU and float ABI comes from nrfxlib's own path helper. Linked
# directly, not through CONFIG_NRF_OBERON: in a TF-M build that symbol
# also makes nrf_security build its legacy Mbed TLS into the application.

if(NOT DEFINED ZEPHYR_NRFXLIB_MODULE_DIR)
  message(FATAL_ERROR "CONFIG_ONRP_MAC_SEC_AES_OBERON needs the nrfxlib module (NCS)")
endif()
include(${ZEPHYR_NRFXLIB_MODULE_DIR}/common.cmake)

function(onrp_link_oberon target)
  set(base ${ZEPHYR_NRFXLIB_MODULE_DIR}/crypto/nrf_oberon)
  nrfxlib_calculate_lib_path(dir BASE_DIR ${base} SOFT_FLOAT_FALLBACK)
  # liboberon_<version>.a, not the companion liboberon_mbedtls_<version>.a
  file(GLOB lib ${dir}/liboberon_[0-9]*.a)
  list(LENGTH lib n)
  if(NOT n EQUAL 1)
    message(FATAL_ERROR "nrf_oberon: want one liboberon_<version>.a in ${dir}, found '${lib}'")
  endif()
  target_include_directories(${target} PRIVATE ${base}/include)
  target_link_libraries(${target} PRIVATE ${lib})
endfunction()
