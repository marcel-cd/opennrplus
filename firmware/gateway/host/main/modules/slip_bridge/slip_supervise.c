// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/**
 * @file slip_supervise.c
 * @brief Radio supervision and reset, plus the 1 s housekeeping log.
 *
 * Supervision: once a heartbeat has been seen, 3 missed ones (6 s) pulse
 * the radio's nRESET; the next `!H` re-arms it. A link-version mismatch
 * resets the radio once per host boot (a reset can't fix a version
 * mismatch, so it isn't repeated).
 *
 * Everything noteworthy from slip_rx is logged here, from the 1 s
 * housekeeping timer.
 */

#include "slip_priv.h"

#include <string.h>

#include "modules/radio_ctrl/radio_ctrl.h"
#include "bus/events.h"
#include "bus/tybus.h"

#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"

static const char *TAG = "slip_bridge";

#define HEARTBEAT_PERIOD_MS     2000u
#define HEARTBEAT_MISSED_MAX    3u
#define HOUSEKEEPING_PERIOD_MS  1000u
/* Log the radio's heartbeat summary this often while it's healthy. */
#define HB_LOG_PERIOD_S         60u

static atomic_bool s_suspend_supervision;
static atomic_bool s_supervision_armed;   /* set by `!H`, cleared by a reset */
static atomic_bool s_mismatch_reset_done; /* once per host boot */

static esp_timer_handle_t s_housekeeping_timer;

void
slip_supervise_arm(void)
{
    atomic_store(&s_supervision_armed, true);
}

void
slip_bridge_supervision_enable(bool on)
{
    atomic_store(&s_suspend_supervision, !on);
}

/* ------------------------------------------------------------------ */
/* Supervision                                                         */
/* ------------------------------------------------------------------ */

/* Runs on the esp_timer task: the 15 ms reset pulse is acceptable there. */
static void
reset_radio(const char *why)
{
    ESP_LOGW(TAG, "radio %s — pulsing its reset", why);
    atomic_store(&s_supervision_armed, false);
    portENTER_CRITICAL(&slip_info_mux);
    slip_radio.version_known = false;          /* until it announces again */
    slip_radio.hb_seen = false;
    portEXIT_CRITICAL(&slip_info_mux);
    atomic_store(&slip_rx_synced, false);
    (void)radio_ctrl_reset_pulse();
    atomic_fetch_add(&slip_cnt.radio_resets, 1);
    tyBusPublish(SLIP_EVENT_RADIO_RESET, NULL, 0);
}

static void
supervise(void)
{
    if (atomic_load(&s_suspend_supervision)) {
        return;
    }

    portENTER_CRITICAL(&slip_info_mux);
    const uint8_t ver = slip_radio.link_version;
    const bool mismatch = slip_radio.version_known && ver != SLIP_LINK_VERSION;
    const int64_t last = slip_radio.hb_last_us;
    portEXIT_CRITICAL(&slip_info_mux);

    if (mismatch && !atomic_exchange(&s_mismatch_reset_done, true)) {
        ESP_LOGE(TAG, "radio speaks link version %u, we speak %u",
                 (unsigned)ver, (unsigned)SLIP_LINK_VERSION);
        reset_radio("link version mismatch");
        return;
    }

    if (atomic_load(&s_supervision_armed) &&
        esp_timer_get_time() - last >
            (int64_t)HEARTBEAT_MISSED_MAX * HEARTBEAT_PERIOD_MS * 1000) {
        reset_radio("missed 3 heartbeats");
    }
}

/* ------------------------------------------------------------------ */
/* Housekeeping (1 s): logging + supervision                           */
/* ------------------------------------------------------------------ */

static void
log_radio_info(void)
{
    static uint8_t last_state = 0xFF;
    static uint32_t last_log_s;

    uint8_t id[8];
    bool id_new, ver_new, hb_seen;
    uint8_t ver, state;
    char fw[SLIP_RADIO_FW_MAX + 1], mfw[48];
    uint32_t up;
    uint16_t crc, children;

    portENTER_CRITICAL(&slip_info_mux);
    memcpy(id, slip_radio.radio_id, sizeof(id));
    id_new = slip_radio.radio_id_new;
    slip_radio.radio_id_new = false;
    ver_new = slip_radio.version_new;
    slip_radio.version_new = false;
    ver = slip_radio.link_version;
    memcpy(fw, slip_radio.radio_fw, sizeof(fw));
    memcpy(mfw, slip_radio.modem_fw, sizeof(mfw));
    hb_seen = slip_radio.hb_seen;
    state = slip_radio.hb_state;
    up = slip_radio.hb_uptime_s;
    crc = slip_radio.hb_crc;
    children = slip_radio.hb_children;
    portEXIT_CRITICAL(&slip_info_mux);

    if (id_new) {
        ESP_LOGI(TAG, "radio device ID %02x%02x%02x%02x%02x%02x%02x%02x",
                 id[0], id[1], id[2], id[3], id[4], id[5], id[6], id[7]);
    }
    if (ver_new) {
        ESP_LOGI(TAG, "radio link v%u, firmware %s, modem %s%s",
                 (unsigned)ver, fw, mfw[0] ? mfw : "(unknown)",
                 ver == SLIP_LINK_VERSION ? "" : "  — VERSION MISMATCH");
    }
    uint32_t now_s = (uint32_t)(esp_timer_get_time() / 1000000);
    if (hb_seen && (state != last_state || now_s - last_log_s >= HB_LOG_PERIOD_S)) {
        static const char *const names[] = { "PHY down", "PHY up", "MAC running" };
        ESP_LOGI(TAG, "radio heartbeat: up %us, %s, children %u, radio crc errors %u, "
                      "host crc errors %u",
                 (unsigned)up, state < 3 ? names[state] : "?", (unsigned)children,
                 (unsigned)crc, (unsigned)atomic_load(&slip_cnt.crc_errors));
        last_state = state;
        last_log_s = now_s;
    }
}

static void
housekeeping_cb(void *arg)
{
    (void)arg;
    uint32_t rx_b = atomic_exchange(&slip_cnt.rx_bytes,     0);
    uint32_t rx_f = atomic_exchange(&slip_cnt.rx_frames,    0);
    uint32_t rx_o = atomic_exchange(&slip_cnt.rx_overflows, 0);
    uint32_t tx_b = atomic_exchange(&slip_cnt.tx_bytes,     0);
    /* Heartbeats alone are ~20 B/s; only log real traffic. */
    if (rx_b > 200 || rx_o != 0 || tx_b > 200) {
        ESP_LOGI(TAG, "rx_bytes=%u rx_frames=%u rx_overflow=%u tx_bytes=%u",
                 (unsigned)rx_b, (unsigned)rx_f, (unsigned)rx_o, (unsigned)tx_b);
    }
    log_radio_info();
    supervise();
}

void
slip_supervise_start(void)
{
    const esp_timer_create_args_t hk_args = {
        .callback = housekeeping_cb,
        .name     = "slip_hk",
    };
    ESP_ERROR_CHECK(esp_timer_create(&hk_args, &s_housekeeping_timer));
    ESP_ERROR_CHECK(esp_timer_start_periodic(
        s_housekeeping_timer, (uint64_t)HOUSEKEEPING_PERIOD_MS * 1000));
}

/* ------------------------------------------------------------------ */
/* Reset line at boot                                                  */
/* ------------------------------------------------------------------ */

/* Only a true cold boot resets the radio: an ESP32 soft reboot must not
 * tear down a running mesh. */
static bool reset_is_cold(esp_reset_reason_t r)
{
    switch (r) {
    case ESP_RST_POWERON:
    case ESP_RST_BROWNOUT:
    case ESP_RST_PWR_GLITCH:
    case ESP_RST_UNKNOWN:
        return true;
    default:
        return false;
    }
}

static void
slip_bridge_shutdown_hook(void)
{
    radio_ctrl_hold_for_reboot();
}

esp_err_t
slip_supervise_reset_line_init(void)
{
    (void)esp_register_shutdown_handler(slip_bridge_shutdown_hook);

    /* Reset line before the UART, so the radio is in a known state. */
    esp_reset_reason_t reason = esp_reset_reason();
    bool cold = reset_is_cold(reason);
    ESP_LOGI(TAG, "radio reset line (reset_reason=%d, %s boot)",
             (int)reason, cold ? "cold" : "soft");
    esp_err_t err = radio_ctrl_init(cold);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "radio_ctrl_init failed: %s", esp_err_to_name(err));
        return err;
    }
    return ESP_OK;
}
