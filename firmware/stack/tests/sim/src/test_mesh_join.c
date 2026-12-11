// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * Joining through a router (plan 4.5d-2, rules J1, J2): the sink opens
 * joining, its router announces it too; a pledge that hears only the
 * router associates on a join link, its join message reaches the sink on
 * the relay endpoint (<onrp/cvg/relay.h>) and the answer comes back to
 * it. Closed at the sink, closed at the router: a pledge gets nowhere.
 */

#include <errno.h>
#include <stdio.h>
#include <string.h>

#include <zephyr/ztest.h>

#include <onrp/cvg/relay.h>
#include <onrp/id.h>
#include <onrp/sim/node_env.h>
#include <onrp/node_adv.h>
#include <onrp/node_net.h>

#include "scenario.h"

#define SINK_ID   0x00000100U
#define ROUTER_ID 0x00000201U
#define P1_ID     0x00000301U
#define P2_ID     0x00000302U

struct seen {
	bool up;
	uint16_t ep;
	uint32_t from;
	uint8_t got[64];
	size_t len;
	unsigned int n;
};

static struct onrp_sim w;
static struct onrp_node sink, router, p1, p2;
static struct seen s_sink, s_router, s_p1, s_p2;

static void on_link(void *u, enum onrp_node_link st)
{
	struct seen *s = u;

	s->up = st == ONRP_NODE_LINK_UP;
}

static void on_data(void *u, const struct onrp_node_msg *m)
{
	struct seen *s = u;

	s->ep = m->ep;
	s->from = m->from;
	s->len = MIN(m->len, sizeof(s->got));
	memcpy(s->got, m->data, s->len);
	s->n++;
}

static const struct onrp_node_hooks hooks = {.link = on_link, .data = on_data};

/* A node on device dev; channels: a sink's cell, a member's up and (set
 * by hand, 4.5a) its cell; 0: search / scan. */
static uint16_t idle_s; /* mesh.router_idle_s of every node; 0: the default */

static void add(struct onrp_node *n, enum onrp_node_role role, bool may_route, uint32_t id,
		int dev, uint16_t up, uint16_t cell, struct seen *s)
{
	static const struct onrp_node_ep sink_eps[] = {{ONRP_CVG_EP_APP},
						       {ONRP_CVG_EP_COJP_RELAY}};
	static const struct onrp_node_ep app_eps[] = {{ONRP_CVG_EP_APP}};
	static const struct onrp_node_ep pledge_eps[] = {{ONRP_CVG_EP_COJP}};
	struct onrp_mac_cfg cfg = cfg_firmware();
	const bool pledge = id == P1_ID || id == P2_ID;
	const bool by_hand = up != 0 && cell != 0;
	const struct onrp_node_cfg nc = {
		.role = role,
		.may_route = may_route,
		.long_id = id,
		.channel = role == ONRP_NODE_ROLE_SINK ? cell : up, /* 0: search all */
		.settings = &cfg,
		.endpoints = role == ONRP_NODE_ROLE_SINK ? sink_eps : pledge ? pledge_eps : app_eps,
		.n_endpoints = role == ONRP_NODE_ROLE_SINK ? 2 : 1,
		.hooks = &hooks,
		.user = s,
	};
	const struct onrp_sim_node_env_cfg ec = {
		.fixed = test_fixed,
		.phy = test_phy_cfg(),
		.channels = by_hand,
		.channel = {up, cell},
	};

	cfg.radio.channel = 0;
	if (idle_s != 0) {
		cfg.mesh.router_idle_s = idle_s;
	}
	zassert_ok(onrp_sim_node_env(&w, dev, n, &nc, &ec));
	if (!pledge) {
		zassert_ok(onrp_node_keys_set(n, 0, test_cipher_key, test_integrity_key));
	}
}

static void run_until(bool *flag, uint32_t ms)
{
	for (uint32_t t = 0; t < ms && !*flag; t += 100) {
		onrp_sim_run_for(&w, MS(100));
	}
}

