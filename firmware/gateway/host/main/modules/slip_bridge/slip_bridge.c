// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/**
 * @file slip_bridge.c
 * @brief Host side of the host ↔ radio link. Spec: doc/gateway/host-link.org.
 *
 * Layer 1: UART2, 1 Mbaud 8N1, RTS/CTS (radio_pins.h). The esp-idf UART
 *          driver holds the RX ring; slip_rx drains it (slip_uart.c).
 * Layer 2: SLIP (RFC 1055) + CRC-16/CCITT-FALSE (poly 0x1021, init 0xFFFF)
 *          over the unescaped frame, little-endian, before the END byte.
 *          Frames with a bad CRC are dropped and counted (slip_codec.c).
 * Layer 3: first byte `!` control reply, `?` control query, else the tag
 *          of an application frame (handlers via
 *          slip_bridge_register_app_handler). Handled here: `!M` identity,
 *          `!V` versions, `!H` heartbeat (slip_ctrl.c), `?F` config
 *          request, `X` echo (slip_test.c).
 *
 * Supervision: once a heartbeat has been seen, 3 missed ones (6 s) pulse
 * the radio's nRESET; the next `!H` re-arms it. A link-version mismatch
 * resets the radio once per host boot (slip_supervise.c).
 *
 * No logging from the slip_rx hot path: everything noteworthy is logged
 * from the 1 s housekeeping timer.
 *
 * This file: the shared state, frame dispatch, the app-frame handler
 * registry, the link info snapshot and init. The pieces are listed in
 * slip_priv.h.
 */

#include "slip_bridge.h"
#include "slip_priv.h"

#include <string.h>

#include "radio_pins.h"
#include "bus/events.h"
#include "bus/tybus.h"

#include "esp_log.h"
#include "esp_timer.h"

static const char *TAG = "slip_bridge";

/* ------------------------------------------------------------------ */
/* State                                                               */
/* ------------------------------------------------------------------ */

atomic_bool            slip_link_alive;
atomic_bool            slip_rx_synced;
struct slip_counters   slip_cnt;
portMUX_TYPE           slip_info_mux = portMUX_INITIALIZER_UNLOCKED;
struct slip_radio_info slip_radio;
struct slip_bad_frame  slip_bad;

#define SLIP_APP_HANDLER_MAX  12
typedef struct {
    uint8_t                    tag;
    slip_bridge_app_handler_t  cb;
    void                      *user;
} app_handler_slot_t;

static app_handler_slot_t s_app_handlers[SLIP_APP_HANDLER_MAX];
static size_t             s_app_handler_count;

/* ------------------------------------------------------------------ */
/* Frame dispatch                                                      */
/* ------------------------------------------------------------------ */

static void
dispatch_app_frame(uint8_t tag, const uint8_t *payload, size_t len)
{
    for (size_t i = 0; i < s_app_handler_count; i++) {
        if (s_app_handlers[i].tag == tag) {
            s_app_handlers[i].cb(payload, len, s_app_handlers[i].user);
            return;
        }
    }
    /* No handler: dropped (counted in rx_frames). */
}

static void mark_alive(void)
{
    if (!atomic_exchange(&slip_link_alive, true)) {
        tyBusPublish(SLIP_EVENT_LINK_ALIVE, NULL, 0);
    }
}

void
slip_dispatch_frame(const uint8_t *frame, size_t len)
{
    if (len == 0) {
        return;
    }
    atomic_fetch_add(&slip_cnt.rx_frames, 1);
    atomic_fetch_add(&slip_cnt.rx_frames_total, 1);

    switch (frame[0]) {
    case '!':
        if (len >= 2) {
            switch (frame[1]) {
            case 'M': slip_ctrl_on_identity(frame, len);  break;
            case 'V': slip_ctrl_on_version(frame, len);   break;
            case 'H': slip_ctrl_on_heartbeat(frame, len); break;
            case 'A': slip_airtime_on_frame(frame, len);  break;
            case 'D': slip_diag_on_frame(frame, len);     break;
            case 'S': slip_settings_on_frame(frame, len); break;
            default: break;
            }
        }
        mark_alive();
        break;
    case '?':
        /* `?F`: the radio (re)booted and wants the network config and
         * the fleet table. It also counts as "alive", without a separate
         * LINK_ALIVE — that would push everything twice. */
        if (len >= 2 && frame[1] == 'F') {
            atomic_store(&slip_link_alive, true);
            tyBusPublish(SLIP_EVENT_FLEET_REQUESTED, NULL, 0);
        }
        break;
    default:
        dispatch_app_frame(frame[0], &frame[1], len - 1);
        break;
    }
}

