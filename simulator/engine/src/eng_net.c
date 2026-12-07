// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * The simulated network: the world, its nodes — each the stack's node
 * (<onrp/node.h>) on a simulated radio — and the network app's airtime
 * policies, as a gateway's radio has them (a node in FT mode a slot every
 * 100 ms, one with power constraints a slot every 2.5 s and listening in
 * every fourth, one that may route always listening).
 */

#include <errno.h>
#include <string.h>

#include <onrp/cvg.h>
#include <onrp/mac/airtime.h>
#include <onrp/mac/config.h>

#include "eng_priv.h"

struct eng eng;

static const uint8_t key_c[16] = {0x00, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77,
				  0x88, 0x99, 0xAA, 0xBB, 0xCC, 0xDD, 0xEE, 0xFF};
static const uint8_t key_i[16] = {0x0F, 0x0E, 0x0D, 0x0C, 0x0B, 0x0A, 0x09, 0x08,
				  0x07, 0x06, 0x05, 0x04, 0x03, 0x02, 0x01, 0x00};
static const struct onrp_node_ep eps[] = {{ONRP_CVG_EP_APP, ONRP_CVG_EP_APP_Q1}};

static const struct onrp_airtime_policy pol_sleepy = {
	.id = 1, .name = "battery", .label = "Nodes that sleep",
	.link = {.repetition = 250, .length = ONRP_AIRTIME_LENGTH_NETWORK, .listen_every = 4},
};
static const struct onrp_airtime_policy pol_router = {
	.id = 2, .name = "router", .label = "Routers",
	.link = {.repetition = 10, .length = ONRP_AIRTIME_LENGTH_NETWORK, .listen_every = 1},
};
static const struct onrp_airtime_policy pol_listening = {
	.id = 3, .name = "listening", .label = "Always listening",
	.link = {.repetition = 0, .length = ONRP_AIRTIME_LENGTH_NETWORK, .listen_every = 1,
		 .always_listen = true},
};

static const struct onrp_airtime_policy *select_policy(const struct onrp_airtime_who *who)
{
	return who->pledge	   ? NULL
	       : who->power_const ? &pol_sleepy
	       : who->ft_mode	   ? &pol_router
	       : who->can_route   ? &pol_listening
				   : NULL;
}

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
void net_reset(uint64_t seed, unsigned int fading_db, unsigned int pl_exp_x10)
{
	struct onrp_sim_cfg c;

	memset(&eng, 0, sizeof(eng));
	eng.pace_ms = 10000;
	onrp_sim_cfg_defaults(&c);
	c.seed = seed;
	c.fading_db = (uint8_t)fading_db;
	if (pl_exp_x10 >= 20U && pl_exp_x10 <= 60U) {
		c.pl_exp_x10 = (uint8_t)pl_exp_x10;
	}
	onrp_sim_init(&eng.w, &c);
	onrp_airtime_policies_reset();
	(void)onrp_airtime_policy_register(&pol_sleepy);
	(void)onrp_airtime_policy_register(&pol_router);
	(void)onrp_airtime_policy_register(&pol_listening);
	onrp_airtime_selector_set(select_policy);
	eng_watch();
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
	int err = onrp_node_start(&nd->dev);

	if (err == 0) {
		nd->on = true;
		nd->since = onrp_sim_now(&eng.w);
		nd->next_report = nd->since + ONRP_PHY_MS_TO_TICKS(1000U + 137U * (uint32_t)nd->ix);
	}
	return err;
}

int net_add(const char *name, int32_t x_mm, int32_t y_mm, bool sink, bool sleepy)
{
	const struct onrp_sim_node_cfg sc = {.x_mm = x_mm, .y_mm = y_mm};
	struct eng_node *nd = &eng.node[eng.n];
	struct onrp_mac_cfg cfg;
	int ix, err;

	if (eng.n >= ENG_NODES) {
		return -ENOMEM;
	}
	if (name[0] == '\0' || strlen(name) >= ENG_NAME || net_find(name) != NULL ||
	    (sink && net_by_id(ENG_GW_ID) != NULL)) {
		return -EINVAL;
	}
	ix = onrp_sim_node_add(&eng.w, &sc);
	if (ix != eng.n) {
		return ix < 0 ? ix : -EIO; /* a node's place is the simulator's */
	}
	memset(nd, 0, sizeof(*nd));
	strcpy(nd->name, name);
	nd->used = true;
	nd->ix = ix;
	nd->x_mm = x_mm;
	nd->y_mm = y_mm;
	nd->sink = sink;
	nd->sleepy = sleepy && !sink;
	nd->long_id = sink ? ENG_GW_ID : 0x00000100U + (uint32_t)eng.n;
	onrp_mac_cfg_defaults(&cfg);
	cfg.radio.channel = 0;

	const struct onrp_node_cfg nc = {
		.role = sink ? ONRP_NODE_SINK : ONRP_NODE_MEMBER,
		.may_route = !sink && !nd->sleepy, /* one that sleeps does not offer to */
		.power_constrained = nd->sleepy,
		.long_id = nd->long_id,
		.channel = sink ? ENG_CELL : 0U,
		.settings = &cfg,
		.endpoints = eps,
		.n_endpoints = 1,
		.hooks = &eng_hooks,
		.user = nd,
	};
	const struct onrp_sim_node_env_cfg ec = {
		.fixed = {.mcs = 3, .part_len = 4, .door = 8, .security = 1},
		.phy = {.network_id = ENG_NET_ID, .carrier = ENG_CELL,
			.profile = ONRP_PHY_PROFILE_IMMEDIATE},
	};

	err = onrp_sim_node_env(&eng.w, ix, &nd->dev, &nc, &ec);
	err = err ? err : onrp_node_keys_set(&nd->dev, 0, key_c, key_i);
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
	err = onrp_node_stop(&nd->dev);
	nd->on = false;
	nd->linked = nd->routing = false;
	nd->parent = 0;
	return err;
}

