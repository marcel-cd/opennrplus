// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The gateway's button (J2 Local): a press opens joining for
 * one node for join.window_s, as `join open` does. The interrupt only
 * queues the press (join_server_post_from_isr()); the join task checks
 * that the button is still down (join_button_press()) and opens the
 * window. Presses closer than DEBOUNCE_US to the last one are contact
 * bounce.
 * From the press on a timer reads the button until it is let go
 * (button_press.h). Let go soon: BUTTON_EVENT_SHORT; while an action
 * waits on the setup page, that page counts the presses, and opens the
 * window if it stays at one. Held for 3 seconds: BUTTON_EVENT_HELD — the setup
 * page opens, the window the press opened closes (join_events.c). Until
 * it is let go no other press counts: contacts bounce then, too.
 * CONFIG_ONRP_GW_JOIN_BUTTON_GPIO (Olimex ESP32-POE-WROVER: BUT1, GPIO34,
 * input only, pull-up on the board, low while pressed); -1: none.
 */

#include "sdkconfig.h"

#include <stdatomic.h>

#include "driver/gpio.h"
#include "esp_log.h"
#include "esp_timer.h"

#include "bus/events.h"
#include "bus/tybus.h"
#include "button_press.h"
#include "join_priv.h"

#define DEBOUNCE_US 100000 /* several presses in a row count, each (page_confirm.h) */

#if CONFIG_ONRP_GW_JOIN_BUTTON_GPIO >= 0

#define PIN ((gpio_num_t)CONFIG_ONRP_GW_JOIN_BUTTON_GPIO)

static const char *TAG = "join_button";
static int64_t s_last_us;
static esp_timer_handle_t s_timer;
static button_press_t s_press; /* the join task's before s_watched, then the timer's */
static atomic_bool s_watched;  /* a press is under way */

static void on_edge(void *arg)
{
	int64_t now = esp_timer_get_time();

	(void)arg;
	if (now - s_last_us >= DEBOUNCE_US) {
		s_last_us = now;
		join_server_post_from_isr(JOIN_ITEM_BUTTON);
	}
}

static bool is_down(void)
{
	return gpio_get_level(PIN) == 0;
}

static void on_sample(void *arg)
{
	button_news_t news = button_press_sample(&s_press, is_down(), esp_timer_get_time());

	(void)arg;
	if (news == BUTTON_HELD) {
		ESP_LOGI(TAG, "the gateway's button, held");
		tyBusPublish(BUTTON_EVENT_HELD, NULL, 0);
	} else if (news != BUTTON_STILL) {
		/* Stopped before the next press may start it again. */
		(void)esp_timer_stop(s_timer);
		atomic_store(&s_watched, false);
		if (news == BUTTON_SHORT) {
			tyBusPublish(BUTTON_EVENT_SHORT, NULL, 0);
		}
	}
}

bool join_button_press(void)
{
	if (s_timer == NULL || atomic_load(&s_watched) || !is_down()) {
		return false;
	}
	button_press_begin(&s_press, esp_timer_get_time());
	atomic_store(&s_watched, true);
	if (esp_timer_start_periodic(s_timer, BUTTON_SAMPLE_US) != ESP_OK) {
		atomic_store(&s_watched, false); /* a press all the same: it opens joining */
	}
	return true;
}

esp_err_t join_button_init(void)
{
	const esp_timer_create_args_t args = {.callback = &on_sample, .name = "button"};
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
		err = esp_timer_create(&args, &s_timer);
	}
	if (err == ESP_OK) {
		err = gpio_isr_handler_add(PIN, on_edge, NULL);
	}
	if (err == ESP_OK) {
		ESP_LOGI(TAG, "join button on GPIO%d (%s)", (int)PIN,
			 is_down() ? "held now" : "released");
	}
	return err;
}

#else

esp_err_t join_button_init(void)
{
	return ESP_OK;
}

bool join_button_press(void)
{
	return false;
}

#endif
