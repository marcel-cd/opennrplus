// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/**
 * @file slip_ctrl.c
 * @brief Control frames of the radio link (doc/gateway/host-link.org):
 *        the radio's `!M` identity, `!V` versions and `!H` heartbeat,
 *        the `!F` network config push, and the boot probe (`?M` until
 *        the radio answers, then `?V`).
 *
 * The `!` handlers run in slip_rx and only store; everything noteworthy
 * is logged from the housekeeping timer (slip_supervise.c).
 */

#include "slip_priv.h"

#include <stdio.h>
#include <string.h>

#include "esp_log.h"
#include "esp_timer.h"

static const char *TAG = "slip_bridge";

#define PROBE_PERIOD_MS         1000u
#define PROBE_MAX_ATTEMPTS      10u

static esp_timer_handle_t s_probe_timer;
static atomic_uint_fast32_t s_probe_attempts;

/* ------------------------------------------------------------------ */
/* Radio → host: `!M`, `!V`, `!H`                                      */
/* ------------------------------------------------------------------ */

void slip_ctrl_on_identity(const uint8_t *f, size_t len)
{
    if (len != 18) {
        return;
    }
    uint8_t id[8];
    for (int i = 0; i < 8; i++) {
        unsigned b = 0;
        char hex[3] = { (char)f[2 + 2 * i], (char)f[3 + 2 * i], '\0' };
        (void)sscanf(hex, "%2x", &b);
        id[i] = (uint8_t)b;
    }
    portENTER_CRITICAL(&slip_info_mux);
    memcpy(slip_radio.radio_id, id, sizeof(id));
    slip_radio.radio_id_new = true;
    portEXIT_CRITICAL(&slip_info_mux);
}

/* `!V` link_version(1) fw_len(1) fw[] mfw_len(1) mfw[] */
void slip_ctrl_on_version(const uint8_t *f, size_t len)
{
    if (len < 5) {
        return;
    }
    size_t pos = 2;
    uint8_t ver = f[pos++];
    uint8_t fw_len = f[pos++];
    if (pos + fw_len + 1 > len) {
        return;
    }
    const uint8_t *fw = &f[pos];
    pos += fw_len;
    uint8_t mfw_len = f[pos++];
    if (pos + mfw_len > len) {
        return;
    }
    const uint8_t *mfw = &f[pos];

    portENTER_CRITICAL(&slip_info_mux);
    slip_radio.link_version = ver;
    size_t n = fw_len < SLIP_RADIO_FW_MAX ? fw_len : SLIP_RADIO_FW_MAX;
    memcpy(slip_radio.radio_fw, fw, n);
    slip_radio.radio_fw[n] = '\0';
    n = mfw_len < sizeof(slip_radio.modem_fw) - 1 ? mfw_len
                                                  : sizeof(slip_radio.modem_fw) - 1;
    memcpy(slip_radio.modem_fw, mfw, n);
    slip_radio.modem_fw[n] = '\0';
    slip_radio.version_known = true;
    slip_radio.version_new = true;
    portEXIT_CRITICAL(&slip_info_mux);
}

/* `!H` uptime_s(4) rx_frames(4) tx_frames(4) crc_errors(2) children(2) state(1) */
void slip_ctrl_on_heartbeat(const uint8_t *f, size_t len)
{
    if (len != 19) {
        return;
    }
    const uint8_t *p = &f[2];
    portENTER_CRITICAL(&slip_info_mux);
    slip_radio.hb_uptime_s = p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24;
    slip_radio.hb_rx       = p[4] | p[5] << 8 | p[6] << 16 | (uint32_t)p[7] << 24;
    slip_radio.hb_tx       = p[8] | p[9] << 8 | p[10] << 16 | (uint32_t)p[11] << 24;
    slip_radio.hb_crc      = (uint16_t)(p[12] | p[13] << 8);
    slip_radio.hb_children = (uint16_t)(p[14] | p[15] << 8);
    slip_radio.hb_state    = p[16];
    slip_radio.hb_last_us  = esp_timer_get_time();
    slip_radio.hb_seen     = true;
    portEXIT_CRITICAL(&slip_info_mux);
    slip_supervise_arm();
}

/* ------------------------------------------------------------------ */
/* Host → radio: `!F`                                                  */
/* ------------------------------------------------------------------ */

esp_err_t
slip_bridge_send_net_config(uint32_t       network_id,
                            uint32_t       sink_long_rd_id,
                            const uint8_t *key_cipher,
                            const uint8_t *key_integrity,
                            uint16_t       channel)
{
    /* 44 bytes, doc/gateway/host-link.org. */
    uint8_t buf[2 + 4 + 4 + SLIP_NET_KEY_LEN + SLIP_NET_KEY_LEN + 2];
    buf[0] = '!';
    buf[1] = 'F';
    for (int i = 0; i < 4; i++) {
        buf[2 + i] = (uint8_t)(network_id >> (8 * i));
        buf[6 + i] = (uint8_t)(sink_long_rd_id >> (8 * i));
    }
    if (key_cipher != NULL) {
        memcpy(&buf[10], key_cipher, SLIP_NET_KEY_LEN);
    } else {
        memset(&buf[10], 0, SLIP_NET_KEY_LEN);
    }
    if (key_integrity != NULL) {
        memcpy(&buf[26], key_integrity, SLIP_NET_KEY_LEN);
    } else {
        memset(&buf[26], 0, SLIP_NET_KEY_LEN);
    }
    buf[42] = (uint8_t)(channel & 0xFFu);
    buf[43] = (uint8_t)(channel >> 8);

    return slip_bridge_send(buf, sizeof(buf));
}

