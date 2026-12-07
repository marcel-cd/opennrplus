// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/**
 * @file slip_priv.h
 * @brief Internals shared by the files of the slip_bridge module. Not an
 *        API. Spec: doc/gateway/host-link.org.
 *
 *   slip_bridge.c     init, app-frame handler registry, dispatch, link info
 *   slip_uart.c       UART driver, slip_rx task, TX
 *   slip_codec.c      SLIP + CRC-16/CCITT-FALSE (encoder, decoder)
 *   slip_ctrl.c       `!M` / `!V` / `!H`, `!F` push, the boot probe
 *   slip_supervise.c  supervision + radio reset, housekeeping log
 *   slip_test.c       `X` echo
 */

#pragma once

#include <stdatomic.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "slip_bridge.h"

#include "esp_err.h"
#include "freertos/FreeRTOS.h"

#define CRC_LEN      2u

/* The link's largest frame (SLIP_FRAME_MAX, slip_bridge.h) holds the
 * largest message and what stands before it in an `M` / `D` frame. */
_Static_assert(SLIP_FRAME_MAX >= CONFIG_ONRP_NET_SDU_MAX + 11,
               "a frame with the largest message (CONFIG_ONRP_NET_SDU_MAX) must fit");
/* Largest frame (payload + CRC) the decoder accepts: the link's largest
 * with room to spare. */
#define SLIP_RX_FRAME_MAX  1600
_Static_assert(SLIP_RX_FRAME_MAX >= SLIP_FRAME_MAX + CRC_LEN,
               "the decoder must hold the link's largest frame and its CRC");

/* ------------------------------------------------------------------ */
/* Shared state (slip_bridge.c)                                        */
/* ------------------------------------------------------------------ */

struct slip_counters {
    /* Drained by the housekeeping timer (rates) ... */
    atomic_uint_fast32_t rx_bytes;
    atomic_uint_fast32_t rx_frames;
    atomic_uint_fast32_t rx_overflows;
    atomic_uint_fast32_t tx_bytes;
    /* ... and totals since boot. */
    atomic_uint_fast32_t rx_frames_total;
    atomic_uint_fast32_t crc_errors;
    atomic_uint_fast32_t radio_resets;
    atomic_uint_fast32_t echo_replies;
};

/* Radio info from `!M`, `!V`, `!H` (written by slip_rx, read anywhere;
 * guarded by slip_info_mux). */
struct slip_radio_info {
    uint8_t  radio_id[8];
    bool     radio_id_new;
    bool     version_known;
    bool     version_new;
    uint8_t  link_version;
    char     radio_fw[SLIP_RADIO_FW_MAX + 1];
    char     modem_fw[48];
    bool     hb_seen;
    int64_t  hb_last_us;
    uint32_t hb_uptime_s, hb_rx, hb_tx;
    uint16_t hb_crc, hb_children;
    uint8_t  hb_state;
};

/* Last frame that failed its CRC, for `radio-link` (guarded by
 * slip_info_mux). */
struct slip_bad_frame {
    uint16_t len;
    uint8_t  head[8];
    uint8_t  tail[4];
    uint16_t got;
    uint16_t want;
};

extern atomic_bool            slip_link_alive;
/* False until the first good frame after boot or a radio reset: the
 * line carries noise while the radio is in reset, which isn't an error. */
extern atomic_bool            slip_rx_synced;
extern struct slip_counters   slip_cnt;
extern portMUX_TYPE           slip_info_mux;
extern struct slip_radio_info slip_radio;
extern struct slip_bad_frame  slip_bad;

/* One good frame (CRC checked and stripped); runs in slip_rx. */
void slip_dispatch_frame(const uint8_t *frame, size_t len);

/* ------------------------------------------------------------------ */
/* slip_codec.c                                                        */
/* ------------------------------------------------------------------ */

struct slip_decoder {
    uint8_t  buf[SLIP_RX_FRAME_MAX];
    size_t   len;
    bool     in_esc;
    bool     overflow;
};

void slip_decoder_reset(struct slip_decoder *d);
/* A complete frame with a good CRC goes to slip_dispatch_frame(). */
void slip_decoder_push(struct slip_decoder *d, uint8_t byte);

/* END, @p data and its CRC SLIP-escaped, END — handed to @p write in
 * chunks of up to 128 bytes. Stops at the first error. */
esp_err_t slip_encode(const uint8_t *data, size_t len,
                      esp_err_t (*write)(const uint8_t *buf, size_t len));

/* ------------------------------------------------------------------ */
/* slip_uart.c                                                         */
/* ------------------------------------------------------------------ */

esp_err_t slip_uart_tx_init(void);
esp_err_t slip_uart_setup(void);
esp_err_t slip_uart_rx_start(void);

/* ------------------------------------------------------------------ */
/* slip_ctrl.c                                                         */
/* ------------------------------------------------------------------ */

void slip_ctrl_on_identity(const uint8_t *f, size_t len);
void slip_ctrl_on_version(const uint8_t *f, size_t len);
void slip_ctrl_on_heartbeat(const uint8_t *f, size_t len);
/* Boot probe: `?M` every second until the radio answers, then `?V`. */
void slip_ctrl_probe_start(void);
/* slip_airtime.c: `!A` (plan 4.7). */
void slip_airtime_on_frame(const uint8_t *f, size_t len);
/* slip_diag.c: `!D` (plan 6.2). */
void slip_diag_on_frame(const uint8_t *f, size_t len);
void slip_settings_on_frame(const uint8_t *f, size_t len);

/* ------------------------------------------------------------------ */
/* slip_supervise.c                                                    */
/* ------------------------------------------------------------------ */

/* Reset line at boot (cold boot only) and the reboot hook. */
esp_err_t slip_supervise_reset_line_init(void);
/* A heartbeat arrived: missed ones from now on reset the radio. */
void slip_supervise_arm(void);
/* The 1 s housekeeping timer: logging + supervision. */
void slip_supervise_start(void);

/* ------------------------------------------------------------------ */
/* slip_test.c                                                         */
/* ------------------------------------------------------------------ */

void slip_test_init(void);
