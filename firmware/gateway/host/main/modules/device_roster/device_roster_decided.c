// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * The roster's nodes the cloud decided on (plan 3.4d1): Known, approved,
 * blocked. In RAM under a mutex (the MQTT task writes, the join task
 * reads) and in NVS (CFG_ROSTER_DECIDED), so a Known node gets in after
 * a reboot without the cloud too.
 */

#include <string.h>

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

#include "config/config.h"
#include "config/config_keys.h"
#include "device_roster_priv.h"

static const char *TAG = "device_roster";

static struct roster_decided_list s_dec;
static SemaphoreHandle_t s_lock;

static size_t blob_len(const struct roster_decided_list *d)
{
	return sizeof(d->count) + (size_t)d->count * sizeof(d->e[0]);
}

void roster_decided_init(void)
{
	size_t len = 0;

	s_lock = xSemaphoreCreateMutex();
	configASSERT(s_lock != NULL);
	if (config_get_blob(CFG_ROSTER_DECIDED, &s_dec, sizeof(s_dec), &len) != ESP_OK ||
	    len < sizeof(s_dec.count) || s_dec.count > DEVICE_ROSTER_DECIDED_MAX ||
	    len != blob_len(&s_dec)) {
		memset(&s_dec, 0, sizeof(s_dec));
	}
	if (s_dec.count != 0U) {
		ESP_LOGI(TAG, "%u node(s) the cloud decided on, from NVS", s_dec.count);
	}
}

bool roster_decided_set(const struct roster_decided_list *dec)
{
	xSemaphoreTake(s_lock, portMAX_DELAY);
	bool changed = dec->count != s_dec.count ||
		       memcmp(dec->e, s_dec.e, (size_t)dec->count * sizeof(dec->e[0])) != 0;

	if (changed) {
		s_dec = *dec;
	}
	xSemaphoreGive(s_lock);
	if (changed) {
		esp_err_t err = config_set_blob(CFG_ROSTER_DECIDED, dec, blob_len(dec));

		if (err != ESP_OK) {
			ESP_LOGW(TAG, "decided-on nodes not stored: %s", esp_err_to_name(err));
		}
	}
	return changed;
}

void roster_decided_clear(void)
{
	xSemaphoreTake(s_lock, portMAX_DELAY);
	memset(&s_dec, 0, sizeof(s_dec));
	xSemaphoreGive(s_lock);
	(void)config_erase(CFG_ROSTER_DECIDED);
}

bool device_roster_decision(const uint8_t eui64[8], device_roster_decision_t *out)
{
	bool found = false;

	if (s_lock == NULL) {
		return false;
	}
	xSemaphoreTake(s_lock, portMAX_DELAY);
	for (uint16_t i = 0; i < s_dec.count && !found; i++) {
		const struct roster_decided *d = &s_dec.e[i];

		if (memcmp(d->eui64, eui64, 8) == 0) {
			out->state = d->state;
			out->has_fp = d->has_fp != 0U;
			memcpy(out->fp, d->fp, sizeof(out->fp));
			found = true;
		}
	}
	xSemaphoreGive(s_lock);
	return found;
}
