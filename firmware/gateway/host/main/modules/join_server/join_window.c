// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * The Local window (doc/architecture.md J2): joining open at this
 * gateway for a time, for one unknown node; a Known one (plan 3.4d1)
 * does not use it up. The radio announces joining only while it is open
 * (`!J`, plan 4.9) and closes by itself when the time is up; the join
 * task closes it here (join_window_tick).
 */

#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"

#include "join_log.h"
#include "join_priv.h"
#include "modules/slip_bridge/slip_bridge.h"

static const char *TAG = "join_window";

static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;
static int64_t s_until_us; /* 0: closed */

void join_window_open(uint32_t seconds)
{
	taskENTER_CRITICAL(&s_mux);
	s_until_us = esp_timer_get_time() + (int64_t)seconds * 1000000;
	taskEXIT_CRITICAL(&s_mux);
	join_log_add(JOIN_LOG_WINDOW_OPEN, NULL, (int)seconds);
	ESP_LOGI(TAG, "joining open for %u s, one node (Local)", (unsigned int)seconds);
	(void)slip_bridge_send_join(seconds); /* the beacons announce it (4.9) */
}

/* Close; true if it was open. */
static bool shut(void)
{
	taskENTER_CRITICAL(&s_mux);
	bool was = s_until_us != 0;

	s_until_us = 0;
	taskEXIT_CRITICAL(&s_mux);
	return was;
}

void join_window_close(void)
{
	if (shut()) {
		join_log_add(JOIN_LOG_WINDOW_CLOSED, NULL, 0);
		ESP_LOGI(TAG, "joining closed");
		(void)slip_bridge_send_join(0);
	}
}

uint32_t join_window_left_s(void)
{
	taskENTER_CRITICAL(&s_mux);
	int64_t left = s_until_us - esp_timer_get_time();
	bool open = s_until_us != 0;
	taskEXIT_CRITICAL(&s_mux);
	return open && left > 0 ? (uint32_t)((left + 999999) / 1000000) : 0U;
}

bool join_window_is_open(void)
{
	taskENTER_CRITICAL(&s_mux);
	bool open = s_until_us != 0 && esp_timer_get_time() < s_until_us;
	taskEXIT_CRITICAL(&s_mux);
	return open;
}

void join_window_tick(void)
{
	taskENTER_CRITICAL(&s_mux);
	bool over = s_until_us != 0 && esp_timer_get_time() >= s_until_us;
	taskEXIT_CRITICAL(&s_mux);
	if (over) {
		join_window_close();
	}
}

bool join_window_take(void)
{
	taskENTER_CRITICAL(&s_mux);
	bool open = s_until_us != 0 && esp_timer_get_time() < s_until_us;

	if (open) {
		s_until_us = 0;
	}
	taskEXIT_CRITICAL(&s_mux);
	if (open) {
		(void)slip_bridge_send_join(0); /* used up: no more pledges (its join link stays) */
	}
	return open;
}
