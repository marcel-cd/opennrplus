// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * A stranger without the network's keys on a join link (rule J1): any
 * parent takes its plain Association Request, and what that says is a
 * claim — a member's Long RD ID, that it routes. Whatever it claims, it
 * hears nothing of the network's, keeps no message from the member it
 * names, and confirms none. The stranger runs the stack without MAC
 * security: it reads what comes over its link, and sends what it likes.
 */

#include <errno.h>
#include <string.h>

#include <zephyr/ztest.h>

#include <onrp/cvg.h>
#include <onrp/dlc.h>
#include <onrp/node_adv.h>
#include <onrp/node_net.h>
#include <onrp/sim/node_env.h>
#include <onrp/sink.h>

#include "scenario.h"

#define SINK_ID   0x00000100U
#define ROUTER_ID 0x00000201U
#define V_ID      0x00000301U /* the member the stranger names */
#define X_ID      0x00009999U /* the stranger's own */

struct seen {
	bool up;
	unsigned int n, joins;    /* messages; those of a join link */
	unsigned int came, came_join;
	unsigned int ok, lost;    /* what became of those it sent */
	uint8_t last[32];
};

static struct onrp_sim w;
static struct onrp_node sink, router, v, x;
static struct seen s_sink, s_router, s_v, s_x;
static int d_router, d_v;

static void on_link(void *u, enum onrp_node_link st)
{
	((struct seen *)u)->up = st == ONRP_NODE_LINK_UP;
}

static void on_data(void *u, const struct onrp_node_msg *m)
{
	struct seen *s = u;

	s->n++;
	s->joins += m->join;
	memcpy(s->last, m->data, MIN(m->len, sizeof(s->last)));
}

static void on_child(void *u, const struct onrp_node_child *c)
{
	struct seen *s = u;

	s->came += c->event == ONRP_NODE_CHILD_CAME;
	s->came_join += c->event == ONRP_NODE_CHILD_CAME && c->join;
}

static void on_sent(void *u, int handle, bool delivered)
{
	struct seen *s = u;

	ARG_UNUSED(handle);
	s->ok += delivered;
	s->lost += !delivered;
}

static const struct onrp_node_hooks hooks = {
	.link = on_link, .received = on_data, .child = on_child, .sent = on_sent,
};

/* A node on device dev, its channels by hand; the stranger's without MAC
 * security, no keys. */
static void add(struct onrp_node *n, uint32_t id, int dev, uint16_t up, uint16_t cell,
		struct seen *s)
{
	static const uint16_t eps[] = {ONRP_NODE_ENDPOINT_APP, ONRP_CVG_EP_COJP};
	struct onrp_mac_cfg cfg = cfg_firmware();
	struct onrp_node_cfg nc = {
		.role = n == &sink ? ONRP_NODE_ROLE_SINK : ONRP_NODE_ROLE_NODE,
		.may_route = n == &router || n == &x,
		.long_id = id,
		.channel = n == &sink ? cell : up,
		.settings = &cfg,
		.endpoints = eps,
		.endpoint_count = ARRAY_SIZE(eps),
		.hooks = &hooks,
		.user = s,
	};
	struct onrp_sim_node_env_cfg ec = {
		.fixed = test_fixed,
		.phy = test_phy_cfg(),
		.channels = cell != 0U,
		.channel = {up, cell},
	};

	cfg.radio.channel = 0;
	ec.fixed.security = n == &x ? 0U : 1U;
	memset(s, 0, sizeof(*s));
	zassert_ok(onrp_sim_node_env(&w, dev, n, &nc, &ec));
	if (n != &x) {
		zassert_ok(onrp_node_keys_set(n, 0, test_cipher_key, test_integrity_key));
	}
}

/* sink - router - v; the stranger, named x_id, looks for a parent on
 * channel x_up: the sink's or the router's. */
