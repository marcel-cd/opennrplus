// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * The environment of MAC core instances in the simulator (struct
 * onrp_mac_env): now() is the node's clock (sim_clock.c), the timer an
 * event in the queue at the world time that clock reaches the expiry,
 * random() the node's seeded stream; logs and indications go to the
 * scenario's hooks. The shell adds no delay (margin 0).
 *
 * A node hosts up to SIM_MAX_HOSTS instances (a router: its PT and its
 * FT on one radio, plan 4.5), each with its own environment and timer.
 * One timer per host, like a delayable work item: a start queues an
 * event only if none is queued at or before its expiry; an event that
 * comes before the expiry queues the next one then. So re-arming at
 * every operation does not fill the queue with stale events.
 */

#include <errno.h>

#include <onrp/util.h>

#include "sim_priv.h"

static uint64_t env_now(void *ctx)
{
	const struct sim_host *h = ctx;

	return sim_now_local(h->node);
}

static void ev_timer(struct onrp_sim *w, struct sim_node *n, uint32_t slot, uint32_t unused);

static void timer_queue(struct sim_host *h, uint64_t t)
{
	for (uint8_t i = 0; i < h->timer_n; i++) {
		if (h->timer_q[i] <= t) {
			return; /* that one comes first and queues the next */
		}
	}
	sim_sched(h->node->w, t, ev_timer, h->node, h->slot, 0);
	if (h->timer_n < ONRP_ARRAY_SIZE(h->timer_q)) {
		h->timer_q[h->timer_n++] = t;
	}
}

static void ev_timer(struct onrp_sim *w, struct sim_node *n, uint32_t slot, uint32_t unused)
{
	struct sim_host *h = &n->host[slot];
	uint8_t k = h->timer_n;

	(void)unused;
	/* Forget the earliest queued (this one). */
	for (uint8_t i = 0; i < h->timer_n; i++) {
		if (h->timer_q[i] <= w->now && (k == h->timer_n || h->timer_q[i] < h->timer_q[k])) {
			k = i;
		}
	}
	if (k < h->timer_n) {
		h->timer_q[k] = h->timer_q[--h->timer_n];
	}
	if (!h->timer_armed) {
		return;
	}
	if (w->now < h->timer_at) {
		timer_queue(h, h->timer_at); /* re-armed later meanwhile */
		return;
	}
	h->timer_armed = false;
	onrp_mac_on_timer(h->mac);
}

static void env_timer_start(void *ctx, uint64_t at)
{
	struct sim_host *h = ctx;
	uint64_t t = sim_world(h->node, at);

	h->timer_armed = true;
	h->timer_at = t < h->node->w->now ? h->node->w->now : t;
	timer_queue(h, h->timer_at);
}

static void env_timer_stop(void *ctx)
{
	struct sim_host *h = ctx;

	h->timer_armed = false;
}

static uint32_t env_random(void *ctx)
{
	struct sim_host *h = ctx;

	return (uint32_t)(sim_rand64(&h->node->rng) >> 32);
}

static void env_log(void *ctx, enum onrp_mac_log_level lvl, const char *fmt, va_list ap)
{
	struct sim_host *h = ctx;

	(void)lvl;
	if (h->node->w->log != NULL) {
		h->node->w->log(h->node->w->log_user, h->node->ix, fmt, ap);
	}
}

static void env_indicate(void *ctx, const struct onrp_mac_ind *ind)
{
	struct sim_host *h = ctx;

	if (h->indicate != NULL) {
		h->indicate(h->node->w, h->node->ix, ind, h->ind_user);
	}
}

/* The radio's callback: every event of the host's PHY into its MAC. */
static void phy_evt(struct onrp_phy *phy, const struct onrp_phy_evt *evt, void *user)
{
	struct sim_host *h = user;

	(void)phy;
	onrp_mac_on_phy_evt(h->mac, evt);
}

int onrp_sim_mac_attach_phy(struct onrp_sim *w, int node, int slot, struct onrp_mac *mac,
			    struct onrp_phy *phy, const struct onrp_sim_mac_cfg *mc)
{
	if (node < 0 || node >= w->n_nodes || slot < 0 || slot >= SIM_MAX_HOSTS || mac == NULL ||
	    phy == NULL || mc == NULL) {
		return -EINVAL;
	}

	struct sim_node *n = &w->node[node];
	struct sim_host *h = &n->host[slot];

	*h = (struct sim_host){
		.node = n,
		.slot = (uint8_t)slot,
		.mac = mac,
		.indicate = mc->indicate,
		.ind_user = mc->user,
	};
	h->env = (struct onrp_mac_env){
		.phy = phy,
		.ctx = h,
		.now = env_now,
		.timer_start = env_timer_start,
		.timer_stop = env_timer_stop,
		.random = env_random,
		.log = env_log,
		.indicate = env_indicate,
		.margin = 0,
		.fixed = mc->fixed,
	};

	int err = onrp_phy_init(phy, &mc->phy, phy_evt, h);

	if (err) {
		return err;
	}
	return onrp_mac_init(mac, &h->env, mc->role, mc->long_id, mc->mac_cfg);
}

int onrp_sim_mac_attach(struct onrp_sim *w, int node, struct onrp_mac *mac,
			const struct onrp_sim_mac_cfg *mc)
{
	if (node < 0 || node >= w->n_nodes) {
		return -EINVAL;
	}
	return onrp_sim_mac_attach_phy(w, node, 0, mac, &w->node[node].phy, mc);
}
