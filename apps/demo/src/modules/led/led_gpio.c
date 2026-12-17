// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * One plain LED (devicetree alias led0: the DK's LED 1) for a node
 * without the sensor app (that one has the RGB LED, led.c): blinking
 * while a join runs or the member searches its network, on while its
 * link is up, off otherwise — a node without a network blinks while it
 * looks and is dark in the pause between. The join's and the link's
 * events come over tybus; the LED is set from the system work queue.
 */

#include <errno.h>

#include <zephyr/drivers/gpio.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include "events.h"
#include "led.h"
#include "node_mac.h"

LOG_MODULE_REGISTER(led, CONFIG_APP_LOG_LEVEL);

#define BLINK_MS 500 /* on, off */

#if DT_NODE_EXISTS(DT_ALIAS(led0))

static const struct gpio_dt_spec led = GPIO_DT_SPEC_GET(DT_ALIAS(led0), gpios);
static bool joining, searching, up, lit;

static void paint(struct k_work *w);
static K_WORK_DELAYABLE_DEFINE(painter, paint);

static void paint(struct k_work *w)
{
	ARG_UNUSED(w);
	if (searching && node_mac_linked()) {
		searching = false; /* its "up" was lost on the way: the link says so */
		up = true;
	}
	if (joining || searching) {
		lit = !lit;
		(void)k_work_reschedule(&painter, K_MSEC(BLINK_MS));
	} else {
		lit = up;
	}
	(void)gpio_pin_set_dt(&led, lit ? 1 : 0);
}

static void now(void)
{
	(void)k_work_reschedule(&painter, K_NO_WAIT);
}

static void on_started(const TyBusEvent *e)
{
	ARG_UNUSED(e);
	joining = true;
	now();
}

/* Joined, or ended without: the link says the rest. */
static void on_join_end(const TyBusEvent *e)
{
	ARG_UNUSED(e);
	joining = false;
	now();
}

static void on_search(const TyBusEvent *e)
{
	ARG_UNUSED(e);
	searching = true;
	up = false;
	now();
}

static void on_up(const TyBusEvent *e)
{
	ARG_UNUSED(e);
	searching = false;
	up = true;
	now();
}

static void on_off(const TyBusEvent *e)
{
	ARG_UNUSED(e);
	searching = false;
	up = false;
	now();
}

static const TyBusStateTableRow table[] = {
	/* state, event, cond, entry, next, exit, stop */
	{NULL, APP_EVENT_JOIN_STARTED, NULL, on_started, NULL, NULL, false},
	{NULL, APP_EVENT_JOINED, NULL, on_join_end, NULL, NULL, false},
	{NULL, APP_EVENT_JOIN_ENDED, NULL, on_join_end, NULL, NULL, false},
	{NULL, APP_EVENT_LINK_SEARCH, NULL, on_search, NULL, NULL, false},
	{NULL, APP_EVENT_LINK_UP, NULL, on_up, NULL, NULL, false},
	{NULL, APP_EVENT_LINK_OFF, NULL, on_off, NULL, NULL, false},
};

static TyBusSubscriber sub = TB_SUBSCRIBER("led", table, TB_ROW_COUNT(table), NULL);

int led_init(void)
{
	int err = gpio_is_ready_dt(&led) ? gpio_pin_configure_dt(&led, GPIO_OUTPUT_INACTIVE)
					 : -ENODEV;

	if (err) {
		LOG_WRN("no LED (%d)", err);
		return err;
	}
	tyBusSubscribe(&sub);
	return 0;
}

#else

int led_init(void)
{
	return -ENODEV;
}

#endif
