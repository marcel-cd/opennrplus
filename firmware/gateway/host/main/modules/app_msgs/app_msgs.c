// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* The nodes' app messages, kept for the page — see app_msgs.h. A ring of
 * the last APP_MSGS_LAST and a table of each node's last (full: the one
 * heard longest ago goes), both in PSRAM under one lock. */

#include "app_msgs.h"

#include <string.h>
#include <time.h>

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

#include "time_sync/time_sync.h"

static const char *TAG = "app_msgs";

typedef struct {
	bool used;
	uint8_t eui64[8];
	int64_t up_ms, wall_s;
	uint16_t len;
	uint8_t head[APP_MSGS_HEAD];
} last_t;

static app_msgs_msg_t *s_ring; /* APP_MSGS_LAST */
static last_t *s_last;         /* APP_MSGS_NODES */
static unsigned int s_next, s_count;
static SemaphoreHandle_t s_lock;

esp_err_t app_msgs_init(void)
{
	s_lock = xSemaphoreCreateMutex();
	s_ring = heap_caps_calloc(APP_MSGS_LAST, sizeof(*s_ring), MALLOC_CAP_SPIRAM);
	s_last = heap_caps_calloc(APP_MSGS_NODES, sizeof(*s_last), MALLOC_CAP_SPIRAM);
	if (s_lock == NULL || s_ring == NULL || s_last == NULL) {
		heap_caps_free(s_ring);
		heap_caps_free(s_last);
		s_ring = NULL;
		s_last = NULL;
		ESP_LOGW(TAG, "no PSRAM for the app messages: the page shows none");
		return s_lock == NULL ? ESP_ERR_NO_MEM : ESP_OK;
	}
	ESP_LOGI(TAG, "the last %u app messages and each node's last kept (%u octets of PSRAM)",
		 APP_MSGS_LAST,
		 (unsigned)(APP_MSGS_LAST * sizeof(*s_ring) + APP_MSGS_NODES * sizeof(*s_last)));
	return ESP_OK;
}

/* Under the lock: the node's entry, or the one to take for it. */
static last_t *last_of(const uint8_t eui64[8])
{
	last_t *oldest = &s_last[0];

	for (unsigned int i = 0; i < APP_MSGS_NODES; i++) {
		if (s_last[i].used && memcmp(s_last[i].eui64, eui64, 8) == 0) {
			return &s_last[i];
		}
		if (!s_last[i].used) {
			return &s_last[i];
		}
		if (s_last[i].up_ms < oldest->up_ms) {
			oldest = &s_last[i];
		}
	}
	return oldest;
}

void app_msgs_note(const uint8_t eui64[8], const uint8_t *data, size_t len)
{
	int64_t up_ms = esp_timer_get_time() / 1000;
	int64_t wall_s = time_sync_is_synced() ? (int64_t)time(NULL) : 0;

	if (s_ring == NULL) {
		return;
	}
	xSemaphoreTake(s_lock, portMAX_DELAY);
	app_msgs_msg_t *m = &s_ring[s_next];
	last_t *l = last_of(eui64);

	memcpy(m->eui64, eui64, 8);
	m->up_ms = up_ms;
	m->wall_s = wall_s;
	m->len = (uint16_t)(len > UINT16_MAX ? UINT16_MAX : len);
	m->kept = (uint16_t)(len < APP_MSGS_KEPT ? len : APP_MSGS_KEPT);
	memcpy(m->data, data, m->kept);
	s_next = (s_next + 1U) % APP_MSGS_LAST;
	s_count = s_count < APP_MSGS_LAST ? s_count + 1U : s_count;

	*l = (last_t){.used = true, .up_ms = up_ms, .wall_s = wall_s, .len = m->len};
	memcpy(l->eui64, eui64, 8);
	memcpy(l->head, data, len < APP_MSGS_HEAD ? len : APP_MSGS_HEAD);
	xSemaphoreGive(s_lock);
}

bool app_msgs_last(const uint8_t eui64[8], app_msgs_msg_t *out)
{
	bool found = false;

	if (s_last == NULL) {
		return false;
	}
	xSemaphoreTake(s_lock, portMAX_DELAY);
	for (unsigned int i = 0; !found && i < APP_MSGS_NODES; i++) {
		const last_t *l = &s_last[i];

		if (l->used && memcmp(l->eui64, eui64, 8) == 0) {
			*out = (app_msgs_msg_t){.up_ms = l->up_ms, .wall_s = l->wall_s, .len = l->len,
						.kept = l->len < APP_MSGS_HEAD ? l->len : APP_MSGS_HEAD};
			memcpy(out->eui64, l->eui64, 8);
			memcpy(out->data, l->head, out->kept);
			found = true;
		}
	}
	xSemaphoreGive(s_lock);
	return found;
}

void app_msgs_iter(app_msgs_visit_fn visit, void *user)
{
	static app_msgs_msg_t m; /* one reader at a time: the page's */
	unsigned int count;

	if (s_ring == NULL) {
		return;
	}
	xSemaphoreTake(s_lock, portMAX_DELAY);
	count = s_count;
	xSemaphoreGive(s_lock);
	for (unsigned int i = 0; i < count; i++) {
		bool ok;

		xSemaphoreTake(s_lock, portMAX_DELAY);
		/* The oldest is s_count back from the next; newer ones may have
		 * come meanwhile: the walk counts from the newest end. */
		ok = i < s_count;
		if (ok) {
			m = s_ring[(s_next + APP_MSGS_LAST - count + i) % APP_MSGS_LAST];
		}
		xSemaphoreGive(s_lock);
		if (!ok || !visit(&m, user)) {
			return;
		}
	}
}
