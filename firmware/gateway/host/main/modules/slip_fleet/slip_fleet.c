// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   slip_fleet.c
 * @brief  Host-side SLIP 'F' tag — fleet table of the radio.
 *
 * The radio's fleet table (Long RD ID ↔ EUI-64, doc/gateway/host-link.org)
 * is volatile and filled from device_roster:
 *
 *   - Full dump whenever the radio may have (re)started: its
 *     SYNC_REQUEST, its `?F` boot request (SLIP_EVENT_FLEET_REQUESTED)
 *     and its first answer after a host boot (SLIP_EVENT_LINK_ALIVE).
 *     Any one of them can be lost to the other side still booting; the
 *     dump is idempotent, so overlapping triggers only cost UART time.
 *   - Per entry on every roster push: device_roster's change listener
 *     sends HW_MODEL for added / changed entries and REMOVE for dropped
 *     ones. The cloud publishes the roster before a new node's
 *     Join_Response, so the radio learns the Long RD ID in time.
 *
 * The dump runs on its own task so it never blocks the SLIP RX or bus
 * task.
 */
#include "slip_fleet.h"
#include "slip_fleet_wire.h"

#include <string.h>

#include "bus/events.h"
#include "bus/tybus.h"
#include "modules/device_roster/device_roster.h"
#include "modules/join_server/join_registry.h"
#include "modules/slip_bridge/slip_bridge.h"

#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#include "esp_log.h"
#include "esp_err.h"

static const char *TAG = "slip_fleet";

static SemaphoreHandle_t s_tx_mu;
static StaticSemaphore_t s_tx_mu_storage;

/* Layout: byte 0 is the SLIP tag 'F'; encoder writes from byte 1. */
#define TX_BUF_SIZE       32
static uint8_t s_tx_buf[TX_BUF_SIZE];

static TaskHandle_t s_dump_task;

static esp_err_t send_locked_frame(int n)
{
    return (n > 0) ? slip_bridge_send(s_tx_buf, (size_t)n + 1)
                   : ESP_ERR_INVALID_ARG;
}

static bool dump_visitor(const uint8_t eui64[8], uint8_t hw_model,
                         uint32_t long_rd_id, void *user)
{
    unsigned *sent = user;
    /* An entry with neither tells the radio nothing. */
    if (hw_model == 0 && long_rd_id == 0) return true;
    if (slip_fleet_send_hw_model(eui64, hw_model, long_rd_id) == ESP_OK) {
        (*sent)++;
    }
    return true;
}

/* The nodes the join server here admitted (plan 2.5). */
static bool dump_join_visitor(const join_registry_entry_t *e, void *user)
{
    return dump_visitor(e->eui64, (uint8_t)e->hw_model, e->long_rd_id, user);
}

static void dump_task(void *arg)
{
    (void)arg;
    for (;;) {
        /* Notifications coalesce: triggers arriving during a dump
         * cause one more dump, not one each. */
        (void)ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        unsigned sent = 0;
        device_roster_iter(dump_visitor, &sent);
        join_registry_iter(dump_join_visitor, &sent);
        ESP_LOGI(TAG, "roster dumped to the radio: %u entries", sent);
    }
}

static void request_dump(const char *why)
{
    ESP_LOGI(TAG, "%s — dumping roster to the radio", why);
    if (s_dump_task) xTaskNotifyGive(s_dump_task);
}

static void on_app_frame(const uint8_t *payload, size_t payload_len,
                         void *user)
{
    (void)user;
    int t = slip_fleet_peek_type(payload, payload_len);
    switch (t) {
    case SLIP_FLEET_MSG_SYNC_REQUEST:
        request_dump("radio requested fleet sync");
        break;
    default:
        ESP_LOGW(TAG, "unexpected fleet sub-type 0x%02x", (unsigned)t);
        break;
    }
}

static void on_roster_change(const uint8_t eui64[8], uint8_t hw_model,
                             uint32_t long_rd_id, bool removed)
{
    esp_err_t err = removed
        ? slip_fleet_send_remove(eui64)
        : slip_fleet_send_hw_model(eui64, hw_model, long_rd_id);
    if (err != ESP_OK) {
        /* The next radio restart re-syncs from the full roster. */
        ESP_LOGW(TAG, "%s %02x%02x..%02x%02x to the radio failed: %s",
                 removed ? "REMOVE" : "HW_MODEL",
                 eui64[0], eui64[1], eui64[6], eui64[7],
                 esp_err_to_name(err));
    }
}

static void on_radio_restart(const TyBusEvent *e)
{
    (void)e;
    request_dump("radio link up / fleet requested");
}

static const TyBusStateTableRow kTable[] = {
    { NULL, SLIP_EVENT_LINK_ALIVE,      NULL, on_radio_restart, NULL, NULL, false },
    { NULL, SLIP_EVENT_FLEET_REQUESTED, NULL, on_radio_restart, NULL, NULL, false },
};

static TyBusSubscriber s_sub = TB_SUBSCRIBER(
    "slip_fleet", kTable, TB_TABLE_ROW_COUNT(kTable), NULL);

esp_err_t slip_fleet_init(void)
{
    s_tx_mu = xSemaphoreCreateMutexStatic(&s_tx_mu_storage);
    if (xTaskCreate(dump_task, "slip_fleet", 3072, NULL, 4,
                    &s_dump_task) != pdPASS) {
        ESP_LOGE(TAG, "dump task create failed");
        return ESP_ERR_NO_MEM;
    }
    esp_err_t err = slip_bridge_register_app_handler(SLIP_FLEET_TAG,
                                                     on_app_frame, NULL);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "register '%c' handler: %s",
                 SLIP_FLEET_TAG, esp_err_to_name(err));
        return err;
    }
    device_roster_set_change_cb(on_roster_change);
    tyBusSubscribe(&s_sub);
    ESP_LOGI(TAG, "listening for SLIP tag '%c'", SLIP_FLEET_TAG);
    return ESP_OK;
}

esp_err_t slip_fleet_send_hw_model(const uint8_t eui64[SLIP_FLEET_EUI64_LEN],
                                   uint8_t hw_model, uint32_t long_rd_id)
{
    if (eui64 == NULL) return ESP_ERR_INVALID_ARG;
    slip_fleet_hw_model_t m = { .hw_model = hw_model,
                                .long_rd_id = long_rd_id };
    memcpy(m.eui64, eui64, SLIP_FLEET_EUI64_LEN);

    if (xSemaphoreTake(s_tx_mu, portMAX_DELAY) != pdTRUE) {
        return ESP_FAIL;
    }
    s_tx_buf[0] = SLIP_FLEET_TAG;
    esp_err_t rc = send_locked_frame(
        slip_fleet_encode_hw_model(s_tx_buf + 1, TX_BUF_SIZE - 1, &m));
    xSemaphoreGive(s_tx_mu);
    return rc;
}

esp_err_t slip_fleet_send_remove(const uint8_t eui64[SLIP_FLEET_EUI64_LEN])
{
    if (eui64 == NULL) return ESP_ERR_INVALID_ARG;
    if (xSemaphoreTake(s_tx_mu, portMAX_DELAY) != pdTRUE) {
        return ESP_FAIL;
    }
    s_tx_buf[0] = SLIP_FLEET_TAG;
    esp_err_t rc = send_locked_frame(
        slip_fleet_encode_remove(s_tx_buf + 1, TX_BUF_SIZE - 1, eui64));
    xSemaphoreGive(s_tx_mu);
    return rc;
}

esp_err_t slip_fleet_dump_roster(void)
{
    request_dump("dump requested");
    return ESP_OK;
}