int net_sleepy(struct eng_node *nd, bool on)
{
	bool was_on = nd->on;
	int err;

	if (nd->sink) {
		return -EINVAL;
	}
	err = net_power(nd, false); /* its Power Const is its next association's */
	nd->sleepy = on;
	err = err ? err : onrp_node_power_constrained_set(&nd->dev, on);
	return err == 0 && was_on ? net_power(nd, true) : err;
}

int net_move(struct eng_node *nd, int32_t x_mm, int32_t y_mm)
{
	nd->x_mm = x_mm;
	nd->y_mm = y_mm;
	return onrp_sim_node_move(&eng.w, nd->ix, x_mm, y_mm);
}

int net_send(struct eng_node *from, struct eng_node *to, size_t len, bool q1)
{
	static uint8_t p[ONRP_NET_SDU_MAX];
	int h;

	if (len > sizeof(p) || (to != NULL && !from->sink) || (to == NULL && from->sink)) {
		return -EINVAL; /* a node to the backend, or the sink to a node */
	}
	len = eng_payload(p, len, false, 0);
	h = onrp_node_send(&from->dev, to != NULL ? to->long_id : ONRP_NODE_BACKEND, ONRP_CVG_EP_APP,
			   q1 ? ONRP_NODE_QOS_1 : ONRP_NODE_QOS_0, p, len);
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
		for (int i = 0; i < eng.n; i++) {
			struct eng_node *nd = &eng.node[i];

			if (nd->on && !nd->sink && nd->linked && now >= nd->next_report) {
				eng_report(nd);
				nd->next_report = now + ONRP_PHY_MS_TO_TICKS(eng.pace_ms);
			}
		}
	}
}

void net_state(void)
{
	unsigned int linked = 0, routers = 0;

	for (int i = 0; i < eng.n; i++) {
		struct eng_node *nd = &eng.node[i];
		struct onrp_node_status st = {0};
		struct onrp_mac_status ms = {0};

		(void)onrp_node_status(&nd->dev, &st);
		if (!nd->sink && nd->on && nd->dev.pt != NULL) {
			(void)onrp_mac_status_get(nd->dev.pt, &ms);
		}
		linked += nd->linked;
		routers += nd->routing;
		out("{\"ev\":\"node\",\"t\":%u,\"name\":%s,\"id\":%u,\"x\":%d,\"y\":%d,\"on\":%s,"
		    "\"sink\":%s,\"sleepy\":%s,\"linked\":%s,\"router\":%s,\"parent\":%s,\"ch\":%u,"
		    "\"rssi\":%d,\"mcs\":%u,\"children\":%u,\"sent\":%u,\"got\":%u,\"lost\":%u,\"fwd\":%u}",
		    eng_ms(), out_q(nd->name), (unsigned int)nd->long_id, (int)nd->x_mm, (int)nd->y_mm,
		    nd->on ? "true" : "false", nd->sink ? "true" : "false",
		    nd->sleepy ? "true" : "false", nd->linked ? "true" : "false",
		    nd->routing ? "true" : "false",
		    out_q(nd->linked && nd->parent != 0 ? net_name(nd->parent) : ""),
		    nd->sink ? st.channel : nd->channel, nd->linked ? nd->rssi_dbm : 0,
		    nd->linked ? ms.link_mcs : 0U, st.children, (unsigned int)nd->seq,
		    (unsigned int)nd->got, (unsigned int)nd->lost, (unsigned int)nd->fwd);
	}
	out("{\"ev\":\"net\",\"t\":%u,\"nodes\":%d,\"linked\":%u,\"routers\":%u,\"delivered\":%u,"
	    "\"lost\":%u,\"dropped\":%u,\"overflows\":%u}",
	    eng_ms(), eng.n, linked, routers, (unsigned int)eng.delivered, (unsigned int)eng.lost,
	    (unsigned int)out_dropped(), (unsigned int)onrp_sim_overflows(&eng.w));
}
