# ---------------------------------------------------------------------------
# Protobuf code generation (nanopb)
#
# proto/ at the repository root is shared with the node firmware and the
# cloud. Schema generations are versioned (`_001`,
# `_002`, …) and append-only: once a gateway ships in the wild, the
# proto file is only extended with new oneof variants. Breaking
# changes get a new generation file that coexists with the old one
# for the migration window.
#
# Schemas linked into the gateway (see proto/README.org):
#   mesh-messages_<gen>   — mesh Envelope (node → gateway, carried over
#                           the SLIP transport).
#   cloud-enrol_<gen>     — the hello and its answer with the
#                           certificate (HTTP/HTTPS).
#   cloud-uplink_<gen>    — UplinkEnvelope for MQTT publishes
#                           (gateway → cloud). Depends on
#                           google.protobuf.Timestamp; the .proto
#                           is vendored under proto_thirdparty/.
#
# Each schema declares a distinct `package onrp.{mesh,cloud}` so
# the generated C symbols don't collide.
#
# If the schemas are missing, generation is skipped with a warning.
# ---------------------------------------------------------------------------
set(PROTO_SRC_DIR "${CMAKE_CURRENT_LIST_DIR}/../../../../proto")
set(PROTO_WKT_DIR "${CMAKE_CURRENT_LIST_DIR}/proto_thirdparty")
set(PROTO_GEN_DIR "${CMAKE_CURRENT_BINARY_DIR}/proto_gen")

# Schemas generated as plain nanopb (no external imports).
set(PROTO_GENERATIONS
    diagnostics_001
    mac-config_001
    settings_001
    mesh-messages_001
    cloud-enrol_001
    peer_001
)

# Schemas that pull in google.protobuf.Timestamp from proto_thirdparty/.
# Generated with both --proto-paths so the import resolves.
set(PROTO_GENERATIONS_WITH_WKT
    cloud-uplink_001
    cloud-downlink_001
)

# Pre-compute the list of generated source files so idf_component_register
# can pick them up in SRCS. (The actual add_custom_command setup happens
# below — it's not legal in IDF's component_get_requirements script-mode
# pass.)
set(PROTO_GEN_SRCS "")
set(PROTO_GEN_INCS "")
set(_have_proto FALSE)
foreach(gen ${PROTO_GENERATIONS} ${PROTO_GENERATIONS_WITH_WKT})
    if(EXISTS "${PROTO_SRC_DIR}/${gen}.proto")
        list(APPEND PROTO_GEN_SRCS "${PROTO_GEN_DIR}/${gen}.pb.c")
        set(_have_proto TRUE)
    endif()
endforeach()
# Timestamp is co-generated with any WKT-using schema (cloud-uplink_001
# transitively pulls it in via `import "google/protobuf/timestamp.proto"`).
if(_have_proto AND PROTO_GENERATIONS_WITH_WKT)
    list(APPEND PROTO_GEN_SRCS "${PROTO_GEN_DIR}/google/protobuf/timestamp.pb.c")
endif()
if(_have_proto)
    # The include dir must exist at configure time even though the .pb.h
    # files are generated later — IDF validates INCLUDE_DIRS in the
    # script-mode pass.
    file(MAKE_DIRECTORY ${PROTO_GEN_DIR})
    file(MAKE_DIRECTORY ${PROTO_GEN_DIR}/google/protobuf)
    set(PROTO_GEN_INCS "${PROTO_GEN_DIR}")
endif()

# The board's Ethernet driver (modules/net/net_internal.h), by the target:
# the ESP32's EMAC with a LAN87xx (Olimex), a W5500 on SPI (rev A, ESP32-S3).
idf_build_get_property(_target IDF_TARGET)
if(_target STREQUAL "esp32")
    set(ETH_DRIVER_SRCS "modules/net/eth_emac.c")
    set(ETH_DRIVER_REQUIRES espressif__lan87xx)
else()
    set(ETH_DRIVER_SRCS "modules/net/eth_w5500.c")
    set(ETH_DRIVER_REQUIRES espressif__w5500 esp_driver_spi)
endif()

