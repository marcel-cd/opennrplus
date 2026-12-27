// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The simulated network: the world, its nodes — each the stack's node
 * (<onrp/node.h>) on a simulated radio — and the network app's airtime
 * profiles, as a gateway's radio has them (a node in FT mode a slot every
 * 100 ms, one with power constraints a slot every 2.5 s and listening in
 * every fourth, one that may route always listening).
 */

#include <errno.h>
#include <string.h>

#include <onrp/cvg.h>
#include <onrp/mac/config.h>
#include <onrp/node_net.h>
#include <onrp/sink.h>

#include "eng_priv.h"

struct eng eng;

static const uint8_t key_c[16] = {0x00, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77,
				  0x88, 0x99, 0xAA, 0xBB, 0xCC, 0xDD, 0xEE, 0xFF};
static const uint8_t key_i[16] = {0x0F, 0x0E, 0x0D, 0x0C, 0x0B, 0x0A, 0x09, 0x08,
				  0x07, 0x06, 0x05, 0x04, 0x03, 0x02, 0x01, 0x00};
static const uint16_t eps[] = {ONRP_NODE_ENDPOINT_APP};

uint32_t eng_ms(void)
{
	return (uint32_t)(onrp_sim_now(&eng.w) / ONRP_PHY_TICKS_PER_MS);
}

uint64_t eng_us(uint64_t ticks)
{
	return ticks * 1000U / ONRP_PHY_TICKS_PER_MS;
}

/* pl_exp_x10: how fast the signal falls with distance, ten times the
 * path-loss exponent — 30 the simulator's (open ground: a link carries
 * about 250 m), 45 a building with walls (about 40 m); 0: 30. */
static void world(uint64_t seed, unsigned int fading_db, unsigned int pl_exp_x10)
{
	struct onrp_sim_cfg c;

	onrp_sim_cfg_defaults(&c);
	c.seed = seed;
	c.fading_db = (uint8_t)fading_db;
	if (pl_exp_x10 >= 20U && pl_exp_x10 <= 60U) {
		c.pl_exp_x10 = (uint8_t)pl_exp_x10;
	}
	onrp_sim_init(&eng.w, &c);
	onrp_sim_wake_set(&eng.w, app_wake, NULL);
	eng_watch();
}

void net_reset(uint64_t seed, unsigned int fading_db, unsigned int pl_exp_x10)
{
	app_reset();
	memset(&eng, 0, sizeof(eng));
	conf_reset();
	world(seed, fading_db, pl_exp_x10);
}

int net_world(uint64_t seed, unsigned int fading_db, unsigned int pl_exp_x10)
{
	if (eng.n > 0) {
		return -EBUSY;
	}
	world(seed, fading_db, pl_exp_x10);
	return 0;
}

struct eng_node *net_find(const char *name)
{
	for (int i = 0; i < eng.n; i++) {
		if (strcmp(eng.node[i].name, name) == 0) {
			return &eng.node[i];
		}
	}
	return NULL;
}

struct eng_node *net_by_id(uint32_t long_id)
{
	for (int i = 0; i < eng.n; i++) {
		if (eng.node[i].long_id == long_id) {
			return &eng.node[i];
		}
	}
	return NULL;
}

const char *net_name(uint32_t long_id)
{
	const struct eng_node *nd = net_by_id(long_id);

	return nd != NULL ? nd->name : "?";
}

static int power_on(struct eng_node *nd)
{
	int err = nd->app ? app_power(nd, true) : onrp_node_start(nd->dev);

	if (err == 0) {
		nd->on = true;
		nd->since = onrp_sim_now(&eng.w);
		/* Each node its own phase: they do not all report at once (N1). */
		nd->next_report = nd->since + ONRP_PHY_MS_TO_TICKS(1000U + 137U * (uint32_t)nd->ix);
		nd->next_down = nd->since + ONRP_PHY_MS_TO_TICKS(5000U + 211U * (uint32_t)nd->ix);
		nd->m.unlinked_from = nd->sink ? 0U : nd->since;
	}
	return err;
}

int net_attach(struct eng_node *nd, struct onrp_node *n, const struct onrp_node_cfg *nc)
{
	const struct onrp_sim_node_env_cfg ec = {
		.fixed = eng.fixed,
		.phy = {.network_id = ENG_NET_ID, .carrier = ENG_CELL,
			.profile = ONRP_PHY_PROFILE_IMMEDIATE},
		.post = nd->app ? app_post : NULL, /* an app's hooks as on Zephyr */
		.post_ctx = nd,
	};
	int err = onrp_sim_node_env(&eng.w, nd->ix, n, nc, &ec);

	err = err ? err : onrp_node_keys_set(n, 0, key_c, key_i);
	if (err == 0) {
		nd->dev = n;
	}
	return err;
}

