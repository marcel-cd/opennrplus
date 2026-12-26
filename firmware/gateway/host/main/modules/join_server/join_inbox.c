// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * What pledges and members send to the join server, waiting for the join
 * task: behind the join library's door (<onrp/join/jrc_door.h>), which
 * drops what a stranger sends too often or too much of before it costs
 * any time, and keeps places for the members' answers. Apart from the
 * task's queue (join_server.c), so that nothing from the radio takes a
 * place there. A dropped message is no loss for good: a pledge and a key
 * change both send again.
 */

#include <stdlib.h>
#include <string.h>

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

#include <onrp/join/jrc_door.h>

#include "join_priv.h"
#include "join_registry.h"

static const char *TAG = "join_inbox";

#define SAY_EVERY_US (10 * 1000 * 1000) /* a line about dropped ones, at most */

static struct onrp_jrc_door *s_door;
static SemaphoreHandle_t s_lock; /* s_door */

esp_err_t join_inbox_init(void)
{
	/* The messages are what goes over the radio in the open: PSRAM will do. */
	struct onrp_jrc_door *d = heap_caps_calloc(1, sizeof(*d), MALLOC_CAP_SPIRAM);

	d = d != NULL ? d : calloc(1, sizeof(*d));
	s_lock = xSemaphoreCreateMutex();
	if (d == NULL || s_lock == NULL) {
		return ESP_ERR_NO_MEM;
	}
	s_door = d; /* from now on messages are taken */
	return ESP_OK;
}

uint64_t join_eui64_u64(const uint8_t eui64[8])
{
	uint64_t p = 0;

	for (int i = 0; i < 8; i++) {
		p = (p << 8) | eui64[i];
	}
	return p;
}

void join_eui64_from_u64(uint64_t p, uint8_t eui64[8])
{
	for (int i = 7; i >= 0; i--, p >>= 8) {
		eui64[i] = (uint8_t)p;
	}
}

/* The SLIP receive task's: a stranger must not fill the log either. */
static void dropped(const uint8_t eui64[8], enum onrp_jrc_door_say why)
{
	static uint32_t n;
	static int64_t said_us = -SAY_EVERY_US;
	int64_t now = esp_timer_get_time();
	char e[17];

	n++;
	if (now - said_us < SAY_EVERY_US) {
		return;
	}
	join_eui64_str(eui64, e);
	ESP_LOGW(TAG, "%u join message(s) dropped, the last from %s: %s", (unsigned int)n, e,
		 why == ONRP_JRC_DOOR_TOO_SOON ? "too soon after the one before"
		 : why == ONRP_JRC_DOOR_FULL   ? "others wait"
					       : "not for the join server");
	said_us = now;
	n = 0;
}

void join_inbox_put(const uint8_t via[8], const uint8_t eui64[8], const uint8_t *msg, size_t len)
{
	uint64_t router = via != NULL ? join_eui64_u64(via) : 0U;
	join_registry_entry_t e;
	enum onrp_jrc_door_say say;
	bool member, wake;

	if (s_door == NULL) {
		return; /* not up yet */
	}
	/* A member answers a key change as a member, never through a relay. */
	member = via == NULL && join_registry_find(eui64, &e);
	xSemaphoreTake(s_lock, portMAX_DELAY);
	wake = onrp_jrc_door_waiting(s_door) == 0U;
	say = onrp_jrc_door_put(s_door, router, join_eui64_u64(eui64), member, msg, len,
				(uint32_t)(esp_timer_get_time() / 1000));
	xSemaphoreGive(s_lock);
	if (say != ONRP_JRC_DOOR_TAKEN) {
		dropped(eui64, say);
	} else if (wake) {
		/* The task's queue full: then it does not sleep, and looks here
		 * when it is through with that. */
		join_server_post(JOIN_ITEM_WAKE);
	}
}

bool join_inbox_waiting(void)
{
	bool any;

	xSemaphoreTake(s_lock, portMAX_DELAY);
	any = onrp_jrc_door_waiting(s_door) > 0U;
	xSemaphoreGive(s_lock);
	return any;
}

bool join_inbox_get(item_t *it)
{
	static struct onrp_jrc_door_msg m; /* the join task's */
	bool got;

	xSemaphoreTake(s_lock, portMAX_DELAY);
	got = onrp_jrc_door_get(s_door, &m);
	xSemaphoreGive(s_lock);
	if (got) {
		it->kind = JOIN_ITEM_MSG;
		join_eui64_from_u64(m.peer, it->eui64);
		it->relayed = m.via != 0U;
		join_eui64_from_u64(m.via, it->via);
		it->len = m.len;
		memcpy(it->data, m.data, m.len);
	}
	return got;
}
