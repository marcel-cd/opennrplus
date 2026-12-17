# SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
# SPDX-License-Identifier: Apache-2.0

if(CONFIG_ONRP_STACK)
  # The settings file (firmware/conf/conf.cmake): no firmware
  # without one, and every value it names in the build as written.
  if("${CONFIG_ONRP_CONF_NAME}" STREQUAL "")
    message(FATAL_ERROR "OpenNR+: no settings file. Build with CONF=<name> "
      "(firmware/conf/<name>.conf; make ... CONF=dev, or CONF in .makelocal).")
  endif()
  include(${CMAKE_CURRENT_LIST_DIR}/../conf/conf_verify.cmake)
  onrp_conf_verify()

  zephyr_include_directories(include)
  zephyr_library()
  # Assertions only: the settings file's values (src/conf/conf_check.c).
  zephyr_library_sources(${CMAKE_CURRENT_LIST_DIR}/src/conf/conf_check.c)

  # PHY port helpers (plain C) and the nrf91 backend (src/phy/sources.cmake).
  include(${CMAKE_CURRENT_LIST_DIR}/src/phy/sources.cmake)
  zephyr_library_sources(${ONRP_PHY_PORT_SOURCES})
  zephyr_library_sources_ifdef(CONFIG_ONRP_PHY_NRF91 ${ONRP_PHY_NRF91_SOURCES})

  # MAC PDU codec, configuration, core (plain C), MAC security mode 1
  # and the core's Zephyr shell (src/mac/sources.cmake).
  include(${CMAKE_CURRENT_LIST_DIR}/src/mac/sources.cmake)
  zephyr_library_sources(${ONRP_MAC_PDU_SOURCES} ${ONRP_MAC_CORE_SOURCES})
  zephyr_library_sources_ifdef(CONFIG_ONRP_MAC_SEC ${ONRP_MAC_SEC_SOURCES})
  if(CONFIG_ONRP_MAC_SEC_AES_OBERON)
    include(${CMAKE_CURRENT_LIST_DIR}/src/mac/sec/oberon.cmake)
    zephyr_library_sources(${ONRP_MAC_SEC_OBERON_SOURCES})
    onrp_link_oberon(${ZEPHYR_CURRENT_LIBRARY})
  endif()
  zephyr_library_sources_ifdef(CONFIG_ONRP_MAC_ZEPHYR ${ONRP_MAC_ZEPHYR_SOURCES})

  # The MAC configuration as protobuf (rule C2): the stack
  # generates proto/mac-config_001.proto once; apps whose protos import it
  # find mac-config_001.pb.h on the include path.
  if(CONFIG_ONRP_MAC_CONFIG_PB)
    list(APPEND CMAKE_MODULE_PATH ${ZEPHYR_BASE}/modules/nanopb)
    include(nanopb)
    set(NANOPB_IMPORT_DIRS ${CMAKE_CURRENT_LIST_DIR}/../../proto)
    zephyr_nanopb_sources(${ZEPHYR_CURRENT_LIBRARY}
      ${CMAKE_CURRENT_LIST_DIR}/../../proto/mac-config_001.proto)
    zephyr_include_directories(${CMAKE_CURRENT_BINARY_DIR})
    zephyr_library_sources(${CMAKE_CURRENT_LIST_DIR}/src/mac/config/cfg_pb.c)
  endif()

  # DLC / CVG codecs and the data service on the MAC (plain C,
  # src/net/sources.cmake, doc/stack/dlc.org).
  include(${CMAKE_CURRENT_LIST_DIR}/src/net/sources.cmake)
  zephyr_library_sources(${ONRP_DLC_CVG_SOURCES} ${ONRP_NET_SOURCES} ${ONRP_NET_MAC_SOURCES})

  # CDD and the software update (plain C; TS 103 636-5 Annex C, TS 103
  # 874-4; doc/stack/cdd.org, doc/stack/update.org).
  include(${CMAKE_CURRENT_LIST_DIR}/src/cdd/sources.cmake)
  include(${CMAKE_CURRENT_LIST_DIR}/src/ota/sources.cmake)
  zephyr_library_sources(${ONRP_CDD_SOURCES} ${ONRP_OTA_FMT_SOURCES} ${ONRP_OTA_SOURCES})

  # The node over them (plain C, src/node/sources.cmake,
  # doc/stack/node.org).
  include(${CMAKE_CURRENT_LIST_DIR}/src/node/sources.cmake)
  zephyr_library_sources(${ONRP_NODE_SOURCES})
  # ... and on Zephyr: the radio, its thread, the store.
  include(${CMAKE_CURRENT_LIST_DIR}/src/node/sources_zephyr.cmake)
  zephyr_library_sources_ifdef(CONFIG_ONRP_NODE ${ONRP_NODE_ZEPHYR_SOURCES})
  zephyr_library_sources_ifdef(CONFIG_ONRP_NODE_JOIN ${ONRP_NODE_JOIN_SOURCES})
  # OpenNR+'s own messages (CONFIG_ONRP_MESH_PB): generated once, here;
  # their headers are on the include path (as mac-config_001.pb.h).
  if(CONFIG_ONRP_MESH_PB)
    list(APPEND CMAKE_MODULE_PATH ${ZEPHYR_BASE}/modules/nanopb)
    include(nanopb)
    set(NANOPB_IMPORT_DIRS ${CMAKE_CURRENT_LIST_DIR}/../../proto)
    zephyr_nanopb_sources(${ZEPHYR_CURRENT_LIBRARY}
      ${CMAKE_CURRENT_LIST_DIR}/../../proto/mesh-messages_001.proto
      ${CMAKE_CURRENT_LIST_DIR}/../../proto/diagnostics_001.proto)
    zephyr_include_directories(${CMAKE_CURRENT_BINARY_DIR})
  endif()
  # The node's own messages to the backend. The source the app was built
  # from (the node's info, the diagnostics): git describe in the app's
  # folder at configure time; a new commit configures anew.
  if(CONFIG_ONRP_NODE_DIAG)
    execute_process(COMMAND git describe --always --dirty --abbrev=7
                    WORKING_DIRECTORY ${APPLICATION_SOURCE_DIR}
                    OUTPUT_VARIABLE ONRP_NODE_BUILD
                    OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
    execute_process(COMMAND git rev-parse --path-format=absolute --git-path logs/HEAD
                    WORKING_DIRECTORY ${APPLICATION_SOURCE_DIR}
                    OUTPUT_VARIABLE _onrp_git_head
                    OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
    if(EXISTS "${_onrp_git_head}")
      set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_onrp_git_head}")
    endif()
    zephyr_library_sources(${ONRP_NODE_DIAG_SOURCES})
    if(NOT "${ONRP_NODE_BUILD}" STREQUAL "")
      set_source_files_properties(${ONRP_NODE_DIAG_SOURCES} PROPERTIES
        COMPILE_DEFINITIONS "ONRP_NODE_BUILD=\"${ONRP_NODE_BUILD}\"")
    endif()
  endif()
  # The radio's test tools on a node (ping-pong, `radio`).
  if(CONFIG_ONRP_BENCH_RADIO)
    include(${CMAKE_CURRENT_LIST_DIR}/src/bench/sources.cmake)
    zephyr_library_sources(${ONRP_BENCH_SOURCES})
  endif()
  if(CONFIG_ONRP_NODE_SHELL)
    zephyr_library_sources(${ONRP_NODE_SHELL_SOURCES})
    zephyr_library_sources_ifdef(CONFIG_ONRP_NODE_JOIN ${ONRP_NODE_JOIN_SHELL_SOURCES})
  endif()
  # The update taken into use on a member (rule O1): AES-GCM and SHA-256
  # by nrf_oberon in the application (TF-M's minimal profile has no AEAD).
  if(CONFIG_ONRP_NODE_UPDATE)
    zephyr_library_sources(${ONRP_NODE_UPDATE_SOURCES})
    zephyr_library_sources_ifdef(CONFIG_SHELL ${ONRP_NODE_UPDATE_SHELL_SOURCES})
    if(NOT COMMAND onrp_link_oberon)
      include(${CMAKE_CURRENT_LIST_DIR}/src/mac/sec/oberon.cmake)
    endif()
    onrp_link_oberon(${ZEPHYR_CURRENT_LIBRARY})
  endif()
endif()
