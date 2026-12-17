// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* The RGB LED — see led.h. The join's and the link's events come over
 * tybus; the colours are set from the system work queue. */

#include <zephyr/device.h>
#include <zephyr/drivers/led.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include "events.h"
#include "led.h"
#include "node_mac.h"

LOG_MODULE_REGISTER(led, CONFIG_APP_LOG_LEVEL);

#define JOIN_BLINK_MS 500  /* joining: on, off */
#define FLASH_MS      1000 /* joined, associated, ended: the colour this long */
#define PRESS_MS      200  /* a button press: white this long */
#define SEARCH_ON_MS  150  /* searching: a flash … */
#define SEARCH_OFF_MS 850  /* … every second */

enum { RED, GREEN, BLUE };
enum { FLASH_NONE, FLASH_GREEN, FLASH_RED, FLASH_WHITE };

static const struct device *const leds = DEVICE_DT_GET_ANY(pwm_leds);
static uint8_t user[3];
static bool joining, searching, phase;
static uint8_t flash = FLASH_NONE;

static void rgb(uint8_t r, uint8_t g, uint8_t b)
{
	const uint8_t c[3] = {r, g, b};

	if (leds == NULL || !device_is_ready(leds)) {
		return;
	}
	for (uint32_t i = 0; i < 3; i++) {
		(void)led_set_brightness(leds, i, (uint8_t)((c[i] * 100U + 127U) / 255U));
	}
}

static void paint(struct k_work *w);
static K_WORK_DELAYABLE_DEFINE(painter, paint);

static void again(uint32_t ms)
{
	(void)k_work_reschedule(&painter, K_MSEC(ms));
}

static void paint(struct k_work *w)
{
	ARG_UNUSED(w);
	if (searching && node_mac_linked()) {
		searching = false; /* its "up" was lost on the way: the link says so */
	}
	if (joining) {
		phase = !phase;
		rgb(0, 0, phase ? 255 : 0);
		again(JOIN_BLINK_MS);
	} else if (flash != FLASH_NONE) {
		bool white = flash == FLASH_WHITE;

		rgb(flash != FLASH_GREEN ? 255 : 0, flash != FLASH_RED ? 255 : 0, white ? 255 : 0);
		flash = FLASH_NONE;
		phase = false;
		again(white ? PRESS_MS : FLASH_MS);
	} else if (searching) {
		phase = !phase;
		if (phase) {
			rgb(255, 255, 0); /* less green reads as red on the Thingy */
		} else {
			rgb(0, 0, 0);
		}
		again(phase ? SEARCH_ON_MS : SEARCH_OFF_MS);
	} else {
		rgb(user[RED], user[GREEN], user[BLUE]);
	}
}

static void now(void)
{
	(void)k_work_reschedule(&painter, K_NO_WAIT);
}

void led_set_user(uint8_t red, uint8_t green, uint8_t blue)
{
	user[RED] = red;
	user[GREEN] = green;
	user[BLUE] = blue;
	LOG_INF("colour %u %u %u", red, green, blue);
	if (!joining && !searching && !k_work_delayable_is_pending(&painter)) {
		now();
	}
}

static void on_started(const TyBusEvent *e)
{
	ARG_UNUSED(e);
	joining = true;
	now();
}

static void on_joined(const TyBusEvent *e)
{
	ARG_UNUSED(e);
	joining = false;
	flash = FLASH_GREEN;
	now();
}

static void on_ended(const TyBusEvent *e)
{
	ARG_UNUSED(e);
	joining = false;
	flash = FLASH_RED;
	now();
}

static void on_search(const TyBusEvent *e)
{
	ARG_UNUSED(e);
	if (!searching) {
		searching = true;
		if (!joining && !k_work_delayable_is_pending(&painter)) {
			now();
		}
	}
}

static void on_up(const TyBusEvent *e)
{
	ARG_UNUSED(e);
	searching = false;
	if (!joining) {
		flash = FLASH_GREEN;
		now();
	}
}

static void on_off(const TyBusEvent *e)
{
	ARG_UNUSED(e);
	searching = false;
	if (!joining && !k_work_delayable_is_pending(&painter)) {
		now();
	}
}

/* The short press a member sends as an event: seen at once. */
static void on_button(const TyBusEvent *e)
{
	ARG_UNUSED(e);
	if (!joining) {
		flash = FLASH_WHITE;
		now();
	}
}

static const TyBusStateTableRow table[] = {
	/* state, event, cond, entry, next, exit, stop */
	{NULL, APP_EVENT_JOIN_STARTED, NULL, on_started, NULL, NULL, false},
	{NULL, APP_EVENT_JOINED, NULL, on_joined, NULL, NULL, false},
	{NULL, APP_EVENT_JOIN_ENDED, NULL, on_ended, NULL, NULL, false},
	{NULL, APP_EVENT_LINK_SEARCH, NULL, on_search, NULL, NULL, false},
	{NULL, APP_EVENT_LINK_UP, NULL, on_up, NULL, NULL, false},
	{NULL, APP_EVENT_LINK_OFF, NULL, on_off, NULL, NULL, false},
	{NULL, APP_EVENT_BUTTON, NULL, on_button, NULL, NULL, false},
};

static TyBusSubscriber sub = TB_SUBSCRIBER("led", table, TB_ROW_COUNT(table), NULL);

int led_init(void)
{
	if (leds == NULL || !device_is_ready(leds)) {
		LOG_WRN("no RGB LED");
		return -ENODEV;
	}
	tyBusSubscribe(&sub);
	rgb(0, 0, 0);
	return 0;
}
