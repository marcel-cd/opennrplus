// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * The environment of MAC core instances in the simulator (struct
 * onrp_mac_env): now() is the node's clock (sim_clock.c), the timer an
 * event in the queue at the world time that clock reaches the expiry,
 * random() the node's seeded stream; logs and indications go to the
 * scenario's hooks. The shell adds no delay (margin 0).
 *
 * One timer per node, like a delayable work item: a start queues an
 * event only if none is queued at or before its expiry; an event that
 * comes before the expiry queues the next one then. So re-arming at
 * every operation does not fill the queue with stale events.
 */

#include <errno.h>

#include <onrp/util.h>

#include "sim_priv.h"

static uint64_t env_now(void *ctx)
{
	const struct sim_node *n = ctx;

	return sim_now_local(n);
}

static void ev_timer(struct onrp_sim *w, struct sim_node *n, uint32_t unused_a, uint32_t unused_b);

static void timer_queue(struct sim_node *n, uint64_t t)
{
	for (uint8_t i = 0; i < n->timer_n; i++) {
		if (n->timer_q[i] <= t) {
			return; /* that one comes first and queues the next */
		}
	}
	sim_sched(n->w, t, ev_timer, n, 0, 0);
	if (n->timer_n < ONRP_ARRAY_SIZE(n->timer_q)) {
		n->timer_q[n->timer_n++] = t;
	}
}

static void ev_timer(struct onrp_sim *w, struct sim_node *n, uint32_t unused_a, uint32_t unused_b)
{
	uint8_t k = n->timer_n;

	(void)unused_a;
	(void)unused_b;
	/* Forget the earliest queued (this one). */
	for (uint8_t i = 0; i < n->timer_n; i++) {
		if (n->timer_q[i] <= w->now && (k == n->timer_n || n->timer_q[i] < n->timer_q[k])) {
			k = i;
		}
	}
	if (k < n->timer_n) {
		n->timer_q[k] = n->timer_q[--n->timer_n];
	}
	if (!n->timer_armed) {
		return;
	}
	if (w->now < n->timer_at) {
		timer_queue(n, n->timer_at); /* re-armed later meanwhile */
		return;
	}
	n->timer_armed = false;
	onrp_mac_on_timer(n->mac);
}

static void env_timer_start(void *ctx, uint64_t at)
{
	struct sim_node *n = ctx;
	uint64_t t = sim_world(n, at);

	n->timer_armed = true;
	n->timer_at = t < n->w->now ? n->w->now : t;
	timer_queue(n, n->timer_at);
}

static void env_timer_stop(void *ctx)
{
	struct sim_node *n = ctx;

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
	n->timer_armed = false;
	n->timer_n = 0;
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
		.fixed = mc->fixed,
	};

	int err = onrp_phy_init(&n->phy, &mc->phy, phy_evt, n);

	if (err) {
		return err;
	}
	return onrp_mac_init(mac, &n->env, mc->role, mc->long_id, mc->mac_cfg);
}
