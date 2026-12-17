// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/**
 * @file slip_codec.c
 * @brief SLIP (RFC 1055) + CRC-16/CCITT-FALSE (poly 0x1021, init 0xFFFF)
 *        over the unescaped frame, little-endian, before the END byte.
 *        Frames with a bad CRC are dropped and counted.
 *        Spec: doc/gateway/host-link.org.
 */

#include "slip_priv.h"

#include <string.h>

#define SLIP_END     0xC0u
#define SLIP_ESC     0xDBu
#define SLIP_ESC_END 0xDCu
#define SLIP_ESC_ESC 0xDDu

/* ------------------------------------------------------------------ */
/* CRC-16/CCITT-FALSE                                                  */
/* ------------------------------------------------------------------ */

static uint16_t crc16_ccitt_false(const uint8_t *p, size_t len)
{
    uint16_t crc = 0xFFFFu;
    for (size_t i = 0; i < len; i++) {
        crc ^= (uint16_t)p[i] << 8;
        for (int b = 0; b < 8; b++) {
            crc = (crc & 0x8000u) ? (uint16_t)((crc << 1) ^ 0x1021u)
                                  : (uint16_t)(crc << 1);
        }
    }
    return crc;
}

/* ------------------------------------------------------------------ */
/* SLIP decode                                                         */
/* ------------------------------------------------------------------ */

static void
note_bad_frame(const uint8_t *buf, size_t len, uint16_t got, uint16_t want)
{
    portENTER_CRITICAL(&slip_info_mux);
    slip_bad.len = (uint16_t)len;
    memset(slip_bad.head, 0, sizeof(slip_bad.head));
    memset(slip_bad.tail, 0, sizeof(slip_bad.tail));
    memcpy(slip_bad.head, buf, len < sizeof(slip_bad.head) ? len : sizeof(slip_bad.head));
    if (len >= sizeof(slip_bad.tail)) {
        memcpy(slip_bad.tail, &buf[len - sizeof(slip_bad.tail)], sizeof(slip_bad.tail));
    }
    slip_bad.got = got;
    slip_bad.want = want;
    portEXIT_CRITICAL(&slip_info_mux);
}

void
slip_decoder_reset(struct slip_decoder *d)
{
    d->len      = 0;
    d->in_esc   = false;
    d->overflow = false;
}

static void
frame_end(struct slip_decoder *d)
{
    if (d->overflow) {
        atomic_fetch_add(&slip_cnt.rx_overflows, 1);
    } else if (d->len > CRC_LEN) {
        size_t n = d->len - CRC_LEN;
        uint16_t want = (uint16_t)(d->buf[n] | d->buf[n + 1] << 8);
        uint16_t got = crc16_ccitt_false(d->buf, n);
        if (got == want) {
            atomic_store(&slip_rx_synced, true);
            slip_dispatch_frame(d->buf, n);
        } else if (atomic_load(&slip_rx_synced)) {
            atomic_fetch_add(&slip_cnt.crc_errors, 1);
            note_bad_frame(d->buf, d->len, got, want);
        }
    } else if (d->len > 0 && atomic_load(&slip_rx_synced)) {
        atomic_fetch_add(&slip_cnt.crc_errors, 1);   /* too short for a CRC */
    }
    slip_decoder_reset(d);
}

void
slip_decoder_push(struct slip_decoder *d, uint8_t byte)
{
    if (byte == SLIP_END) {
        frame_end(d);
        return;
    }
    if (d->in_esc) {
        d->in_esc = false;
        if (byte == SLIP_ESC_END) {
            byte = SLIP_END;
        } else if (byte == SLIP_ESC_ESC) {
            byte = SLIP_ESC;
        }
    } else if (byte == SLIP_ESC) {
        d->in_esc = true;
        return;
    }
    if (d->len < SLIP_RX_FRAME_MAX) {
        d->buf[d->len++] = byte;
    } else {
        d->overflow = true;
    }
}

/* ------------------------------------------------------------------ */
/* SLIP encode                                                         */
/* ------------------------------------------------------------------ */

static size_t
slip_put(uint8_t *out, size_t pos, uint8_t b)
{
    if (b == SLIP_END) {
        out[pos++] = SLIP_ESC;
        out[pos++] = SLIP_ESC_END;
    } else if (b == SLIP_ESC) {
        out[pos++] = SLIP_ESC;
        out[pos++] = SLIP_ESC_ESC;
    } else {
        out[pos++] = b;
    }
    return pos;
}

esp_err_t
slip_encode(const uint8_t *data, size_t len,
            esp_err_t (*write)(const uint8_t *buf, size_t len))
{
    const uint16_t crc = crc16_ccitt_false(data, len);
    const uint8_t crc_bytes[CRC_LEN] = { (uint8_t)(crc & 0xFFu),
                                         (uint8_t)(crc >> 8) };

    /* Encode in chunks straight into the UART driver. */
    uint8_t out[128];
    size_t  out_len = 0;
    esp_err_t err = ESP_OK;

    out[out_len++] = SLIP_END;
    for (size_t i = 0; i < len + CRC_LEN && err == ESP_OK; i++) {
        out_len = slip_put(out, out_len, i < len ? data[i] : crc_bytes[i - len]);
        if (out_len >= sizeof(out) - 2) {
            err = write(out, out_len);
            out_len = 0;
        }
    }
    if (err == ESP_OK) {
        out[out_len++] = SLIP_END;
        err = write(out, out_len);
    }
    return err;
}