idf_component_register(
    SRCS
        "app_main.c"
        "app/app.c"
        "bus/tybus.c"
        "bus/scheduler.c"
        "bus/events.c"
        "config/config.c"
        "config/config_table.c"
        "keystore/keystore.c"
        "keystore/keystore_fp.c"
        "cloud/identity.c"
        "cloud/cloud_url.c"
        "cloud/discover.c"
        "cloud/enrol_broker.c"
        "cloud/enrol_http.c"
        "cloud/enrol_pin.c"
        "cloud/enrol_store.c"
        "cloud/hello.c"
        "cloud/hello_ask.c"
        "cloud/hello_check.c"
        "cloud/hello_offer.c"
        "cloud/hello_pair.c"
        "cloud/hello_state.c"
        "cloud/hello_where.c"
        "cloud/gw_event.c"
        "cloud/standing.c"
        "cloud/standing_rule.c"
        "dev_shell.c"
        "dev_shell_cloud.c"
        "dev_shell_ping.c"
        "dev_shell_radio.c"
        "dev_shell_net.c"
        "hosts_override/hosts_override.c"
        "time_sync/time_sync.c"
        "modules/net/net.c"
        "modules/net/wifi.c"
        "modules/net/eth.c"
        ${ETH_DRIVER_SRCS}
        "modules/mqtt/mqtt.c"
        "modules/mqtt/mqtt_cfg.c"
        "modules/mqtt/mqtt_pub.c"
        "modules/mqtt/pub_hold.c"
        "modules/mqtt/mqtt_sub.c"
        "modules/gw_status/gw_status.c"
        "modules/gw_diag/gw_diag.c"
        "modules/gw_diag/gw_diag_pub.c"
        "modules/update/update.c"
        "modules/update/update_ctl.c"
        "modules/update/update_file.c"
        "modules/update/update_link.c"
        "modules/update/update_rx.c"
        "modules/update/update_store.c"
        "modules/gw_settings/gw_settings.c"
        "modules/gw_settings/gw_settings_mac.c"
        "modules/boot_event/boot_event.c"
        "modules/boot_event/crash_hook.c"
        "modules/boot_event/crash_note.c"
        "modules/slip_bridge/slip_bridge.c"
        "modules/slip_bridge/slip_codec.c"
        "modules/slip_bridge/slip_airtime.c"
        "modules/slip_bridge/slip_ctrl.c"
        "modules/slip_bridge/slip_diag.c"
        "modules/slip_bridge/slip_settings.c"
        "modules/slip_bridge/slip_supervise.c"
        "modules/slip_bridge/slip_test.c"
        "modules/slip_bridge/slip_uart.c"
        # Radio nRESET on one open-drain GPIO (radio_pins.h).
        "modules/radio_ctrl/radio_ctrl_gpio.c"
        # The radio at the image the host carries, and the host's own
        # update (rule U1, doc/gateway/update.org).
        "modules/radio_image/radio_image.c"
        "modules/radio_image/radio_image_smp.c"
        "modules/radio_image/radio_image_uart.c"
        "modules/radio_image/smp_frame.c"
        "modules/radio_image/smp_cbor.c"
        "modules/radio_image/mcuboot_tlv.c"
        "modules/gw_image/gw_image.c"
        "modules/gw_image/gw_image_event.c"
        "modules/gw_image/gw_image_head.c"
        "modules/gw_image/gw_image_rx.c"
        "modules/gw_image/gw_image_trial.c"
        "modules/net_config/net_config.c"
        "modules/net_config/net_config_cfg.c"
        "modules/net_config/net_config_mqtt.c"
        "modules/net_config/net_config_join.c"
        "modules/net_config/net_config_keys.c"
        "modules/net_config/net_config_make.c"
        "modules/net_config/net_config_owner.c"
        "modules/net_config/net_config_rekey.c"
        "modules/net_config/net_config_rekey_run.c"
        "modules/net_config/net_config_role.c"
        "modules/net_config/net_config_settings.c"
        "modules/net_config/net_config_state.c"
        "modules/net_config/net_config_take.c"
        "modules/net_config/net_id.c"
        "modules/net_config/rekey_step.c"
        "modules/mesh_relay/mesh_relay.c"
        "modules/mesh_relay/mesh_update.c"
        "modules/mesh_relay/mesh_down.c"
        "modules/mesh_relay/mesh_result.c"
        "modules/mesh_relay/mesh_peer.c"
        "modules/mesh_relay/mesh_peer_down.c"
        "modules/mesh_relay/peer_frame.c"
        "modules/mesh_relay/peer_hold.c"
        "modules/device_roster/device_roster.c"
        "modules/device_roster/device_roster_decode.c"
        "modules/device_roster/device_roster_decided.c"
        "modules/join_server/join_server.c"
        "modules/join_server/join_frames.c"
        "modules/join_server/join_inbox.c"
        "modules/join_server/join_admit.c"
        "modules/join_server/join_window.c"
        "modules/join_server/join_osc.c"
        "modules/join_server/join_ssn.c"
        "modules/join_server/join_update.c"
        "modules/join_server/join_update_send.c"
        "modules/join_server/join_joined.c"
        "modules/join_server/join_ask.c"
        "modules/join_server/join_need.c"
        "modules/join_server/join_import.c"
        "modules/join_server/join_roster.c"
        "modules/join_server/join_cmd.c"
        "modules/join_server/join_button.c"
        "modules/join_server/button_press.c"
        "modules/join_server/join_events.c"
        "modules/join_server/join_forget.c"
        "modules/join_server/join_key.c"
        "modules/join_server/join_log.c"
        "modules/join_server/join_registry.c"
        "modules/join_server/join_store.c"
        "modules/join_server/join_store_part.c"
        "modules/join_server/join_store_move.c"
        "modules/join_server/join_store_merge.c"
        "modules/join_server/join_store_both.c"
        "modules/join_server/join_removed.c"
        "modules/join_server/join_removed_list.c"
        "modules/join_server/join_changes.c"
        "modules/join_server/join_report.c"
        "modules/join_server/join_shell.c"
        "modules/setup_page/setup_page.c"
        "modules/setup_page/page_confirm.c"
        "modules/setup_page/page_guard.c"
        "modules/setup_page/page_conn.c"
        "modules/setup_page/setup_page_conn.c"
        "modules/setup_page/setup_page_req.c"
        "modules/setup_page/setup_page_wait.c"
        "modules/setup_page/setup_page_ask.c"
        "modules/setup_page/setup_page_html.c"
        "modules/setup_page/setup_page_cloud.c"
        "modules/setup_page/setup_page_net.c"
        "modules/setup_page/setup_page_actions.c"
        "modules/setup_page/setup_page_backup.c"
        "modules/setup_page/setup_page_multipart.c"
        "modules/app_msgs/app_msgs.c"
        "modules/backup/backup.c"
        "modules/backup/backup_codec.c"
        "modules/backup/backup_crypt.c"
        # The MAC configuration (C2): the host works the network's out
        # (modules/net_config/net_config_cfg.c) — the starting values,
        # the protobuf codec and the checks, shared with the radio and
        # the node.
        "../../../stack/src/mac/config/cfg_defaults.c"
        "../../../stack/src/mac/config/cfg_airtime.c"
        "../../../stack/src/mac/config/cfg_airtime_keys.c"
        "../../../stack/src/mac/config/cfg_pb.c"
        "../../../stack/src/mac/pdu/codes.c"
        "modules/slip_fleet/slip_fleet.c"
        ${PROTO_GEN_SRCS}
    INCLUDE_DIRS
        "."
        ${PROTO_GEN_INCS}
    # The stack's plain-C headers shared with the radio and the node: the
    # CVG endpoint numbers and the MAC configuration.
    PRIV_INCLUDE_DIRS
        "../../../stack/include"
    REQUIRES
        app_update
        console
        esp_app_format
        esp_http_client
        esp_http_server
        espressif__mdns
        mbedtls
        esp_driver_gpio
        esp_driver_uart
        esp_eth
        ${ETH_DRIVER_REQUIRES}
        lwip
        esp_event
        esp_netif
        esp_wifi
        esp_timer
        esp_system
        freertos
        log
        mqtt
        nvs_flash
        nanopb
        join
)

