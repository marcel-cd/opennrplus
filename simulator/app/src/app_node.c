// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The node of an app in the simulator: what <onrp/node_zephyr.h> and
 * <onrp/node_join.h> give on Zephyr, on the device's simulated radio
 * (the engine's); the rest of <onrp/node.h> is the stack's own. Every
 * node has joined the network already: a join starts it. And what the
 * copy gives the engine, `onrp_sim_app`.
 */

#include <errno.h>
#include <string.h>

#include <onrp/node.h>
#include <onrp/node_join.h>
#include <onrp/node_zephyr.h>

#include "app_priv.h"

const struct onrp_sim_app_host *z_sim_host;
uint64_t z_sim_boot_ms;

static struct onrp_node *node; /* the app's, once set up */

/* The app's main(): the build names it so. */
int onrp_app_main(void);

int onrp_node_init(struct onrp_node *n, const struct onrp_node_cfg *cfg)
{
	int err;

	if (node != NULL) {
		return n == node ? 0 : -EALREADY; /* switched on again: the same node */
	}
	err = z_sim_host->node_init(z_sim_host->ctx, n, cfg);
	if (err == 0) {
		node = n;
	}
	return err;
}

struct onrp_phy *onrp_node_radio_tap(onrp_phy_evt_cb_t cb, void *user)
{
	(void)cb;
	(void)user;
	return NULL; /* no tools on the simulated radio */
}

uint32_t onrp_node_zephyr_drops(void)
{
	return 0;
}

int onrp_node_join(struct onrp_node *n)
{
	const struct onrp_node_evt e = {.type = ONRP_NODE_EVT_JOINED, .joined = 0};
	int err = onrp_node_start(n);

	if (err == 0) {
		onrp_node_post(n, &e); /* the joined hook, as after a join */
	}
	return err;
}

void onrp_node_join_stop(struct onrp_node *n)
{
	(void)n;
}

int onrp_node_leave(struct onrp_node *n)
{
	(void)n;
	return -ENOTSUP;
}

void onrp_node_join_info(struct onrp_node *n, struct onrp_node_join_info *out)
{
	(void)n;
	memset(out, 0, sizeof(*out));
	z_sim_host->join_info(z_sim_host->ctx, out);
}

static void attach(const struct onrp_sim_app_host *host)
{
	z_sim_host = host;
}

static int switched_on(void)
{
	z_sim_boot_ms = z_sim_now();
	return onrp_app_main();
}

__attribute__((visibility("default"))) const struct onrp_sim_app onrp_sim_app = {
	.version = ONRP_SIM_APP_VERSION,
	.attach = attach,
	.main = switched_on,
	.run = z_sim_work_run,
	.off = z_sim_work_drop,
	.input = z_sim_gpio_input,
};
