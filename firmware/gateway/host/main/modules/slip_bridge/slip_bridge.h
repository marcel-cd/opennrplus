// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/**
 * @file slip_bridge.h
 * @brief Host ↔ radio link (nRF9151 DK, firmware/gateway/radio).
 *
 * Spec: doc/gateway/host-link.org — SLIP framing with these additions:
 * 1 Mbaud with RTS/CTS, a CRC-16/CCITT-FALSE per frame, `?V`/`!V`
 * versions, `!H` heartbeats with supervision (3 missed → radio reset),
 * the 44-byte `!F` network config, Long RD IDs in `F`, `X` echo test
 * frames. At boot the host probes with `?M` until the radio answers.
 */

#pragma once

#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

/**
 * @brief Initialise the radio UART, spawn the SLIP RX task, start the
 *        boot `?M` probe and the heartbeat supervision.
 *
 * Idempotent. Returns ESP_OK once the UART driver is installed and
 * the RX task is running. Does NOT wait for the `?M` reply.
 */
esp_err_t slip_bridge_init(void);

/**
 * @brief SLIP-encode @p data and write it to UART2. Blocks until the
 *        UART TX buffer accepts the encoded bytes.
 *
 * The caller passes the *unframed* payload — the function adds the
 * leading + trailing END markers and escapes any embedded END/ESC
 * bytes. Safe to call from any task; serialised internally.
 */
esp_err_t slip_bridge_send(const uint8_t *data, size_t len);

#define SLIP_LINK_VERSION       15u /* 15: `N` / `T` a message between nodes under different gateways, `W` the word on it, `G` other gateways reached (rule D2); 14: `M` with hops and delay, `Q` a `D` with a reference and `R` its result; 13: `M` / `D` on the app's own endpoint 0x1C74 / 0x1C75 (doc/cloud/app-messages.org); 12: `U` the node update's file and control; 11: `!C` the whole MAC configuration — the radio has none of its own (C2); 10: frames of up to 1536 octets, a message of 1500; 9: QoS 1 — `M` / `D` on the endpoint 0x1C72; 8: `!C` / `!S` numbered settings (onrp.cfg.MacConfig), `!A` the profile id; 7: `!S` the settings; 6: `?D` / `!D` diagnostics (doc/stack/diagnostics.org); 5: `!A` the airtime profiles; 4: `!K` the MAC key pairs by Key Index (K2); 3: `!J` joining open / closed (J2); 2: `M` / `D` / `P` carry the CVG endpoint */
/* The link's own parameters, the same on both sides (the radio's link.h)
 * and no network's choice: not in the settings file. The radio's `!H`
 * period; the largest frame, before SLIP and without its CRC — a message
 * of 1500 octets with what stands before it in an `M` frame (16), a `D`
 * (11) or a `Q` (13). */
#define SLIP_HEARTBEAT_MS       2000u
#define SLIP_FRAME_MAX          1536u
#define SLIP_NET_KEY_LEN        16u
#define SLIP_RADIO_FW_MAX       24u   /* = GatewayStatus.radio_firmware */

/**
 * @brief Push the network configuration (`!F`, 44 bytes) to the radio.
 *
 * Layout in doc/gateway/host-link.org: network_id, sink_long_rd_id (our
 * own Long RD ID), the MAC security mode 1 cipher and integrity keys,
 * channel (0 = scan). NULL keys go out as 16 zero bytes; with a zero ID
 * or zero keys the radio keeps its MAC down. Idempotent on the radio.
 */
/* `!C`: the network's MAC configuration, an encoded onrp.cfg.MacConfig
 * with every field (rule C2; doc/gateway/host-link.org;
 * net_config_cfg.c makes it), at most ONRP_MAC_CFG_PB_MAX octets; the
 * radio runs it as a whole — it has no values of its own — and does not
 * start its MAC without one. len 0: none (the gateway left its cloud),
 * the radio forgets the one it has. */
esp_err_t slip_bridge_send_mac_config(const uint8_t *pb, size_t len);

/* `!J`: joining open at the radio's FT for `seconds` — the Joining
 * Information IE in its beacons, pledges taken (J1) — 0
 * closed, SLIP_JOIN_UNTIL_CLOSED until closed. The radio closes by
 * itself when the time is up. */
#define SLIP_JOIN_UNTIL_CLOSED 0xFFFFFFFFu
esp_err_t slip_bridge_send_join(uint32_t seconds);

/* `!K` (link version 4): the pair the radio seals with and a
 * second one it opens with too, each under its Key Index; other_index
 * 0xFF: none. Keys are never logged. */
esp_err_t slip_bridge_send_keys(uint8_t seal_index, const uint8_t *seal_cipher,
                                const uint8_t *seal_integrity, uint8_t other_index,
                                const uint8_t *other_cipher, const uint8_t *other_integrity);