esp_err_t
slip_bridge_register_app_handler(uint8_t tag,
                                 slip_bridge_app_handler_t cb,
                                 void *user)
{
    if (tag == '!' || tag == '?') {
        return ESP_ERR_INVALID_ARG;  /* reserved for control frames */
    }
    for (size_t i = 0; i < s_app_handler_count; i++) {
        if (s_app_handlers[i].tag == tag) {
            if (cb == NULL) {
                for (size_t j = i + 1; j < s_app_handler_count; j++) {
                    s_app_handlers[j - 1] = s_app_handlers[j];
                }
                s_app_handler_count--;
                return ESP_OK;
            }
            s_app_handlers[i].cb = cb;
            s_app_handlers[i].user = user;
            return ESP_OK;
        }
    }
    if (cb == NULL) {
        return ESP_OK;
    }
    if (s_app_handler_count >= SLIP_APP_HANDLER_MAX) {
        ESP_LOGE(TAG, "app handler table full (%u)", SLIP_APP_HANDLER_MAX);
        return ESP_ERR_NO_MEM;
    }
    s_app_handlers[s_app_handler_count++] = (app_handler_slot_t){
        .tag = tag, .cb = cb, .user = user,
    };
    return ESP_OK;
}

/* ------------------------------------------------------------------ */
/* Info                                                                */
/* ------------------------------------------------------------------ */

void
slip_bridge_link_info(slip_bridge_link_info_t *out)
{
    memset(out, 0, sizeof(*out));
    out->link_alive = atomic_load(&slip_link_alive);
    portENTER_CRITICAL(&slip_info_mux);
    out->version_known = slip_radio.version_known;
    out->link_version = slip_radio.link_version;
    memcpy(out->radio_fw, slip_radio.radio_fw, sizeof(out->radio_fw));
    memcpy(out->modem_fw, slip_radio.modem_fw, sizeof(out->modem_fw));
    out->hb_seen = slip_radio.hb_seen;
    int64_t last = slip_radio.hb_last_us;
    out->radio_uptime_s = slip_radio.hb_uptime_s;
    out->radio_rx_frames = slip_radio.hb_rx;
    out->radio_tx_frames = slip_radio.hb_tx;
    out->radio_crc_errors = slip_radio.hb_crc;
    out->radio_children = slip_radio.hb_children;
    out->radio_state = slip_radio.hb_state;
    out->bad_len = slip_bad.len;
    memcpy(out->bad_head, slip_bad.head, sizeof(out->bad_head));
    memcpy(out->bad_tail, slip_bad.tail, sizeof(out->bad_tail));
    out->bad_crc_got = slip_bad.got;
    out->bad_crc_want = slip_bad.want;
    portEXIT_CRITICAL(&slip_info_mux);
    out->hb_age_ms = out->hb_seen
        ? (uint32_t)((esp_timer_get_time() - last) / 1000) : 0;
    out->crc_errors = atomic_load(&slip_cnt.crc_errors);
    out->rx_frames_total = atomic_load(&slip_cnt.rx_frames_total);
    out->radio_resets = atomic_load(&slip_cnt.radio_resets);
    out->echo_replies = atomic_load(&slip_cnt.echo_replies);
}

void
slip_bridge_radio_fw_version(char *out, size_t out_size)
{
    if (out == NULL || out_size == 0) {
        return;
    }
    portENTER_CRITICAL(&slip_info_mux);
    strlcpy(out, slip_radio.version_known ? slip_radio.radio_fw : "", out_size);
    portEXIT_CRITICAL(&slip_info_mux);
}

/* ------------------------------------------------------------------ */
/* Init                                                                */
/* ------------------------------------------------------------------ */

esp_err_t
slip_bridge_init(void)
{
    static bool s_initialised;
    if (s_initialised) {
        return ESP_OK;
    }

    esp_err_t err = slip_uart_tx_init();
    if (err != ESP_OK) {
        return err;
    }

    err = slip_supervise_reset_line_init();
    if (err != ESP_OK) {
        return err;
    }

    err = slip_uart_setup();
    if (err != ESP_OK) {
        return err;
    }

    slip_test_init();

    err = slip_uart_rx_start();
    if (err != ESP_OK) {
        return err;
    }

    s_initialised = true;
    ESP_LOGI(TAG, "ready: UART%d @ %u 8N1, tx=%d rx=%d rts=%d cts=%d, link v%u",
             RADIO_UART_PORT, RADIO_UART_BAUD,
             RADIO_PIN_UART_TX, RADIO_PIN_UART_RX,
             RADIO_PIN_UART_RTS, RADIO_PIN_UART_CTS,
             (unsigned)SLIP_LINK_VERSION);

    slip_supervise_start();
    /* Boot probe: `?M` every second until the radio answers. */
    slip_ctrl_probe_start();

    return ESP_OK;
}