int net_add(const char *name, int32_t x_mm, int32_t y_mm, bool sink, int kind, bool app)
{
	const struct onrp_sim_node_cfg sc = {.x_mm = x_mm, .y_mm = y_mm};
	struct eng_node *nd = &eng.node[eng.n];
	struct onrp_mac_cfg cfg = eng.cfg;
	int ix, err;

	if (eng.n >= ENG_NODES) {
		return -ENOMEM;
	}
	if (name[0] == '\0' || strlen(name) >= ENG_NAME || net_find(name) != NULL ||
	    (sink && net_by_id(ENG_GW_ID) != NULL) || (sink && app)) {
		return -EINVAL;
	}
	ix = onrp_sim_node_add(&eng.w, &sc);
	if (ix != eng.n) {
		return ix < 0 ? ix : -ESTALE; /* a node's place is the simulator's */
	}
	memset(nd, 0, sizeof(*nd));
	strcpy(nd->name, name);
	nd->used = true;
	nd->ix = ix;
	nd->x_mm = x_mm;
	nd->y_mm = y_mm;
	nd->sink = sink;
	nd->app = app;
	nd->dev = &nd->own;
	nd->kind = (uint8_t)(sink || kind < 0 ? 0 : kind);
	nd->sleepy = !sink && !app && eng.kind[nd->kind].sleepy;
	nd->long_id = sink ? ENG_GW_ID : 0x00000100U + (uint32_t)eng.n;

	const struct onrp_node_cfg nc = {
		.role = sink ? ONRP_NODE_ROLE_SINK : ONRP_NODE_ROLE_NODE,
		/* One that sleeps does not offer to; nor one with a slot only,
		 * which does not listen between its slots. */
		.may_route = !sink && !nd->sleepy &&
			     (app || eng.kind[nd->kind].link != ENG_LINK_SLOT),
		.power_constrained = nd->sleepy,
		.long_id = nd->long_id,
		.channel = 0U, /* the settings' radio.channel; 0: the sink scans, as a gateway */
		.settings = &cfg,
		.endpoints = eps,
		.endpoint_count = 1,
		.hooks = &eng_hooks,
		.user = nd,
	};

	/* An app's node: the app sets it up when it is switched on. */
	err = app ? app_add(nd) : net_attach(nd, nd->dev, &nc);
	if (err) {
		return err;
	}
	eng.n++;
	return eng.started ? power_on(nd) : 0;
}

int net_start(void)
{
	int err = 0;

	eng.started = true;
	for (int i = 0; i < eng.n && err == 0; i++) {
		if (!eng.node[i].on) {
			err = power_on(&eng.node[i]);
		}
	}
	return err;
}

int net_power(struct eng_node *nd, bool on)
{
	int err;

	if (on == nd->on) {
		return 0;
	}
	if (on) {
		return power_on(nd);
	}
	err = nd->dev != &nd->own || !nd->app ? onrp_node_stop(nd->dev) : 0;
	if (nd->app) {
		(void)app_power(nd, false);
	}
	nd->on = false;
	meas_link(nd, false, onrp_sim_now(&eng.w)); /* off: no time without a link counts */
	nd->linked = nd->routing = false;
	nd->parent = 0;
	return err;
}

int net_sleepy(struct eng_node *nd, bool on)
{
	bool was_on = nd->on;
	int err;

	if (nd->sink || nd->app) {
		return -EINVAL; /* an app's node: the app's choice */
	}
	err = net_power(nd, false); /* its Power Const is its next association's */
	nd->sleepy = on;
	err = err ? err : onrp_node_power_constrained_set(nd->dev, on);
	return err == 0 && was_on ? net_power(nd, true) : err;
}

int net_move(struct eng_node *nd, int32_t x_mm, int32_t y_mm)
{
	nd->x_mm = x_mm;
	nd->y_mm = y_mm;
	return onrp_sim_node_move(&eng.w, nd->ix, x_mm, y_mm);
}

int net_send(struct eng_node *from, uint32_t to, size_t len, bool q1, const uint8_t *data)
{
	static uint8_t p[ONRP_NET_SDU_MAX];
	int h;

	if (len > sizeof(p) || (to == ONRP_NODE_BACKEND && from->sink) || to == from->long_id ||
	    (from->app && from->dev == &from->own)) {
		return -EINVAL; /* a node to the backend, a node or all; the sink to a node or all */
	}
	if (data != NULL) {
		memcpy(p, data, len); /* the octets given */
	} else {
		len = eng_payload(p, len, false, 0);
	}
	if (from->sink && to == ONRP_NODE_BROADCAST) {
		h = q1 ? -EINVAL : onrp_sink_broadcast(from->dev, ONRP_NODE_ENDPOINT_APP, p, len);
	} else {
		h = onrp_node_send(from->dev, to, ONRP_NODE_ENDPOINT_APP,
				   q1 ? ONRP_NODE_QOS_1 : ONRP_NODE_QOS_0, p, len);
	}
	if (h > 0) {
		from->msg_handle = h;
	}
	return h > 0 ? 0 : h;
}

void net_run(uint32_t ms)
{
	while (ms > 0) {
		uint32_t step = ms < 100U ? ms : 100U;
		uint64_t now;

		(void)onrp_sim_run_for(&eng.w, ONRP_PHY_MS_TO_TICKS(step));
		ms -= step;
		now = onrp_sim_now(&eng.w);
		traffic_tick(now);
	}
}

/* Hops to the sink along the parents, -1: no way there. */
int net_hops(const struct eng_node *nd)
{
	for (int h = 0; h <= ENG_NODES; h++) {
		if (nd->sink) {
			return h;
		}
		if (!nd->on || !nd->linked || (nd = net_by_id(nd->parent)) == NULL) {
			return -1;
		}
	}
	return -1;
}
