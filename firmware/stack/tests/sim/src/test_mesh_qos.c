// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * Rule Q1: QoS 1 is the CVG's ARQ, end to end (TS 103 636-5
 * 6.2.2.6, 6.2.10). The sink; two nodes that may route, A and B, near it;
 * a leaf out of the sink's reach that hears both.
 *  - A message with QoS 1 arrives once and its sender is told so by the
 *    far end's ARQ Feedback, up and down, over two hops.
 *  - The leaf's router dies holding three QoS 1 and three QoS 0 messages
 *    it had confirmed on its link: the leaf finds the other router, the
 *    QoS 1 ones are sent again and arrive, each once; the QoS 0 ones are
 *    gone, and their sender was told "delivered" (that is why Q1 exists).
 *  - Nobody there (the sink off): after cvg.arq_life_ms the sender is
 *    told it was not delivered.
 */

#include <zephyr/ztest.h>

#include <onrp/mac/airtime.h>
#include <onrp/sim/node_env.h>
#include <onrp/node_net.h>

#include "scenario.h"

#define SINK_ID 0x00000100U
#define A_ID    0x00000201U
#define B_ID    0x00000202U
#define LEAF_ID 0x00000301U

static struct onrp_sim w;
static struct onrp_node sink, ra, rb, leaf;
static bool leaf_up;
static uint8_t seen[32];      /* at the sink, by the message's first octet */
static uint8_t seen_q1[32];   /* ... of them with QoS 1 */
static uint8_t at_leaf[32];
static unsigned int ok, lost; /* the leaf's sent hook */
static unsigned int sink_ok;

static const struct onrp_airtime_profile listening = {
	.id = 9,
	.name = "listening",
	.label = "Spares, no slot",
	.link = {.repetition = 0, .length = ONRP_AIRTIME_LENGTH_NETWORK, .listen_every = 1,
		 .always_listen = true},
};

static const struct onrp_airtime_profile *select_profile(const struct onrp_airtime_who *who)
{
	return who->pledge     ? NULL
	       : who->ft_mode   ? &test_router
	       : who->can_route ? &listening
				: NULL;
}

static void sink_data(void *u, const struct onrp_node_msg *m)
{
	ARG_UNUSED(u);
	zassert_equal(m->endpoint, ONRP_NODE_ENDPOINT_APP, "the app's endpoint, whatever the QoS");
	if (m->len > 0 && m->data[0] < sizeof(seen)) {
		seen[m->data[0]]++;
		seen_q1[m->data[0]] += m->qos == ONRP_NODE_QOS_1;
	}
}

static void leaf_data(void *u, const struct onrp_node_msg *m)
{
	ARG_UNUSED(u);
	if (m->len > 0 && m->data[0] < sizeof(at_leaf)) {
		at_leaf[m->data[0]]++;
	}
}

static void leaf_link(void *u, enum onrp_node_link st)
{
	ARG_UNUSED(u);
	leaf_up = st == ONRP_NODE_LINK_UP;
}

static void leaf_sent(void *u, int handle, bool delivered)
{
	ARG_UNUSED(u);
	ARG_UNUSED(handle);
	ok += delivered;
	lost += !delivered;
}

static void sink_sent(void *u, int handle, bool delivered)
{
	ARG_UNUSED(u);
	ARG_UNUSED(handle);
	sink_ok += delivered;
}