# modules/boot_event/crash_hook.c stands before ESP-IDF's panic handler:
# it notes where a crash happened, for the start after it.
target_link_libraries(${COMPONENT_LIB} INTERFACE "-Wl,--wrap=esp_panic_handler")

# add_custom_command(...) cannot run in IDF's early script-mode pass; only
# attach it once we have a real component target.
if(_have_proto)
    # The livekit/nanopb component ships only the runtime (pb_encode/decode);
    # the generator comes from the `nanopb` pip package in the IDF venv
    # (`make setup` installs it, NANOPB_VERSION in setup/versions).
    find_program(NANOPB_GENERATOR nanopb_generator REQUIRED)

    foreach(gen ${PROTO_GENERATIONS})
        if(EXISTS "${PROTO_SRC_DIR}/${gen}.proto")
            add_custom_command(
                OUTPUT  ${PROTO_GEN_DIR}/${gen}.pb.c
                        ${PROTO_GEN_DIR}/${gen}.pb.h
                COMMAND ${NANOPB_GENERATOR}
                        --output-dir=${PROTO_GEN_DIR}
                        --proto-path=${PROTO_SRC_DIR}
                        ${gen}.proto
                DEPENDS ${PROTO_SRC_DIR}/${gen}.proto
                        ${PROTO_SRC_DIR}/${gen}.options
                COMMENT "nanopb: generating ${gen}.pb.{c,h}"
                VERBATIM
            )
        endif()
    endforeach()

    # WKT-using schemas need google.protobuf.Timestamp resolved against
    # proto_thirdparty/. Generate the WKT once (separate rule); each
    # WKT-using proto declares a DEPENDS on it. Without the split,
    # ninja saw two rules producing timestamp.pb.c the moment a second
    # WKT-using proto landed.
    if(PROTO_GENERATIONS_WITH_WKT)
        add_custom_command(
            OUTPUT  ${PROTO_GEN_DIR}/google/protobuf/timestamp.pb.c
                    ${PROTO_GEN_DIR}/google/protobuf/timestamp.pb.h
            COMMAND ${NANOPB_GENERATOR}
                    --output-dir=${PROTO_GEN_DIR}
                    --proto-path=${PROTO_WKT_DIR}
                    google/protobuf/timestamp.proto
            DEPENDS ${PROTO_WKT_DIR}/google/protobuf/timestamp.proto
            COMMENT "nanopb: generating google.protobuf.Timestamp"
            VERBATIM
        )
    endif()

    foreach(gen ${PROTO_GENERATIONS_WITH_WKT})
        if(EXISTS "${PROTO_SRC_DIR}/${gen}.proto")
            add_custom_command(
                OUTPUT  ${PROTO_GEN_DIR}/${gen}.pb.c
                        ${PROTO_GEN_DIR}/${gen}.pb.h
                COMMAND ${NANOPB_GENERATOR}
                        --output-dir=${PROTO_GEN_DIR}
                        --proto-path=${PROTO_SRC_DIR}
                        --proto-path=${PROTO_WKT_DIR}
                        ${gen}.proto
                DEPENDS ${PROTO_SRC_DIR}/${gen}.proto
                        ${PROTO_SRC_DIR}/${gen}.options
                        ${PROTO_GEN_DIR}/google/protobuf/timestamp.pb.c
                COMMENT "nanopb: generating ${gen}.pb.{c,h}"
                VERBATIM
            )
        endif()
    endforeach()
