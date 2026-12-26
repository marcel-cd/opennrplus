// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* join_log — see join_log.h. One NVS blob: the head, then the ring. */

#include "join_log.h"

#include <string.h>
#include <time.h>

#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "nvs.h"

#include "join_report.h"
#include "time_sync/time_sync.h"

static const char *TAG = "join_log";

#define NS  "join"
#define KEY "log"

static struct {
	uint32_t count; /* entries ever written */
	join_log_entry_t e[JOIN_LOG_MAX];
} s_log;
static SemaphoreHandle_t s_lock;
static nvs_handle_t s_nvs;

esp_err_t join_log_init(void)
{
	size_t len = sizeof(s_log);
	esp_err_t err;

	s_lock = xSemaphoreCreateMutex();
	if (s_lock == NULL) {
		return ESP_ERR_NO_MEM;
	}
	err = nvs_open(NS, NVS_READWRITE, &s_nvs);
	if (err != ESP_OK) {
		return err;
	}
	if (nvs_get_blob(s_nvs, KEY, &s_log, &len) != ESP_OK || len != sizeof(s_log)) {
		memset(&s_log, 0, sizeof(s_log));
	}
	ESP_LOGI(TAG, "%u entries so far", (unsigned int)s_log.count);
	return ESP_OK;
}

static void add(join_log_event_t ev, const uint8_t eui64[8], int detail, uint8_t how)
{
	join_log_entry_t e = {.event = (uint8_t)ev, .how = how, .detail = (int16_t)detail};
	time_t now = time(NULL);

	e.t = time_sync_is_synced() ? (uint32_t)now : (uint32_t)(esp_timer_get_time() / 1000000);
	if (eui64 != NULL) {
		memcpy(e.eui64, eui64, 8);
	}
	xSemaphoreTake(s_lock, portMAX_DELAY);
	uint32_t seq = s_log.count;

	s_log.e[seq % JOIN_LOG_MAX] = e;
	s_log.count++;
	esp_err_t err = nvs_set_blob(s_nvs, KEY, &s_log, sizeof(s_log));

	if (err == ESP_OK) {
		err = nvs_commit(s_nvs);
	}
	xSemaphoreGive(s_lock);
	if (err != ESP_OK) {
		ESP_LOGW(TAG, "not stored: %s", esp_err_to_name(err));
	}
	join_report_log(&e, seq);
}

void join_log_add(join_log_event_t ev, const uint8_t eui64[8], int detail)
{
	add(ev, eui64, detail, 0U);
}

void join_log_window(bool open, uint8_t how, uint32_t seconds)
{
	/* the record's detail is 16 bits: a longer window is "until closed" */
	int detail = !open ? 0 : seconds <= (uint32_t)INT16_MAX ? (int)seconds : -1;

	add(open ? JOIN_LOG_WINDOW_OPEN : JOIN_LOG_WINDOW_CLOSED, NULL, detail, how);
}

void join_log_clear(void)
{
	xSemaphoreTake(s_lock, portMAX_DELAY);
	memset(s_log.e, 0, sizeof(s_log.e));
	esp_err_t err = nvs_set_blob(s_nvs, KEY, &s_log, sizeof(s_log));

	if (err == ESP_OK) {
		err = nvs_commit(s_nvs);
	}
	xSemaphoreGive(s_lock);
	if (err != ESP_OK) {
		ESP_LOGW(TAG, "not stored: %s", esp_err_to_name(err));
	}
}

void join_log_iter(bool (*visit)(const join_log_entry_t *e, uint32_t seq, void *user), void *user)
{
	xSemaphoreTake(s_lock, portMAX_DELAY);
	uint32_t count = s_log.count;
	uint32_t first = count > JOIN_LOG_MAX ? count - JOIN_LOG_MAX : 0U;
	xSemaphoreGive(s_lock);

	for (uint32_t i = first; i < count; i++) {
		join_log_entry_t e;

		xSemaphoreTake(s_lock, portMAX_DELAY);
		e = s_log.e[i % JOIN_LOG_MAX];
		xSemaphoreGive(s_lock);
		/* event 0: cleared (join_log_clear()) */
		if (e.event != 0U && !visit(&e, i, user)) {
			return;
		}
	}
}

const char *join_log_event_str(uint8_t event)
{
	static const char *const names[] = {"?",       "admitted",     "rejoined",
					    "pending", "refused",      "EDHOC failed",
					    "removed", "window open", "window closed"};

	return event < sizeof(names) / sizeof(names[0]) ? names[event] : "?";
}

const char *join_log_why_str(int why)
{
	static const char *const names[] = {"?",          "another key", "joining closed",
					    "registry full", "no network", "blocked",
					    "removed at the gateway"};

	return why > 0 && why < (int)(sizeof(names) / sizeof(names[0])) ? names[why] : "?";
}
