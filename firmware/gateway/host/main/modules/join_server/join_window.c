// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * The two ways joining opens at this gateway (doc/architecture.org J2):
 *   - Local: the gateway's button or `join open`, for a time, for one
 *     unknown node, admitted at once; a Known node does not use it up;
 *   - Remote (plan 3.4d2): the operator, from the cloud (JoinCommand),
 *     for a time or until closed; an unknown node waits as pending.
 * Joining is open while either is. The radio announces it (`!J`, plan
 * 4.9) for the longer of the two and closes by itself; the join task
 * closes each one here when its time is up (join_window_tick). Each
 * change goes to the log and as JOIN_EVENT_WINDOW (the gateway's status
 * goes out at once).
 */

#include <stdint.h>

#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"

#include "bus/events.h"
#include "bus/tybus.h"
#include "join_log.h"
#include "join_priv.h"
#include "join_server.h"
#include "modules/net_config/net_config.h"
#include "modules/slip_bridge/slip_bridge.h"

static const char *TAG = "join_window";

#define UNTIL_CLOSED INT64_MAX
#define N_WIN        2 /* [0] Local, [1] Remote */

static const char *const NAME[N_WIN] = {"Local", "Remote"};

static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;
static int64_t s_until_us[N_WIN]; /* 0: closed */

static int win(join_how_t how)
{
	return how == JOIN_HOW_REMOTE ? 1 : 0;
}

static join_how_t how_of(int w)
{
	return w == 1 ? JOIN_HOW_REMOTE : JOIN_HOW_LOCAL;
}

/* Under the lock. */
static uint32_t left_of(int w, int64_t now)
{
	int64_t until = s_until_us[w];

	if (until == 0 || now >= until) {
		return 0U;
	}
	if (until == UNTIL_CLOSED) {
		return JOIN_WINDOW_UNTIL_CLOSED;
	}
	return (uint32_t)((until - now + 999999) / 1000000);
}

uint32_t join_window_left_how(join_how_t how)
{
	taskENTER_CRITICAL(&s_mux);
	uint32_t left = left_of(win(how), esp_timer_get_time());
	taskEXIT_CRITICAL(&s_mux);
	return left;
}

uint32_t join_window_left_s(void)
{
	uint32_t l = join_window_left_how(JOIN_HOW_LOCAL);
	uint32_t r = join_window_left_how(JOIN_HOW_REMOTE);

	return l > r ? l : r;
}

bool join_window_is_open(void)
{
	return join_window_left_s() != 0U;
}

uint32_t join_window_next_s(void)
{
	uint32_t next = 0U;

	for (int w = 0; w < N_WIN; w++) {
		uint32_t left = join_window_left_how(how_of(w));

		if (left != 0U && left != JOIN_WINDOW_UNTIL_CLOSED && (next == 0U || left < next)) {
			next = left;
		}
	}
	return next;
}

/* `!J` with the longer of the two, and the news for the status. */
static void changed(void)
{
	(void)slip_bridge_send_join(join_window_left_s());
	tyBusPublish(JOIN_EVENT_WINDOW, NULL, 0);
}

void join_window_open(join_how_t how, uint32_t seconds)
{
	int w = win(how);

	taskENTER_CRITICAL(&s_mux);
	s_until_us[w] = seconds == JOIN_WINDOW_UNTIL_CLOSED
				? UNTIL_CLOSED
				: esp_timer_get_time() + (int64_t)seconds * 1000000;
	taskEXIT_CRITICAL(&s_mux);
	join_log_window(true, (uint8_t)how, seconds);
	if (seconds == JOIN_WINDOW_UNTIL_CLOSED) {
		ESP_LOGI(TAG, "joining open until closed (%s)", NAME[w]);
	} else {
		ESP_LOGI(TAG, "joining open for %u s (%s)%s", (unsigned int)seconds, NAME[w],
			 w == 0 ? ", one node" : "");
	}
	changed();
}

/* Close; true if it was open. */
static bool shut(int w)
{
	taskENTER_CRITICAL(&s_mux);
	bool was = s_until_us[w] != 0;

	s_until_us[w] = 0;
	taskEXIT_CRITICAL(&s_mux);
	return was;
}

void join_window_close(join_how_t how)
{
	int w = win(how);

	if (shut(w)) {
		join_log_window(false, (uint8_t)how, 0U);
		ESP_LOGI(TAG, "joining closed (%s)", NAME[w]);
		changed();
	}
}

void join_window_tick(void)
{
	int64_t now = esp_timer_get_time();

	for (int w = 0; w < N_WIN; w++) {
		taskENTER_CRITICAL(&s_mux);
		bool over = s_until_us[w] != 0 && now >= s_until_us[w];
		taskEXIT_CRITICAL(&s_mux);
		if (over) {
			join_window_close(how_of(w));
		}
	}
}

bool join_window_take(void)
{
	taskENTER_CRITICAL(&s_mux);
	bool open = left_of(0, esp_timer_get_time()) != 0U;

	if (open) {
		s_until_us[0] = 0;
	}
	taskEXIT_CRITICAL(&s_mux);
	if (open) {
		/* used up: no more pledges for it (its join link stays); the
		 * Remote window, if open, still announces joining */
		join_log_window(false, JOIN_HOW_LOCAL, 0U);
		ESP_LOGI(TAG, "joining closed (Local, used up)");
		changed();
	}
	return open;
}

/* The join server's API for them (join_server.h). */

void join_server_open(uint32_t seconds)
{
	struct onrp_mac_cfg c;

	if (seconds == 0U) {
		net_config_cfg(&c);
		seconds = c.join.window_s;
	}
	join_window_open(JOIN_HOW_LOCAL, seconds);
	join_server_post(JOIN_ITEM_WAKE); /* for the window's timer */
}

void join_server_close(void)
{
	join_window_close(JOIN_HOW_LOCAL);
	join_window_close(JOIN_HOW_REMOTE);
}

void join_server_remote(uint32_t seconds)
{
	if (seconds == 0U) {
		join_window_close(JOIN_HOW_REMOTE);
		return;
	}
	join_window_open(JOIN_HOW_REMOTE, seconds);
	join_server_post(JOIN_ITEM_WAKE);
}

void join_server_joining(uint32_t *left_s, uint8_t *how)
{
	uint32_t remote = join_window_left_how(JOIN_HOW_REMOTE);

	*left_s = remote != 0U ? remote : join_window_left_how(JOIN_HOW_LOCAL);
	*how = *left_s == 0U ? 0U : remote != 0U ? JOIN_HOW_REMOTE : JOIN_HOW_LOCAL;
}