static void world(uint64_t seed, uint32_t x_id, uint16_t x_up)
{
	int d_sink, d_x;

	world_init(&w, seed, 0);
	d_sink = node_at(&w, 0, 0);
	d_router = node_at(&w, 40, 0);
	d_v = node_at(&w, 80, 0);
	d_x = node_at(&w, x_up == TEST_CHANNEL(0) ? 0 : 45, 20);
	onrp_sim_link_loss_set(&w, d_sink, d_v, ONRP_SIM_LOSS_BLOCKED);
	if (x_up != TEST_CHANNEL(0)) {
		onrp_sim_link_loss_set(&w, d_sink, d_x, ONRP_SIM_LOSS_BLOCKED);
	}
	add(&sink, SINK_ID, d_sink, 0, TEST_CHANNEL(0), &s_sink);
	add(&router, ROUTER_ID, d_router, TEST_CHANNEL(0), TEST_CHANNEL(1), &s_router);
	add(&v, V_ID, d_v, TEST_CHANNEL(1), 0, &s_v);
	add(&x, x_id, d_x, x_up, TEST_CHANNEL(5), &s_x);
	zassert_ok(onrp_node_start(&sink));
	zassert_ok(onrp_mac_start(onrp_node_ft(&router)));
	zassert_ok(onrp_node_start(&router));
	zassert_ok(onrp_node_start(&v));
	onrp_sim_run_for(&w, MS(30000));
	zassert_true(s_router.up && s_v.up, "the tree stands");
}

static void stranger_comes(bool routes)
{
	if (routes) {
		zassert_ok(onrp_mac_start(onrp_node_ft(&x)));
	}
	zassert_ok(onrp_node_start(&x));
	for (int i = 0; i < 300 && !s_x.up; i++) {
		onrp_sim_run_for(&w, MS(100));
	}
	zassert_true(s_x.up, "a plain request is taken: a join link");
}

static int to_v(enum onrp_node_qos qos, const char *text)
{
	return onrp_node_send(&sink, V_ID, ONRP_NODE_ENDPOINT_APP, qos, text, strlen(text));
}

ZTEST(mesh_stranger, test_says_it_routes)
{
	world(41, X_ID, TEST_CHANNEL(0));
	stranger_comes(true);
	zassert_true(onrp_mac_link_pledge(sink.ft, X_ID));
	zassert_false(onrp_mac_child_routes(sink.ft, X_ID));
	zassert_false(onrp_mac_child_is(sink.ft, X_ID), "no member");
	zassert_equal(s_sink.came_join, 1, "told as one that joins");
	/* The sink's routes are gone (a restart): every message to a node is
	 * flooded to its routers. */
	for (int i = 0; i < 5; i++) {
		memset(sink.net.reg, 0, sizeof(sink.net.reg));
		zassert_true(to_v(ONRP_NODE_QOS_0, "secret") > 0);
		onrp_sim_run_for(&w, MS(4000));
	}
	zassert_equal(s_v.n, 5);
	zassert_equal(s_x.n, 0, "the stranger read %u of them", s_x.n);
	/* Without a router nobody passes it on: refused, as without the stranger. */
	zassert_ok(onrp_node_stop(&router));
	onrp_sim_run_for(&w, MS(60000));
	memset(sink.net.reg, 0, sizeof(sink.net.reg));
	zassert_equal(to_v(ONRP_NODE_QOS_0, "secret"), -EAGAIN);
	zassert_equal(s_x.n, 0);
}

ZTEST(mesh_stranger, test_names_a_member_at_the_sink)
{
	static const char up[] = "report";

	world(42, V_ID, TEST_CHANNEL(0));
	/* QoS 1 and QoS 0 before and after it comes. */
	zassert_true(to_v(ONRP_NODE_QOS_1, "secret 1") > 0);
	stranger_comes(false);
	zassert_true(onrp_mac_link_pledge(sink.ft, V_ID));
	for (int i = 0; i < 5; i++) {
		zassert_true(to_v(i & 1 ? ONRP_NODE_QOS_1 : ONRP_NODE_QOS_0, "secret 2") > 0,
			     "%d: refused for the stranger's sake", i);
		zassert_true(onrp_node_send(&v, ONRP_NODE_BACKEND, ONRP_NODE_ENDPOINT_APP,
					    ONRP_NODE_QOS_1, up, sizeof(up)) > 0);
		onrp_sim_run_for(&w, MS(4000));
	}
	onrp_sim_run_for(&w, MS(10000));
	zassert_equal(s_v.n, 6, "the member got %u", s_v.n);
	zassert_equal(s_x.n, 0, "the stranger read %u", s_x.n);
	zassert_equal(s_sink.n, 5, "the member's own arrive once each");
	zassert_equal(s_sink.joins, 0);

	/* The join's messages, and only those, go over its link. */
	zassert_true(onrp_sink_join_send(&sink, V_ID, "answer", 6) > 0);
	onrp_sim_run_for(&w, MS(4000));
	zassert_equal(s_x.n, 1);
	zassert_mem_equal(s_x.last, "answer", 6);
	zassert_equal(s_v.n, 6);
	zassert_true(onrp_node_send(&x, ONRP_NODE_BACKEND, ONRP_CVG_EP_COJP, ONRP_NODE_QOS_0,
				    "request", 7) > 0);
	zassert_true(onrp_node_send(&x, ONRP_NODE_BACKEND, ONRP_NODE_ENDPOINT_APP, ONRP_NODE_QOS_0,
				    "forged", 6) > 0);
	onrp_sim_run_for(&w, MS(6000));
	zassert_equal(s_sink.n, 6, "its join message, nothing on another endpoint");
	zassert_equal(s_sink.joins, 1, "marked as a join's");
	zassert_mem_equal(s_sink.last, "request", 7);
	/* No join link: nothing goes. */
	zassert_equal(onrp_sink_join_send(&sink, ROUTER_ID, "answer", 6), -EPERM);
	zassert_equal(onrp_sink_join_send(&sink, 0x777, "answer", 6), -EPERM);
}

