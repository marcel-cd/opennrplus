// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * The environment of MAC core instances in the simulator (struct
 * onrp_mac_env): now() is the node's clock (sim_clock.c), the timer an
 * event in the queue at the world time that clock reaches the expiry,
 * random() the node's seeded stream; logs and indications go to the
 * scenario's hooks. The shell adds no delay (margin 0).
 */

#include <errno.h>

#include "sim_priv.h"

static uint64_t env_now(void *ctx)
{
	const struct sim_node *n = ctx;

	return sim_now_local(n);
}

static void ev_timer(struct onrp_sim *w, struct sim_node *n, uint32_t gen, uint32_t unused)
{
	(void)w;
	(void)unused;
	if (!n->timer_armed || gen != n->timer_gen) {
		return;
	}
	n->timer_armed = false;
	onrp_mac_on_timer(n->mac);
}

static void env_timer_start(void *ctx, uint64_t at)
{
	struct sim_node *n = ctx;

	/* One timer: a new start makes the pending event stale. */
	n->timer_gen++;
	n->timer_armed = true;
	sim_sched(n->w, sim_world(n, at), ev_timer, n, n->timer_gen, 0);
}

static void env_timer_stop(void *ctx)
{
	struct sim_node *n = ctx;

	n->timer_gen++;
	n->timer_armed = false;
}

static uint32_t env_random(void *ctx)
{
	struct sim_node *n = ctx;

	return (uint32_t)(sim_rand64(&n->rng) >> 32);
}

static void env_log(void *ctx, enum onrp_mac_log_level lvl, const char *fmt, va_list ap)
{
	struct sim_node *n = ctx;

	(void)lvl;
	if (n->w->log != NULL) {
		n->w->log(n->w->log_user, n->ix, fmt, ap);
	}
}

static void env_indicate(void *ctx, const struct onrp_mac_ind *ind)
{
	struct sim_node *n = ctx;

	if (n->indicate != NULL) {
		n->indicate(n->w, n->ix, ind, n->ind_user);
	}
}

/* The radio's callback: every event of the node's PHY into its MAC. */
static void phy_evt(struct onrp_phy *phy, const struct onrp_phy_evt *evt, void *user)
{
	struct sim_node *n = user;

	(void)phy;
	onrp_mac_on_phy_evt(n->mac, evt);
}

int onrp_sim_mac_attach(struct onrp_sim *w, int node, struct onrp_mac *mac,
			const struct onrp_sim_mac_cfg *mc)
{
	if (node < 0 || node >= w->n_nodes || mac == NULL || mc == NULL) {
		return -EINVAL;
	}

	struct sim_node *n = &w->node[node];

	n->mac = mac;
	n->indicate = mc->indicate;
	n->ind_user = mc->user;
	n->env = (struct onrp_mac_env){
		.phy = &n->phy,
		.ctx = n,
		.now = env_now,
		.timer_start = env_timer_start,
		.timer_stop = env_timer_stop,
		.random = env_random,
		.log = env_log,
		.indicate = env_indicate,
		.margin = 0,
	};

	int err = onrp_phy_init(&n->phy, &mc->phy, phy_evt, n);

	if (err) {
		return err;
	}
	return onrp_mac_init(mac, &n->env, mc->role, mc->long_id, mc->mac_cfg);
}