ZTEST(mesh_join, test_through_a_router)
{
	static const uint8_t req[] = "edhoc-1", ans[] = "edhoc-2";
	uint8_t eui[ONRP_ID_EUI64_LEN] = {0}, buf[64];
	const uint8_t *msg = NULL;
	size_t len = 0;
	int sd, rd, d1, d2, k;

	world_init(&w, 23, 0);
	idle_s = 0;
	memset(&s_sink, 0, sizeof(s_sink));
	memset(&s_router, 0, sizeof(s_router));
	memset(&s_p1, 0, sizeof(s_p1));
	memset(&s_p2, 0, sizeof(s_p2));
	sd = node_at(&w, 0, 0);
	rd = node_at(&w, 40, 0);
	d1 = node_at(&w, 80, 0);
	d2 = node_at(&w, 80, 10);
	onrp_sim_link_loss_set(&w, sd, d1, ONRP_SIM_LOSS_BLOCKED);
	onrp_sim_link_loss_set(&w, sd, d2, ONRP_SIM_LOSS_BLOCKED);
	add(&sink, ONRP_NODE_ROLE_SINK, false, SINK_ID, sd, 0, TEST_CHANNEL(0), &s_sink);
	add(&router, ONRP_NODE_ROLE_NODE, true, ROUTER_ID, rd, TEST_CHANNEL(0), TEST_CHANNEL(1),
	    &s_router);
	add(&p1, ONRP_NODE_ROLE_NODE, false, P1_ID, d1, TEST_CHANNEL(1), 0, &s_p1);
	add(&p2, ONRP_NODE_ROLE_NODE, false, P2_ID, d2, TEST_CHANNEL(1), 0, &s_p2);

	/* The sink opens joining; its router (set by hand, 4.5a) follows. */
	zassert_ok(onrp_node_start(&sink));
	zassert_ok(onrp_mac_join_open(onrp_node_ft(&sink), 120));
	zassert_ok(onrp_mac_start(onrp_node_ft(&router)));
	zassert_ok(onrp_node_start(&router));
	onrp_sim_run_for(&w, MS(30000));
	zassert_true(router.linked, "the router has its parent");
	zassert_true(onrp_mac_join_left_s(onrp_node_ft(&router)) > 0, "the router announces it");

	/* A pledge that hears only the router: a join link there. */
	zassert_ok(onrp_node_start_pledge(&p1, NULL));
	run_until(&s_p1.up, 60000);
	zassert_true(s_p1.up, "the pledge associated");
	zassert_true(onrp_mac_link_pledge(onrp_node_ft(&router), P1_ID));

	/* Up: at the sink on the relay endpoint, from the router, naming it. */
	zassert_true(onrp_node_send(&p1, ONRP_NODE_BACKEND, ONRP_CVG_EP_COJP, ONRP_NODE_QOS_0, req, sizeof(req)) > 0);
	onrp_sim_run_for(&w, MS(5000));
	zassert_equal(s_sink.n, 1);
	zassert_equal(s_sink.ep, ONRP_CVG_EP_COJP_RELAY);
	zassert_equal(s_sink.from, ROUTER_ID);
	zassert_ok(onrp_relay_decode(s_sink.got, s_sink.len, eui, &msg, &len));
	zassert_true(len == sizeof(req) && memcmp(msg, req, len) == 0);

	/* Down: the answer to the router, which hands it to its pledge. */
	k = onrp_relay_encode(eui, ans, sizeof(ans), buf, sizeof(buf));
	zassert_true(onrp_node_send(&sink, ROUTER_ID, ONRP_CVG_EP_COJP_RELAY, ONRP_NODE_QOS_0, buf, (size_t)k) > 0);
	onrp_sim_run_for(&w, MS(8000));
	zassert_equal(s_p1.n, 1, "the pledge got the answer");
	zassert_equal(s_p1.ep, ONRP_CVG_EP_COJP);
	zassert_equal(s_p1.from, ONRP_NODE_BACKEND);
	zassert_mem_equal(s_p1.got, ans, sizeof(ans));
	zassert_equal(router.net.stats.relay_up, 1);
	zassert_equal(router.net.stats.relay_down, 1);
	zassert_equal(p1.net.stats.reg_out, 0, "a pledge registers nothing (J1)");

	/* Only to its own pledges: one naming the sink is dropped. */
	onrp_id_pseudo_eui(SINK_ID, eui);
	k = onrp_relay_encode(eui, ans, sizeof(ans), buf, sizeof(buf));
	zassert_true(onrp_node_send(&sink, ROUTER_ID, ONRP_CVG_EP_COJP_RELAY, ONRP_NODE_QOS_0, buf, (size_t)k) > 0);
	onrp_sim_run_for(&w, MS(8000));
	zassert_equal(router.net.stats.relay_drop, 1);
	zassert_equal(s_p1.n, 1);

	/* Closed at the sink: closed at the router within two beacon
	 * periods; a second pledge finds nobody to join. */
	zassert_ok(onrp_mac_join_open(onrp_node_ft(&sink), 0));
	onrp_sim_run_for(&w, MS(6000));
	zassert_equal(onrp_mac_join_left_s(onrp_node_ft(&router)), 0, "the router closed");
	zassert_ok(onrp_node_start_pledge(&p2, NULL));
	onrp_sim_run_for(&w, MS(60000));
	zassert_false(s_p2.up, "no join link while closed");
	printf("mesh join: a pledge two hops away, through its router: up %u, down %u, "
	       "dropped %u; closed: none\n",
	       (unsigned int)router.net.stats.relay_up, (unsigned int)router.net.stats.relay_down,
	       (unsigned int)router.net.stats.relay_drop);
}