static void add(struct onrp_node *n, enum onrp_node_role role, uint32_t id, int dev, uint16_t cell)
{
	static const uint16_t eps[] = {ONRP_NODE_ENDPOINT_APP};
	static const struct onrp_node_hooks h_sink = {.received = sink_data, .sent = sink_sent};
	static const struct onrp_node_hooks h_leaf = {.received = leaf_data, .link = leaf_link,
						      .sent = leaf_sent};
	static const struct onrp_node_hooks h_none;
	struct onrp_mac_cfg cfg = cfg_firmware();
	const struct onrp_node_cfg nc = {
		.role = role,
		.may_route = id == A_ID || id == B_ID,
		.long_id = id,
		.channel = cell,
		.settings = &cfg,
		.endpoints = eps,
		.endpoint_count = 1,
		.hooks = id == SINK_ID ? &h_sink : id == LEAF_ID ? &h_leaf : &h_none,
	};
	const struct onrp_sim_node_env_cfg ec = {.fixed = test_fixed, .phy = test_phy_cfg()};

	cfg.radio.channel = 0;
	zassert_ok(onrp_sim_node_env(&w, dev, n, &nc, &ec));
	zassert_ok(onrp_node_keys_set(n, 0, test_cipher_key, test_integrity_key));
}

static void msg(struct onrp_node *n, uint32_t to, uint8_t id, enum onrp_node_qos qos)
{
	const uint8_t p[4] = {id, 0xA5, 0x5A, id};

	zassert_true(onrp_node_send(n, to, ONRP_NODE_ENDPOINT_APP,
			qos, p, sizeof(p)) > 0, "message %u", id);
}

static void until_leaf(int s)
{
	for (int t = 0; t < 10 * s && !leaf_up; t++) {
		onrp_sim_run_for(&w, MS(100));
	}
}

static void setup(uint64_t seed)
{
	int sd, ad, bd, ld;

	world_init(&w, seed, 0);
	onrp_airtime_selector_set(select_profile);
	zassert_ok(onrp_airtime_profile_register(&listening));
	memset(seen, 0, sizeof(seen));
	memset(seen_q1, 0, sizeof(seen_q1));
	memset(at_leaf, 0, sizeof(at_leaf));
	ok = lost = sink_ok = 0;
	leaf_up = false;
	sd = node_at(&w, 0, 0);
	ad = node_at(&w, 40, 0);
	bd = node_at(&w, 40, 30);
	ld = node_at(&w, 80, 15);
	onrp_sim_link_loss_set(&w, sd, ld, ONRP_SIM_LOSS_BLOCKED);
	add(&sink, ONRP_NODE_ROLE_SINK, SINK_ID, sd, TEST_CHANNEL(0));
	add(&ra, ONRP_NODE_ROLE_NODE, A_ID, ad, 0);
	add(&rb, ONRP_NODE_ROLE_NODE, B_ID, bd, 0);
	add(&leaf, ONRP_NODE_ROLE_NODE, LEAF_ID, ld, 0);
	zassert_ok(onrp_node_start(&sink));
	zassert_ok(onrp_node_start(&ra));
	zassert_ok(onrp_node_start(&rb));
	onrp_sim_run_for(&w, MS(30000));
	zassert_ok(onrp_node_start(&leaf));
	until_leaf(400);
	zassert_true(leaf_up, "the leaf found a router");
	onrp_sim_run_for(&w, MS(5000));
}

ZTEST(mesh_qos, test_qos1_up_and_down)
{
	setup(71);
	for (uint8_t i = 1; i <= 3; i++) {
		msg(&leaf, ONRP_NODE_BACKEND, i, ONRP_NODE_QOS_1);
	}
	msg(&leaf, ONRP_NODE_BACKEND, 4, ONRP_NODE_QOS_0);
	msg(&sink, LEAF_ID, 10, ONRP_NODE_QOS_1);
	onrp_sim_run_for(&w, MS(30000));
	TC_PRINT("QoS 1 up: %u %u %u at the sink, confirmed %u, lost %u; down: %u at the leaf, "
		 "confirmed %u; feedback out %u at the sink, in %u at the leaf, repeats %u\n",
		 seen[1], seen[2], seen[3], ok, lost, at_leaf[10], sink_ok,
		 (unsigned int)sink.net.stats.fb_out, (unsigned int)leaf.net.stats.fb_in,
		 (unsigned int)leaf.net.stats.arq_retx);
	for (uint8_t i = 1; i <= 3; i++) {
		zassert_equal(seen[i], 1, "message %u once", i);
		zassert_equal(seen_q1[i], 1, "... with its QoS");
	}
	zassert_equal(seen[4], 1);
	zassert_equal(seen_q1[4], 0, "QoS 0 stays QoS 0");
	zassert_equal(ok, 4, "three confirmed by the sink, one by the link");
	zassert_equal(lost, 0);
	zassert_equal(at_leaf[10], 1, "the downlink once");
	zassert_equal(sink_ok, 1, "... confirmed by the leaf");
	zassert_equal(leaf.net.stats.arq_ok, 3);
}