else()
    list(GET PROTO_GENERATIONS 0 _proto_first)
    message(WARNING
        "${_proto_first}.proto not found at ${PROTO_SRC_DIR}. "
        "Building without protobuf support — anything that includes "
        "mesh-messages_<gen>.pb.h will fail to compile.")
endif()

# The radio's MCUboot image inside the host (rule U1, doc/gateway/
# update.org): only when the build is given one, `idf.py
# -DRADIO_IMAGE=<file>` (the radio build's zephyr.signed.bin; a relative
# path from host/). modules/radio_image finds it by its symbols
# _binary_radio_signed_bin_start / _end and knows of it by
# ONRP_GW_RADIO_IMAGE; without it the host leaves its radio alone.
# CMake keeps the value in its cache: `-DRADIO_IMAGE=` (empty) builds
# without one again.
# A STRING, not a FILEPATH: CMake would take a relative path from the
# build directory.
set(RADIO_IMAGE "" CACHE STRING "The radio's MCUboot image to carry (empty: none)")
if(RADIO_IMAGE)
    idf_build_get_property(_project_dir PROJECT_DIR)
    get_filename_component(_radio_image "${RADIO_IMAGE}" ABSOLUTE BASE_DIR "${_project_dir}")
    if(NOT EXISTS "${_radio_image}")
        message(FATAL_ERROR "RADIO_IMAGE: ${_radio_image} not found")
    endif()
    # MCUboot's image header starts with IMAGE_MAGIC 0x96f3b83d (little
    # endian): the signed image, not the bare zephyr.bin.
    file(READ "${_radio_image}" _radio_magic LIMIT 4 HEX)
    if(NOT _radio_magic STREQUAL "3db8f396")
        message(FATAL_ERROR "RADIO_IMAGE: ${_radio_image} is no MCUboot image "
                            "(zephyr.signed.bin of the radio's build)")
    endif()
    target_add_binary_data(${COMPONENT_LIB} "${_radio_image}" BINARY
                           RENAME_TO radio_signed_bin)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE ONRP_GW_RADIO_IMAGE=1)
    message(STATUS "Radio image carried: ${_radio_image}")
endif()

# Enable lwIP's static hosts list so hosts_override.c can register a
# hostname → IP mapping at boot (Linux /etc/hosts equivalent). Defines
# applied on the lwip component target so they're visible during
# lwIP's own compilation. Must come after idf_component_register —
# target_compile_definitions isn't allowed in IDF's script-mode pass.
idf_component_get_property(LWIP_LIB lwip COMPONENT_LIB)
target_compile_definitions(${LWIP_LIB} PUBLIC
    DNS_LOCAL_HOSTLIST=1
    DNS_LOCAL_HOSTLIST_IS_DYNAMIC=1
)
