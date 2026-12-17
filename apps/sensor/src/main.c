// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * sensor — an example node app.
 *
 * A node that joins the network by itself, sends a reading to the
 * backend every minute while it has its link, and shows the link on its
 * LED. The node (<onrp/node.h>) does the rest: radio, search,
 * association, routing, keys, the update.
 * doc/node/guide.org.
 */

#include <errno.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/byteorder.h>

#include <onrp/node.h>
#include <onrp/node_zephyr.h>

LOG_MODULE_REGISTER(app, CONFIG_APP_LOG_LEVEL);

#define REPORT_S 60 /* a reading every minute */

static struct onrp_node node;
static const struct gpio_dt_spec led = GPIO_DT_SPEC_GET(DT_ALIAS(led0), gpios);

static void report(struct k_work *w);
static K_WORK_DELAYABLE_DEFINE(report_work, report);

/* Your reading here: this example sends a count, 4 bytes. On the app's own
 * endpoint its messages reach its backend as they are, on app/<eui64>/up,
 * and the backend's come back on it (doc/cloud/guide.org). */
static void report(struct k_work *w)
{
	static uint32_t count;
	struct onrp_node_status st;
	uint8_t reading[4];

	ARG_UNUSED(w);
	if (onrp_node_status(&node, &st) == 0 && st.linked) {
		sys_put_le32(++count, reading);
		int err = onrp_node_send(&node, ONRP_NODE_BACKEND, ONRP_NODE_ENDPOINT_APP,
					 ONRP_NODE_QOS_0, reading, sizeof(reading));
		LOG_INF("reading %u: %d", count, err);
	}
	(void)k_work_reschedule(&report_work, K_SECONDS(REPORT_S));
}

static void on_link(void *user, enum onrp_node_link state)
{
	ARG_UNUSED(user);
	(void)gpio_pin_set_dt(&led, state == ONRP_NODE_LINK_UP);
	LOG_INF("link %d", state);
}

/* A message for this node from the backend. */
static void on_message(void *user, const struct onrp_node_msg *m)
{
	ARG_UNUSED(user);
	LOG_INF("%u bytes after %d ms over %u hops", (unsigned int)m->len, (int)m->delay_ms,
		m->hops);
}

static const struct onrp_node_hooks hooks = {
	.link = on_link,
	.received = on_message,
};

int main(void)
{
	const struct onrp_node_cfg cfg = {
		.role = ONRP_NODE_ROLE_NODE,
		.hw_model = CONFIG_ONRP_NODE_HW_MODEL,
		/* On mains; a device on a battery says so (true): its parent
		 * then gives it a link that lets it sleep. */
		.power_constrained = false,
		.hooks = &hooks,
	};

	(void)gpio_pin_configure_dt(&led, GPIO_OUTPUT_INACTIVE);
	int err = onrp_node_init(&node, &cfg);

	/* Into its network: a new device joins one first, by itself. */
	err = err ? err : onrp_node_start(&node);
	if (err != 0) {
		LOG_ERR("node: %d", err);
		return err;
	}
	(void)k_work_schedule(&report_work, K_SECONDS(REPORT_S));
	return 0;
}