ZTEST(mesh_qos, test_router_dies_holding_them)
{
	struct onrp_node *p, *q;
	int sd = 0, pd;

	setup(72);
	p = leaf.pt->pt->ft.long_id == A_ID ? &ra : &rb;
	q = p == &ra ? &rb : &ra;
	pd = p == &ra ? 1 : 2;
	/* The router cannot pass them on, takes them, and dies. */
	onrp_sim_link_loss_set(&w, sd, pd, ONRP_SIM_LOSS_BLOCKED);
	for (uint8_t i = 1; i <= 3; i++) {
		msg(&leaf, ONRP_NODE_BACKEND, i, ONRP_NODE_QOS_1);
	}
	onrp_sim_run_for(&w, MS(4000));
	/* One at a time: the three QoS 1 ones keep their buffers (of 4). */
	for (uint8_t i = 4; i <= 6; i++) {
		msg(&leaf, ONRP_NODE_BACKEND, i, ONRP_NODE_QOS_0);
		onrp_sim_run_for(&w, MS(2500));
	}
	TC_PRINT("the router took %u uplinks, passed on %u; the leaf was told %u delivered\n",
		 (unsigned int)p->net.stats.fwd_in, (unsigned int)p->net.stats.fwd_out, ok);
	zassert_true(p->net.stats.fwd_in >= 6, "the router holds them");
	zassert_equal(seen[1] + seen[2] + seen[3] + seen[4] + seen[5] + seen[6], 0);
	zassert_equal(ok, 3, "QoS 0: confirmed by the link, no more");
	zassert_ok(onrp_node_stop(p));
	leaf_up = false;
	until_leaf(600);
	zassert_true(leaf_up && leaf.pt->pt->ft.long_id == q->cfg.long_id,
		     "the leaf under the other router");
	onrp_sim_run_for(&w, MS(200000));
	TC_PRINT("after the router died: QoS 1 at the sink %u %u %u (repeats %u, confirmed %u, "
		 "lost %u), QoS 0 %u %u %u\n",
		 seen[1], seen[2], seen[3], (unsigned int)leaf.net.stats.arq_retx,
		 (unsigned int)leaf.net.stats.arq_ok, (unsigned int)leaf.net.stats.arq_lost,
		 seen[4], seen[5], seen[6]);
	for (uint8_t i = 1; i <= 3; i++) {
		zassert_equal(seen[i], 1, "QoS 1 message %u arrived once", i);
	}
	zassert_equal(seen[4] + seen[5] + seen[6], 0, "QoS 0: died with the router");
	zassert_equal(ok, 6, "the three QoS 1 confirmed by the sink");
	zassert_equal(lost, 0);
}

ZTEST(mesh_qos, test_nobody_there_given_up)
{
	setup(73);
	zassert_ok(onrp_node_stop(&sink));
	msg(&leaf, ONRP_NODE_BACKEND, 1, ONRP_NODE_QOS_1);
	onrp_sim_run_for(&w, MS(290000));
	zassert_equal(ok + lost, 0, "still trying");
	onrp_sim_run_for(&w, MS(30000));
	TC_PRINT("the sink off: given up after its lifetime, %u repeat(s); told lost %u\n",
		 (unsigned int)leaf.net.stats.arq_retx, lost);
	zassert_equal(lost, 1, "told: not delivered");
	zassert_equal(ok, 0);
	zassert_equal(seen[1], 0);
}

ZTEST_SUITE(mesh_qos, NULL, NULL, NULL, NULL, NULL);
