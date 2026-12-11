// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * The gateway's button (plan 4.9, J2 Local): a press opens joining for
 * one node for join.window_s, as `join open` does. The interrupt only
 * queues the press (join_server_post_from_isr()); the join task checks
 * that the button is still held and opens the window. Presses closer
 * than DEBOUNCE_US to the last one are contact bounce.
 * Held for HOLD_US, the button means the setup page instead: the join
 * task starts a timer at the press (join_button_watch_hold()); if the
 * button is still down when it ends, BUTTON_EVENT_HELD goes on the bus
 * — the setup page opens, the window the press opened closes
 * (join_events.c).
 * CONFIG_ONRP_GW_JOIN_BUTTON_GPIO (Olimex ESP32-POE-WROVER: BUT1, GPIO34,
 * input only, pull-up on the board, low while pressed); -1: none.
 */

#include "sdkconfig.h"

#include "driver/gpio.h"
#include "esp_log.h"
#include "esp_timer.h"

#include "bus/events.h"
#include "bus/tybus.h"
#include "join_priv.h"

#define DEBOUNCE_US 300000
#define HOLD_US     3000000

#if CONFIG_ONRP_GW_JOIN_BUTTON_GPIO >= 0

#define PIN ((gpio_num_t)CONFIG_ONRP_GW_JOIN_BUTTON_GPIO)

static const char *TAG = "join_button";
static int64_t s_last_us;
static esp_timer_handle_t s_hold;

static void on_edge(void *arg)
{
	int64_t now = esp_timer_get_time();

	(void)arg;
	if (now - s_last_us >= DEBOUNCE_US) {
		s_last_us = now;
		join_server_post_from_isr(JOIN_ITEM_BUTTON);
	}
}

/* HOLD_US after a press (a release and a new press started the time
 * again): still down is held. */
static void on_hold(void *arg)
{
	(void)arg;
	if (gpio_get_level(PIN) == 0) {
		ESP_LOGI(TAG, "the gateway's button, held");
		tyBusPublish(BUTTON_EVENT_HELD, NULL, 0);
	}
}

void join_button_watch_hold(void)
{
	if (s_hold != NULL) {
		(void)esp_timer_stop(s_hold); /* not running: an error to ignore */
		(void)esp_timer_start_once(s_hold, HOLD_US);
	}
}

esp_err_t join_button_init(void)
{
	const esp_timer_create_args_t hold = {.callback = &on_hold, .name = "button_hold"};
	const gpio_config_t io = {
		.pin_bit_mask = 1ULL << PIN,
		.mode = GPIO_MODE_INPUT,
		.pull_up_en = GPIO_PULLUP_DISABLE, /* GPIO34..39 have none; the board's */
		.pull_down_en = GPIO_PULLDOWN_DISABLE,
		.intr_type = GPIO_INTR_NEGEDGE,
	};
	esp_err_t err = gpio_config(&io);

	if (err == ESP_OK) {
		err = gpio_install_isr_service(0);
		err = err == ESP_ERR_INVALID_STATE ? ESP_OK : err; /* installed already */
	}
	if (err == ESP_OK) {
		err = esp_timer_create(&hold, &s_hold);
	}
	if (err == ESP_OK) {
		err = gpio_isr_handler_add(PIN, on_edge, NULL);
	}
	if (err == ESP_OK) {
		ESP_LOGI(TAG, "join button on GPIO%d (%s)", (int)PIN,
			 gpio_get_level(PIN) == 0 ? "held now" : "released");
	}
	return err;
}

bool join_button_pressed(void)
{
	return gpio_get_level(PIN) == 0;
}

#else

esp_err_t join_button_init(void)
{
	return ESP_OK;
}

bool join_button_pressed(void)
{
	return false;
}

void join_button_watch_hold(void)
{
}

#endif
