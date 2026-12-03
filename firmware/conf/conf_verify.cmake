# SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
# SPDX-License-Identifier: Apache-2.0
#
# The settings file, after Kconfig (plan 4.10): every value of the
# firmware's part (ONRP_CONF_FRAGMENT, conf.cmake) must be the build's —
# Kconfig only warns when it takes another (a value out of range, a
# setting whose dependencies are off) or skips an unknown one (ESP-IDF).
# Called by the stack's CMake for radio, node and sim, by the host's
# CMakeLists after project().

function(onrp_conf_verify)
  if(NOT DEFINED ONRP_CONF_FRAGMENT)
    message(FATAL_ERROR "OpenNR+: built without the settings file "
      "(include firmware/conf/conf.cmake before find_package(Zephyr)).")
  endif()
  file(STRINGS ${ONRP_CONF_FRAGMENT} _lines REGEX "^CONFIG_ONRP_[A-Z0-9_]+=")
  set(_bad "")
  foreach(_l IN LISTS _lines)
    string(REGEX MATCH "^(CONFIG_ONRP_[A-Z0-9_]+)=(.*)$" _m "${_l}")
    set(_sym "${CMAKE_MATCH_1}")
    set(_want "${CMAKE_MATCH_2}")
    string(REGEX REPLACE "^\"(.*)\"$" "\\1" _want "${_want}")
    if(DEFINED ${_sym})
      set(_got "${${_sym}}")
    else()
      set(_got "n")
    endif()
    string(REGEX REPLACE "^\"(.*)\"$" "\\1" _got "${_got}")
    set(_num "^-?(0x[0-9a-fA-F]+|[0-9]+)$")
    if(_want MATCHES "${_num}" AND _got MATCHES "${_num}")
      math(EXPR _want "${_want}")
      math(EXPR _got "${_got}")
    endif()
    if(NOT "${_want}" STREQUAL "${_got}")
      string(APPEND _bad "\n  ${_sym}: the file says ${_want}, the build has ${_got}")
    endif()
  endforeach()
  if(NOT _bad STREQUAL "")
    message(FATAL_ERROR "OpenNR+: settings of ${ONRP_CONF_FILE} not taken as written "
      "(unknown, out of range or their dependencies off; the gateway host takes a "
      "changed file only with make host-config):${_bad}")
  endif()
endfunction()
