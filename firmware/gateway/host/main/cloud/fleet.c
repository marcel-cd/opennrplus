// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   cloud/fleet.c
 * @brief  See cloud/fleet.h.
 */
#include "cloud/fleet.h"

#include <string.h>

#include "esp_log.h"
#include "nvs.h"

#include "bus/events.h"
#include "bus/tybus.h"
#include "config/config.h"

static const char *TAG = "fleet";

esp_err_t fleet_get_id(uint32_t *out)
{
    if (!out) return ESP_ERR_INVALID_ARG;
    return config_get_u32(CFG_FLEET_ID, out);
}

esp_err_t fleet_get_pan(uint16_t *out)
{
    if (!out) return ESP_ERR_INVALID_ARG;
    uint32_t raw = 0;
    esp_err_t err = config_get_u32(CFG_FLEET_PAN, &raw);
    if (err != ESP_OK) {
        return err;
    }
    /* Stored PAN of 0 means "no fleet assigned yet" — caller wants a
     * usable value, so surface the discovery PAN. The fleet_set path
     * rejects pan=0 to keep this sentinel unambiguous. */
    *out = (raw == 0) ? FLEET_DISCOVERY_PAN : (uint16_t)raw;
    return ESP_OK;
}

esp_err_t fleet_get_short_addr(uint16_t *out)
{
    if (!out) return ESP_ERR_INVALID_ARG;
    uint32_t raw = 0;
    esp_err_t err = config_get_u32(CFG_FLEET_SHORT_ADDR, &raw);
    if (err != ESP_OK) return err;
    *out = (raw <= FLEET_SHORT_ADDR_MAX) ? (uint16_t)raw : 0;
    return ESP_OK;
}

esp_err_t fleet_get_k1_key(uint8_t out[FLEET_K1_KEY_LEN], bool *valid)
{
    if (!out || !valid) return ESP_ERR_INVALID_ARG;
    size_t len = 0;
    esp_err_t err = config_get_blob(CFG_FLEET_K1_KEY,
                                    out, FLEET_K1_KEY_LEN, &len);
    if (err == ESP_OK && len == FLEET_K1_KEY_LEN) {
        *valid = true;
        return ESP_OK;
    }
    *valid = false;
    memset(out, 0, FLEET_K1_KEY_LEN);
    /* Treat "not present" as success-with-valid=false so callers can
     * branch on `*valid` rather than juggling two error codes. */
    return (err == ESP_ERR_NVS_NOT_FOUND) ? ESP_OK : err;
}

esp_err_t fleet_get_k2_key(uint8_t out[FLEET_K2_KEY_LEN], bool *valid)
{
    if (!out || !valid) return ESP_ERR_INVALID_ARG;
    size_t len = 0;
    esp_err_t err = config_get_blob(CFG_FLEET_K2_KEY,
                                    out, FLEET_K2_KEY_LEN, &len);
    if (err == ESP_OK && len == FLEET_K2_KEY_LEN) {
        *valid = true;
        return ESP_OK;
    }
    *valid = false;
    memset(out, 0, FLEET_K2_KEY_LEN);
    return (err == ESP_ERR_NVS_NOT_FOUND) ? ESP_OK : err;
}

bool fleet_is_provisioned(void)
{
    uint32_t pan_raw = 0;
    if (config_get_u32(CFG_FLEET_PAN, &pan_raw) != ESP_OK || pan_raw == 0) {
        return false;
    }
    uint8_t k2[FLEET_K2_KEY_LEN];
    bool valid = false;
    if (fleet_get_k2_key(k2, &valid) != ESP_OK || !valid) {
        return false;
    }
    return true;
}

esp_err_t fleet_set(uint32_t id, uint16_t pan, uint16_t short_addr,
                    const uint8_t *k1, size_t k1_len,
                    const uint8_t k2[FLEET_K2_KEY_LEN])
{
    if (pan == 0 || k2 == NULL || short_addr > FLEET_SHORT_ADDR_MAX) {
        return ESP_ERR_INVALID_ARG;
    }

    esp_err_t err = config_set_u32(CFG_FLEET_ID, id);
    if (err != ESP_OK) goto done;
    err = config_set_u32(CFG_FLEET_PAN, (uint32_t)pan);
    if (err != ESP_OK) goto done;
    err = config_set_u32(CFG_FLEET_SHORT_ADDR, (uint32_t)short_addr);
    if (err != ESP_OK) goto done;
    err = config_set_blob(CFG_FLEET_K2_KEY, k2, FLEET_K2_KEY_LEN);
    if (err != ESP_OK) goto done;

    /* K1 is optional — cloud may stage it separately or not at all
     * until the CoJP path is wired up. NULL means "no K1 in this
     * update, clear any stored value so the EFR falls back to the
     * compile-time placeholder." */
    if (k1 != NULL && k1_len == FLEET_K1_KEY_LEN) {
        err = config_set_blob(CFG_FLEET_K1_KEY, k1, FLEET_K1_KEY_LEN);
        if (err != ESP_OK) goto done;
    } else {
        (void)config_erase(CFG_FLEET_K1_KEY);
    }

    ESP_LOGI(TAG, "fleet bound: id=%u pan=0x%04x short=0x%04x K1=%s K2=set",
             (unsigned)id, (unsigned)pan, (unsigned)short_addr,
             (k1 != NULL && k1_len == FLEET_K1_KEY_LEN) ? "set" : "absent");
    tyBusPublish(FLEET_EVENT_UPDATED, NULL, 0);

done:
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "fleet_set failed: %s", esp_err_to_name(err));
    }
    return err;
}

esp_err_t fleet_clear(void)
{
    esp_err_t e1 = config_set_u32(CFG_FLEET_ID, 0);
    esp_err_t e2 = config_set_u32(CFG_FLEET_PAN, 0);
    (void)config_set_u32(CFG_FLEET_SHORT_ADDR, 0);
    esp_err_t e3 = config_erase(CFG_FLEET_K1_KEY);
    esp_err_t e4 = config_erase(CFG_FLEET_K2_KEY);
    ESP_LOGI(TAG, "fleet cleared — back to discovery PAN 0x%04x",
             FLEET_DISCOVERY_PAN);
    tyBusPublish(FLEET_EVENT_UPDATED, NULL, 0);
    if (e1 != ESP_OK) return e1;
    if (e2 != ESP_OK) return e2;
    if (e3 != ESP_OK) return e3;
    return e4;
}
