// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * The button (devicetree alias sw0):
 *   - not a member: a press is the node's join intent (doc/architecture.org
 *     J2, Local) — a join starts at once, the pauses of the node's own
 *     looking from their first again (join_auto.h);
 *   - a member: a short press is the user's (APP_EVENT_BUTTON, the sensor
 *     app sends it as an event, plan 5.3); held HOLD_MS, a join starts
 *     (to join again, or elsewhere).
 * Debounced: the pin must still be in its new state 50 ms after the
 * edge. Only in builds with CONFIG_ONRP_NODE_JOIN — the measurement
 * builds have no GPIO interrupt.
 */

#include <errno.h>

#include <zephyr/drivers/gpio.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include <onrp/node_join.h>

#include "events.h"
#include "join_auto.h"
#include "join_button.h"
#include "node_mac.h"

LOG_MODULE_REGISTER(join_button, CONFIG_APP_LOG_LEVEL);

#define DEBOUNCE_MS 50
#define HOLD_MS     3000 /* a member's press that starts a join */

#if DT_NODE_EXISTS(DT_ALIAS(sw0))

static const struct gpio_dt_spec button = GPIO_DT_SPEC_GET(DT_ALIAS(sw0), gpios);
static struct gpio_callback cb;
static bool down; /* a debounced press, not yet released or held */

static void join(void)
{
	int err = join_auto_now();

	LOG_INF("button: %s", err == 0 ? "join" : err == -EALREADY ? "a join runs already"
								  : "no join now");
}

static bool member(void)
{
	struct onrp_node_join_info i;

	onrp_node_join_info(node_mac_node(), &i);
	return i.joined;
}

static void held(struct k_work *w)
{
	ARG_UNUSED(w);
	if (down && gpio_pin_get_dt(&button) == 1) {
		down = false;
		join();
	}
}

static K_WORK_DELAYABLE_DEFINE(hold, held);

static void settled(struct k_work *w)
{
	ARG_UNUSED(w);
	bool pressed = gpio_pin_get_dt(&button) == 1;

	if (pressed && !down) {
		if (!member()) {
			join();
			return;
		}
		down = true;
		(void)k_work_reschedule(&hold, K_MSEC(HOLD_MS - DEBOUNCE_MS));
	} else if (!pressed && down) {
		down = false;
		(void)k_work_cancel_delayable(&hold);
		LOG_INF("button: pressed");
		tyBusPublish(APP_EVENT_BUTTON, NULL, 0);
	}
}

static K_WORK_DELAYABLE_DEFINE(debounce, settled);

static void on_edge(const struct device *dev, struct gpio_callback *c, uint32_t pins)
{
	ARG_UNUSED(dev);
	ARG_UNUSED(c);
	ARG_UNUSED(pins);
	(void)k_work_reschedule(&debounce, K_MSEC(DEBOUNCE_MS));
}

int join_button_init(void)
{
	int err = gpio_is_ready_dt(&button) ? 0 : -ENODEV;

	if (err == 0) {
		err = gpio_pin_configure_dt(&button, GPIO_INPUT);
	}
	if (err == 0) {
		err = gpio_pin_interrupt_configure_dt(&button, GPIO_INT_EDGE_BOTH);
	}
	if (err == 0) {
		gpio_init_callback(&cb, on_edge, BIT(button.pin));
		err = gpio_add_callback_dt(&button, &cb);
	}
	if (err) {
		LOG_WRN("button not available (%d): 'join start'", err);
	}
	return err;
}

#else

int join_button_init(void)
{
	return -ENODEV;
}

#endif
