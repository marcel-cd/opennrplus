# SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
# SPDX-License-Identifier: Apache-2.0
#
# nrf_oberon (nrfxlib, NCS) for CONFIG_ONRP_JOIN_CRYPTO_OBERON: its
# headers and liboberon_<version>.a for the target's core.

if(NOT DEFINED ZEPHYR_NRFXLIB_MODULE_DIR)
  message(FATAL_ERROR "CONFIG_ONRP_JOIN_CRYPTO_OBERON needs the nrfxlib module (NCS)")
endif()
include(${ZEPHYR_NRFXLIB_MODULE_DIR}/common.cmake)

function(onrp_join_link_oberon target)
  set(base ${ZEPHYR_NRFXLIB_MODULE_DIR}/crypto/nrf_oberon)
  nrfxlib_calculate_lib_path(dir BASE_DIR ${base} SOFT_FLOAT_FALLBACK)
  file(GLOB lib ${dir}/liboberon_[0-9]*.a)
  list(LENGTH lib n)
  if(NOT n EQUAL 1)
    message(FATAL_ERROR "nrf_oberon: want one liboberon_<version>.a in ${dir}, found '${lib}'")
  endif()
  target_include_directories(${target} PRIVATE ${base}/include)
  target_link_libraries(${target} PRIVATE ${lib})
endfunction()
