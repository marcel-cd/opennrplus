# SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
# SPDX-License-Identifier: Apache-2.0
#
# The settings file (doc/stack/settings.org): firmware/conf/
# <name>.conf, or a file of one's own by its path (an app's in its
# repository: conf/<name>.conf), ONE file with every setting of a network — the network's,
# the gateway's (radio, host), the nodes' and their apps'. include() this
# in a firmware's CMakeLists before find_package(Zephyr) (or ESP-IDF's
# project.cmake), with ONRP_CONF_PART set to radio, node, host or sim.
#
# It picks the file — ONRP_CONF (-DONRP_CONF=<name> or <path>, the
# environment, else the one of the first configure; a path has a "/" or
# ends in .conf, conf.mk makes it absolute) — stops without one, and hands
# the firmware its part, by the settings' names, as a Kconfig fragment
# in ONRP_CONF_FRAGMENT; a Zephyr build gets it in EXTRA_CONF_FILE here,
# the host adds it to SDKCONFIG_DEFAULTS. conf_verify.cmake checks after
# Kconfig that every value ended up in the build as written.
#
# The parts: the stack's settings (CONFIG_ONRP_CONF_NAME, _NET_, _PHY_,
# _MAC_) go to radio, node and sim, those of its Kconfig.conf to the host
# too; the starting values of the changeable settings (CONFIG_ONRP_CFG_*)
# to node, sim and host, not to the gateway radio — its host holds them
# and sends it the whole configuration (rule C2, doc/gateway/
# host-link.org `!C`); CONFIG_ONRP_RADIO_* to the radio;
# CONFIG_ONRP_NODE_* to the node; CONFIG_ONRP_APP_* (Kconfig.apps) to the
# node and the host; every other CONFIG_ONRP_* to the host.
# Nothing but CONFIG_ONRP_* settings and comments.

set(ONRP_CONF_DIR ${CMAKE_CURRENT_LIST_DIR})
set(_doc "OpenNR+ settings file: firmware/conf/<name>.conf, or a path")
if(NOT "$ENV{ONRP_CONF}" STREQUAL "")
  set(ONRP_CONF "$ENV{ONRP_CONF}" CACHE STRING "${_doc}" FORCE)
endif()
set(ONRP_CONF "${ONRP_CONF}" CACHE STRING "${_doc}")
if("${ONRP_CONF}" STREQUAL "")
  message(FATAL_ERROR "OpenNR+: no settings file. Build with CONF=<name> "
    "(firmware/conf/<name>.conf: make ... CONF=dev, or CONF := dev in .makelocal) "
    "or CONF=<path>.")
endif()
if(ONRP_CONF MATCHES "/|\\.conf$")
  get_filename_component(ONRP_CONF_FILE "${ONRP_CONF}" ABSOLUTE)
  get_filename_component(_conf_name "${ONRP_CONF_FILE}" NAME_WLE)
else()
  set(ONRP_CONF_FILE ${ONRP_CONF_DIR}/${ONRP_CONF}.conf)
  set(_conf_name "${ONRP_CONF}")
endif()
if(NOT EXISTS ${ONRP_CONF_FILE})
  message(FATAL_ERROR "OpenNR+: settings file ${ONRP_CONF_FILE} not found.")
endif()
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${ONRP_CONF_FILE})

set(_stack "^CONFIG_ONRP_(CONF_NAME=|NET_|CFG_|PHY_|MAC_)")
# The radio: the stack's settings without the changeable ones' starting
# values (C2: the host's).
set(_stack_fixed "^CONFIG_ONRP_(CONF_NAME=|NET_|PHY_|MAC_)")
# The host sources the stack's settings (Kconfig.conf) and the apps'
# (Kconfig.apps), not the rest.
set(_stack_conf "^CONFIG_ONRP_(CONF_NAME=|NET_|CFG_|PHY_RX_MAX_LEN=|APP_)")
set(_others "^CONFIG_ONRP_(RADIO|NODE|APP)_")
if(ONRP_CONF_PART STREQUAL "radio")
  set(_mine "${_stack_fixed}|^CONFIG_ONRP_RADIO_")
elseif(ONRP_CONF_PART STREQUAL "node")
  set(_mine "${_stack}|^CONFIG_ONRP_(NODE|APP)_")
elseif(ONRP_CONF_PART STREQUAL "sim")
  set(_mine "${_stack}")
elseif(ONRP_CONF_PART STREQUAL "host")
  set(_mine "${_stack_conf}")
else()
  message(FATAL_ERROR "OpenNR+: ONRP_CONF_PART must be radio, node, host or sim")
endif()

file(STRINGS ${ONRP_CONF_FILE} _lines ENCODING UTF-8)
set(_out "# Generated from ${ONRP_CONF_FILE}, part ${ONRP_CONF_PART}: edit that file.\n")
set(_name "")
foreach(_l IN LISTS _lines)
  string(STRIP "${_l}" _l)
  if(_l STREQUAL "" OR _l MATCHES "^#")
    continue()
  endif()
  if(NOT _l MATCHES "^CONFIG_ONRP_[A-Z0-9_]+=")
    message(FATAL_ERROR "OpenNR+: ${ONRP_CONF_FILE}: only CONFIG_ONRP_* settings, not: ${_l}")
  endif()
  if(_l MATCHES "^CONFIG_ONRP_CONF_NAME=\"(.*)\"$")
    set(_name "${CMAKE_MATCH_1}")
  endif()
  if(ONRP_CONF_PART STREQUAL "host")
    # The host: the stack's settings, and what is neither the stack's nor
    # the radio's nor a node's.
    if(_l MATCHES "${_mine}" OR NOT (_l MATCHES "${_stack}" OR _l MATCHES "${_others}"))
      string(APPEND _out "${_l}\n")
    endif()
  elseif(_l MATCHES "${_mine}")
    string(APPEND _out "${_l}\n")
  endif()
endforeach()
if(NOT _name STREQUAL "${_conf_name}")
  message(FATAL_ERROR "OpenNR+: ${ONRP_CONF_FILE} must name itself: "
    "CONFIG_ONRP_CONF_NAME=\"${_conf_name}\"")
endif()

set(ONRP_CONF_FRAGMENT ${CMAKE_BINARY_DIR}/onrp_conf_${ONRP_CONF_PART}.conf)
file(CONFIGURE OUTPUT ${ONRP_CONF_FRAGMENT} CONTENT "${_out}" @ONLY)
if(NOT ONRP_CONF_PART STREQUAL "host")
  list(APPEND EXTRA_CONF_FILE ${ONRP_CONF_FRAGMENT})
endif()
message(STATUS "OpenNR+ settings: ${ONRP_CONF_FILE} (${ONRP_CONF_PART})")