/* The member is off, its router has forgotten it: the stranger asks the
 * router in its name. */
ZTEST(mesh_stranger, test_names_a_member_at_its_router)
{
	world(43, V_ID, TEST_CHANNEL(1));
	zassert_ok(onrp_node_stop(&v));
	onrp_sim_run_for(&w, MS(60000));
	stranger_comes(false);
	zassert_true(onrp_mac_link_pledge(router.ft, V_ID));
	for (int i = 0; i < 5; i++) {
		(void)to_v(i & 1 ? ONRP_NODE_QOS_1 : ONRP_NODE_QOS_0, "secret");
		onrp_sim_run_for(&w, MS(4000));
	}
	onrp_sim_run_for(&w, MS(20000));
	zassert_equal(s_x.n, 0, "the stranger read %u", s_x.n);
	/* The member comes back: what waits for it arrives. */
	zassert_ok(onrp_node_start(&v));
	onrp_sim_run_for(&w, MS(90000));
	zassert_true(s_v.up);
	zassert_equal(s_v.n, 2, "both QoS 1 messages, %u", s_v.n);
	zassert_equal(s_x.n, 0);
}

/* A QoS 1 message waits for a member out of reach; the stranger, under its
 * name at the sink, says it has it. */
ZTEST(mesh_stranger, test_confirms_for_nobody)
{
	uint8_t fb[16], pdu[64];
	const struct onrp_net_txq *q = NULL;
	struct onrp_dlc_route r = {
		.qos = ONRP_DLC_QOS_LOW, .hops = ONRP_DLC_HOPS_COUNT, .hop_count = 1,
		.dest_add = ONRP_DLC_ADDR_TO_BACKEND, .type = ONRP_DLC_ROUTE_UPLINK, .src = V_ID,
	};
	int k, o;

	world(44, V_ID, TEST_CHANNEL(0));
	onrp_sim_link_loss_set(&w, d_router, d_v, ONRP_SIM_LOSS_BLOCKED);
	zassert_true(to_v(ONRP_NODE_QOS_1, "open the valve") > 0);
	stranger_comes(false);
	for (unsigned int i = 0; i < ONRP_NET_TX_BUFS; i++) {
		q = sink.net.tx[i].used && sink.net.tx[i].dst == V_ID ? &sink.net.tx[i] : q;
	}
	zassert_not_null(q, "it waits");
	k = onrp_cvg_arq_fb_encode(q->ep, false, q->cvg_sn, fb, sizeof(fb));
	o = onrp_dlc_hdr1_encode(true, ONRP_DLC_SI_COMPLETE, 5, 0, pdu, sizeof(pdu));
	o += onrp_dlc_route_encode(&r, &pdu[o], sizeof(pdu) - (size_t)o);
	memcpy(&pdu[o], fb, (size_t)k);
	zassert_true(onrp_mac_data_send(x.pt, 0, pdu, (size_t)(o + k)) > 0);
	onrp_sim_run_for(&w, MS(6000));
	zassert_true(sink.net.stats.join_only >= 1, "it came, and was dropped");
	zassert_equal(s_sink.ok, 0, "no delivery reported");
	onrp_sim_link_loss_set(&w, d_router, d_v, 140); /* 70 dB */
	onrp_sim_run_for(&w, MS(90000));
	zassert_equal(s_v.n, 1, "the member has it once it is back");
	zassert_equal(s_sink.ok, 1);
	zassert_equal(s_x.n, 0);
}

ZTEST_SUITE(mesh_stranger, NULL, NULL, NULL, NULL, NULL);
