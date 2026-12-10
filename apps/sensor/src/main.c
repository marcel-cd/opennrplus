// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * sensor — an example node app.
 *
 * A member that joins the network by itself, sends a reading to the
 * backend every minute while it has its link, and shows the link on its
 * LED. The node (<onrp/node.h>) does the rest: radio, search,
 * association, routing, keys, the update.
 * doc/developer/node.org.
 */

#include <errno.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/byteorder.h>

#include <onrp/cvg/ep.h>
#include <onrp/node.h>
#include <onrp/node_join.h>
#include <onrp/node_zephyr.h>

LOG_MODULE_REGISTER(app, CONFIG_APP_LOG_LEVEL);

#define REPORT_S 60 /* a reading every minute */
#define RETRY_S  60 /* a join that found no network: again after this */

static struct onrp_node node;
static const struct gpio_dt_spec led = GPIO_DT_SPEC_GET(DT_ALIAS(led0), gpios);

/* The app's own endpoint: its messages reach its backend as they are, on
 * app/<eui64>/up, and the backend's come back on it (doc/cloud/app-messages.org).
 * Its QoS 1 partner too: without it, a message the backend sends with QoS 1
 * never arrives. */
static const struct onrp_node_ep eps[] = {{.ep = ONRP_CVG_EP_APP, .ep_q1 = ONRP_CVG_EP_APP_Q1}};

static void start_or_join(struct k_work *w);
static void report(struct k_work *w);
static K_WORK_DELAYABLE_DEFINE(retry_work, start_or_join);
static K_WORK_DELAYABLE_DEFINE(report_work, report);

/* A member of a network starts with its stored keys; a new device joins. */
static void start_or_join(struct k_work *w)
{
	struct onrp_node_join_info ji;

	ARG_UNUSED(w);
	onrp_node_join_info(&node, &ji);
	int err = ji.joined ? onrp_node_start(&node) : onrp_node_join(&node);

	if (err != 0 && err != -EALREADY) {
		LOG_WRN("%s: %d, again in %d s", ji.joined ? "start" : "join", err, RETRY_S);
		(void)k_work_reschedule(&retry_work, K_SECONDS(RETRY_S));
	}
}

/* Your reading here: this example sends a count, 4 octets. */
static void report(struct k_work *w)
{
	static uint32_t count;
	struct onrp_node_status st;
	uint8_t reading[4];

	ARG_UNUSED(w);
	if (onrp_node_status(&node, &st) == 0 && st.linked) {
		sys_put_le32(++count, reading);
		int err = onrp_node_send(&node, ONRP_NODE_BACKEND, ONRP_CVG_EP_APP, ONRP_NODE_QOS_0,
					 reading, sizeof(reading));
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

static void on_joined(void *user, int result)
{
	ARG_UNUSED(user);
	if (result != 0) {
		LOG_INF("join ended (%d), again in %d s", result, RETRY_S);
		(void)k_work_reschedule(&retry_work, K_SECONDS(RETRY_S));
	}
}

/* A message for this node from the backend. */
static void on_data(void *user, const struct onrp_node_msg *m)
{
	ARG_UNUSED(user);
	LOG_INF("%u octets on endpoint 0x%04x", (unsigned int)m->len, m->ep);
}

static const struct onrp_node_hooks hooks = {
	.link = on_link,
	.joined = on_joined,
	.data = on_data,
};

int main(void)
{
	const struct onrp_node_cfg cfg = {
		.role = ONRP_NODE_MEMBER,
		.hw_model = CONFIG_ONRP_NODE_HW_MODEL,
		/* On mains; a device on a battery says so (true): its parent
		 * then gives it a link that lets it sleep. */
		.power_constrained = false,
		.endpoints = eps,
		.n_endpoints = ARRAY_SIZE(eps),
		.hooks = &hooks,
	};

	(void)gpio_pin_configure_dt(&led, GPIO_OUTPUT_INACTIVE);
	int err = onrp_node_init(&node, &cfg);

	if (err != 0) {
		LOG_ERR("node: %d", err);
		return err;
	}
	start_or_join(NULL);
	(void)k_work_schedule(&report_work, K_SECONDS(REPORT_S));
	return 0;
}