/* A pledge that hears no FT at all (plan 4.5b, 4.5d-2): it asks, the
 * member that heard it is made a router on need (E1, waiting for its
 * first child), announces joining as its parent does, and the pledge
 * joins through it. */
ZTEST(mesh_join, test_out_of_range)
{
	static const uint8_t req[] = "edhoc-1", ans[] = "edhoc-2";
	uint8_t eui[ONRP_ID_EUI64_LEN] = {0}, buf[64];
	const uint8_t *msg = NULL;
	size_t len = 0;
	uint64_t t0;
	int sd, rd, d1, k;

	world_init(&w, 31, 0);
	idle_s = 60; /* the first router gives back soon: then on need only */
	memset(&s_sink, 0, sizeof(s_sink));
	memset(&s_router, 0, sizeof(s_router));
	memset(&s_p1, 0, sizeof(s_p1));
	sd = node_at(&w, 0, 0);
	rd = node_at(&w, 40, 0);
	d1 = node_at(&w, 80, 0);
	onrp_sim_link_loss_set(&w, sd, d1, ONRP_SIM_LOSS_BLOCKED);
	add(&sink, ONRP_NODE_ROLE_SINK, false, SINK_ID, sd, 0, TEST_CHANNEL(0), &s_sink);
	add(&router, ONRP_NODE_ROLE_NODE, true, ROUTER_ID, rd, 0, 0, &s_router);
	add(&p1, ONRP_NODE_ROLE_NODE, false, P1_ID, d1, 0, 0, &s_p1);

	zassert_ok(onrp_node_start(&sink));
	zassert_ok(onrp_mac_join_open(onrp_node_ft(&sink), 600));
	zassert_ok(onrp_node_start(&router));
	onrp_sim_run_for(&w, MS(150000));
	zassert_true(router.linked);
	zassert_false(router.ft->running, "a member again, the sink makes routers on need");
	zassert_true(onrp_node_ft(&sink)->ft.by_need);

	t0 = onrp_sim_now(&w);
	zassert_ok(onrp_node_start_pledge(&p1, NULL));
	run_until(&s_p1.up, 400000);
	zassert_true(s_p1.up, "the pledge found the router made for it");
	zassert_equal(onrp_node_ft(&sink)->stats.appointed_need, 1);
	zassert_true(onrp_mac_link_pledge(router.ft, P1_ID));
	idle_s = 0;

	zassert_true(onrp_node_send(&p1, ONRP_NODE_BACKEND, ONRP_CVG_EP_COJP, ONRP_NODE_QOS_0, req, sizeof(req)) > 0);
	onrp_sim_run_for(&w, MS(5000));
	zassert_equal(s_sink.ep, ONRP_CVG_EP_COJP_RELAY);
	zassert_ok(onrp_relay_decode(s_sink.got, s_sink.len, eui, &msg, &len));
	k = onrp_relay_encode(eui, ans, sizeof(ans), buf, sizeof(buf));
	zassert_true(onrp_node_send(&sink, ROUTER_ID, ONRP_CVG_EP_COJP_RELAY, ONRP_NODE_QOS_0, buf, (size_t)k) > 0);
	onrp_sim_run_for(&w, MS(8000));
	zassert_equal(s_p1.n, 1, "the pledge got the answer");
	zassert_mem_equal(s_p1.got, ans, sizeof(ans));
	printf("mesh join, out of range: a router made for the pledge, its join link after %llu "
	       "ms, %u asks; relayed up %u, down %u\n",
	       (unsigned long long)((onrp_sim_now(&w) - t0) / ONRP_PHY_TICKS_PER_MS),
	       (unsigned int)p1.pt->stats.asks, (unsigned int)router.net.stats.relay_up,
	       (unsigned int)router.net.stats.relay_down);
}

ZTEST_SUITE(mesh_join, NULL, NULL, NULL, NULL, NULL);