esp_err_t slip_bridge_send_net_config(uint32_t network_id,
                                      uint32_t sink_long_rd_id,
                                      const uint8_t *key_cipher,
                                      const uint8_t *key_integrity,
                                      uint16_t channel);

/** Snapshot of the link and the radio's last `!V` / `!H`. */
typedef struct {
    bool     link_alive;          /* any `!` reply seen */
    bool     version_known;       /* `!V` received */
    uint8_t  link_version;
    char     radio_fw[SLIP_RADIO_FW_MAX + 1];
    char     modem_fw[48];
    bool     hb_seen;             /* at least one `!H` */
    uint32_t hb_age_ms;           /* since the last `!H` */
    uint32_t radio_uptime_s;      /* from the last `!H` */
    uint32_t radio_rx_frames;
    uint32_t radio_tx_frames;
    uint16_t radio_crc_errors;
    uint16_t radio_children;
    uint8_t  radio_state;         /* 0 PHY down, 1 PHY up, 2 MAC running */
    uint32_t crc_errors;          /* host side, since boot */
    uint32_t rx_frames_total;     /* host side, CRC ok, since boot */
    uint32_t radio_resets;        /* supervision resets, since boot */
    uint32_t echo_replies;        /* `X` echo replies received */
    /* The last frame that failed its CRC (diagnostics). */
    uint16_t bad_len;             /* unescaped length incl. CRC, 0 = none */
    uint8_t  bad_head[8];
    uint8_t  bad_tail[4];         /* last 4 bytes, CRC included */
    uint16_t bad_crc_got;         /* computed over the frame */
    uint16_t bad_crc_want;        /* carried in the frame */
} slip_bridge_link_info_t;

void slip_bridge_link_info(slip_bridge_link_info_t *out);

/**
 * @brief Radio firmware version from its last `!V` ("" until known and
 *        after a supervision reset, until the radio announces again).
 */
void slip_bridge_radio_fw_version(char *out, size_t out_size);

/** One of the radio's airtime profiles from its `!A`. */
#define SLIP_AIRTIME_MAX 8u
typedef struct {
    uint8_t id;               /* its number in the configuration (onrp.cfg.Airtime) */
    char    name[16];         /* [a-z0-9_], for people */
    char    label[32];
    uint8_t tunable;          /* bit 0 repetition, 1 length, 2 listen_every, 3 always_listen */
    uint8_t repetition;       /* frames between allocations; 0: random access only */
    uint8_t length;           /* subslots of its parts */
    uint8_t listen_every;
    bool    always_listen;
} slip_airtime_profile_t;

/**
 * @brief The radio's airtime profiles from its last `!A`: their count
 *        (0 before the first), *gen bumped with every report.
 */
unsigned slip_bridge_airtime(slip_airtime_profile_t out[SLIP_AIRTIME_MAX], uint32_t *gen);

/**
 * @brief Diagnostics: `?D` asks the radio for round @p seq;
 *        each `!D` it answers — one encoded onrp.diag.Report — goes to
 *        the callback, in the slip_rx task (keep it short, nothing large
 *        on its stack).
 */
typedef void (*slip_bridge_diag_cb_t)(uint32_t seq, const uint8_t *report, size_t len);
void slip_bridge_on_diag(slip_bridge_diag_cb_t cb);
esp_err_t slip_bridge_send_diag_query(uint32_t seq);

/**
 * @brief What the radio was built with: each `!S` part —
 *        one encoded onrp.settings.Settings, @p index of @p total — goes
 *        to the callback, in the slip_rx task.
 */
typedef void (*slip_bridge_settings_cb_t)(uint8_t index, uint8_t total, const uint8_t *part,
                                          size_t len);
void slip_bridge_on_settings(slip_bridge_settings_cb_t cb);

/** Supervision on/off (dev shell, e.g. while debugging the radio). */
void slip_bridge_supervision_enable(bool on);

/**
 * @brief Callback for an inbound SLIP application frame.
 *
 * @p payload points at the bytes AFTER the dispatch tag — the tag
 * itself is the registration key. Memory is owned by the SLIP RX task
 * and is reused on return; copy out anything you need to keep.
 *
 * Runs in the slip_rx task context (priority above lwIP's tcpip).
 * Keep work short or hand off to another task.
 */
typedef void (*slip_bridge_app_handler_t)(const uint8_t *payload,
                                          size_t len, void *user);

/**
 * @brief Register a handler for an inbound application-frame tag.
 *
 * The SLIP transport carries framed application messages — no IPv6
 * traversing the wire (see slip_bridge.c header). Single byte tag
 * (e.g. 'M' for forwarded mesh frames). One handler per tag; last
 * registration wins. NULL clears.
 *
 * Tags `!` and `?` are reserved for control frames and cannot be
 * registered through this path.
 */
esp_err_t slip_bridge_register_app_handler(uint8_t tag,
                                           slip_bridge_app_handler_t cb,
                                           void *user);