/* `!J`: seconds(4 LE), doc/gateway/host-link.org. */
esp_err_t
slip_bridge_send_join(uint32_t seconds)
{
    uint8_t buf[2 + 4] = { '!', 'J' };

    for (int i = 0; i < 4; i++) {
        buf[2 + i] = (uint8_t)(seconds >> (8 * i));
    }
    return slip_bridge_send(buf, sizeof(buf));
}

/* `!K`: seal_index(1) cipher(16) integrity(16) other_index(1) cipher(16)
 * integrity(16), doc/gateway/host-link.org. */
esp_err_t
slip_bridge_send_keys(uint8_t seal_index, const uint8_t *seal_cipher,
                      const uint8_t *seal_integrity, uint8_t other_index,
                      const uint8_t *other_cipher, const uint8_t *other_integrity)
{
    uint8_t buf[2 + 2 * (1 + 32)] = { '!', 'K' };

    buf[2] = seal_index;
    memcpy(&buf[3], seal_cipher, 16);
    memcpy(&buf[19], seal_integrity, 16);
    buf[35] = other_index;
    if (other_index != 0xFFu) {
        memcpy(&buf[36], other_cipher, 16);
        memcpy(&buf[52], other_integrity, 16);
    }

    esp_err_t err = slip_bridge_send(buf, sizeof(buf));

    memset(buf, 0, sizeof(buf));
    return err;
}

/* `!C`: flags(1) version(4 LE) count(1), then per key key_len(1) key
 * value(4 LE, signed). Kept well under the radio's link frame limit. */
#define MAC_CFG_FIRST    0x01u
#define MAC_CFG_LAST     0x02u
#define MAC_CFG_HDR      (2 + 1 + 4 + 1)
#define MAC_CFG_FRAME    400u

esp_err_t
slip_bridge_send_mac_config(uint32_t version, const char *const keys[],
                            const int32_t values[], unsigned n)
{
    uint8_t buf[MAC_CFG_FRAME];
    unsigned i = 0;
    bool first = true;

    do {
        size_t len = MAC_CFG_HDR;
        uint8_t count = 0;

        while (i < n) {
            size_t kl = strnlen(keys[i], SLIP_MAC_KEY_MAX + 1);
            if (kl > SLIP_MAC_KEY_MAX) {
                ESP_LOGW(TAG, "MAC key name too long, skipped");
                i++;
                continue;
            }
            if (len + 1 + kl + 4 > sizeof(buf)) {
                break;
            }
            buf[len++] = (uint8_t)kl;
            memcpy(&buf[len], keys[i], kl);
            len += kl;
            for (int b = 0; b < 4; b++) {
                buf[len++] = (uint8_t)((uint32_t)values[i] >> (8 * b));
            }
            count++;
            i++;
        }
        buf[0] = '!';
        buf[1] = 'C';
        buf[2] = (uint8_t)((first ? MAC_CFG_FIRST : 0) | (i >= n ? MAC_CFG_LAST : 0));
        for (int b = 0; b < 4; b++) {
            buf[3 + b] = (uint8_t)(version >> (8 * b));
        }
        buf[7] = count;

        esp_err_t err = slip_bridge_send(buf, len);
        if (err != ESP_OK) {
            return err;
        }
        first = false;
    } while (i < n);
    return ESP_OK;
}

/* ------------------------------------------------------------------ */
/* Boot probe                                                          */
/* ------------------------------------------------------------------ */

static void
probe_cb(void *arg)
{
    (void)arg;

    if (atomic_load(&slip_link_alive)) {
        esp_timer_stop(s_probe_timer);
        /* Ask for the versions once the link is up (the radio also
         * announces them at its boot). */
        const uint8_t q[] = { '?', 'V' };
        (void)slip_bridge_send(q, sizeof(q));
        return;
    }

    uint32_t n = atomic_fetch_add(&s_probe_attempts, 1) + 1;
    if (n > PROBE_MAX_ATTEMPTS) {
        ESP_LOGW(TAG, "boot probe gave up after %u tries — radio not "
                      "answering '?M' (cabling, flow control, VDD_GPIO, baud)",
                 PROBE_MAX_ATTEMPTS);
        esp_timer_stop(s_probe_timer);
        return;
    }

    const uint8_t probe[] = { '?', 'M' };
    esp_err_t err = slip_bridge_send(probe, sizeof(probe));
    ESP_LOGI(TAG, "boot probe '?M' attempt %u/%u  (%s)",
             (unsigned)n, (unsigned)PROBE_MAX_ATTEMPTS,
             err == ESP_OK ? "sent" : esp_err_to_name(err));
}

void
slip_ctrl_probe_start(void)
{
    const esp_timer_create_args_t pr_args = {
        .callback = probe_cb,
        .name     = "slip_probe",
    };
    ESP_ERROR_CHECK(esp_timer_create(&pr_args, &s_probe_timer));
    ESP_ERROR_CHECK(esp_timer_start_periodic(
        s_probe_timer, (uint64_t)PROBE_PERIOD_MS * 1000));
}
