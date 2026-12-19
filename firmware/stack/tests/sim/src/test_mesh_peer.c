// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * Rule D2: a message from one node to another, up to the sink and down
 * again. The sink; two nodes that may route, A and B, near it; a leaf out
 * of the sink's reach that hears both.
 *  - A to B (one cell): B gets it once, from A, over two hops; with QoS 1
 *    A is told delivered only once B has it. Neither the sink's app sees
 *    it nor its sent hook hears of it.
 *  - The leaf to a router and back, over three hops; a message longer
 *    than one block; to a leaf that sleeps between its slots.
 *  - To a node that is gone: QoS 1 not delivered within the message's
 *    life; QoS 0 is done when the way up is.
 *  - What is refused: itself, nobody, to all with QoS 1, an endpoint the
 *    app does not have;
 *    one the destination's app does not have is dropped there.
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
#define EP_X    0x0200U /* an endpoint only the leaf has */

enum { SINK, RA, RB, LEAF, N };

struct got {
	unsigned int n;
	uint32_t from;
	uint8_t hops, qos, first;
	int32_t delay_ms;
	size_t len;
	bool whole; /* every octet as sent */
};

static struct onrp_sim w;
static struct onrp_node dev[N];
static struct got got[N];
static unsigned int ok[N], lost[N];
static bool ok_after_got;   /* A told delivered when B had it already */
static bool leaf_up;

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

static void on_data(void *u, const struct onrp_node_msg *m)
{
	struct got *g = &got[(intptr_t)u];

	g->n++;
	g->from = m->from;
	g->hops = m->hops;
	g->qos = m->qos;
	g->delay_ms = m->delay_ms;
	g->len = m->len;
	g->first = m->len > 0 ? m->data[0] : 0U;
	g->whole = true;
	for (size_t i = 1; i < m->len; i++) {
		g->whole &= m->data[i] == (uint8_t)(i * 7U);
	}
}

static void on_link(void *u, enum onrp_node_link st)
{
	if ((intptr_t)u == LEAF) {
		leaf_up = st == ONRP_NODE_LINK_UP;
	}
}

static void on_sent(void *u, int handle, bool delivered)
{
	ARG_UNUSED(handle);
	ok[(intptr_t)u] += delivered;
	lost[(intptr_t)u] += !delivered;
	ok_after_got = delivered && got[RB].n > 0;
}

static void add(int k, enum onrp_node_role role, uint32_t id, int d, uint16_t cell)
{
	static const uint16_t eps[] = {ONRP_NODE_ENDPOINT_APP};
	static const uint16_t eps_leaf[] = {ONRP_NODE_ENDPOINT_APP, EP_X};
	static const struct onrp_node_hooks h = {.received = on_data, .link = on_link,
						 .sent = on_sent};
	struct onrp_mac_cfg cfg = cfg_firmware();
	const struct onrp_node_cfg nc = {
		.role = role,
		.may_route = id == A_ID || id == B_ID,
		.long_id = id,
		.channel = cell,
		.settings = &cfg,
		.endpoints = k == LEAF ? eps_leaf : eps,
		.endpoint_count = k == LEAF ? 2 : 1,
		.hooks = &h,
		.user = (void *)(intptr_t)k,
	};
	const struct onrp_sim_node_env_cfg ec = {.fixed = test_fixed, .phy = test_phy_cfg()};

	cfg.radio.channel = 0;
	zassert_ok(onrp_sim_node_env(&w, d, &dev[k], &nc, &ec));
	zassert_ok(onrp_node_keys_set(&dev[k], 0, test_cipher_key, test_integrity_key));
}

static int send(int k, uint32_t to, uint8_t first, size_t len, enum onrp_node_qos qos)
{
	static uint8_t p[1500];

	p[0] = first;
	for (size_t i = 1; i < len; i++) {
		p[i] = (uint8_t)(i * 7U);
	}
	return onrp_node_send(&dev[k], to, ONRP_NODE_ENDPOINT_APP, qos, p, len);
}

static void setup(uint64_t seed, bool leaf_sleeps)
{
	int sd, ad, bd, ld;

	world_init(&w, seed, 0);
	onrp_airtime_selector_set(select_profile);
	zassert_ok(onrp_airtime_profile_register(&listening));
	memset(got, 0, sizeof(got));
	memset(ok, 0, sizeof(ok));
	memset(lost, 0, sizeof(lost));
	ok_after_got = leaf_up = false;
	sd = node_at(&w, 0, 0);
	ad = node_at(&w, 40, 0);
	bd = node_at(&w, 40, 30);
	ld = node_at(&w, 80, 15);
	onrp_sim_link_loss_set(&w, sd, ld, ONRP_SIM_LOSS_BLOCKED);
	add(SINK, ONRP_NODE_ROLE_SINK, SINK_ID, sd, TEST_CHANNEL(0));
	add(RA, ONRP_NODE_ROLE_NODE, A_ID, ad, 0);
	add(RB, ONRP_NODE_ROLE_NODE, B_ID, bd, 0);
	add(LEAF, ONRP_NODE_ROLE_NODE, LEAF_ID, ld, 0);
	if (leaf_sleeps) {
		zassert_ok(onrp_node_power_constrained_set(&dev[LEAF], true));
	}
	for (int k = SINK; k < LEAF; k++) {
		zassert_ok(onrp_node_start(&dev[k]));
	}
	onrp_sim_run_for(&w, MS(30000));
	zassert_ok(onrp_node_start(&dev[LEAF]));
	for (int t = 0; t < 4000 && !leaf_up; t++) {
		onrp_sim_run_for(&w, MS(100));
	}
	zassert_true(leaf_up, "the leaf found a router");
	onrp_sim_run_for(&w, MS(5000));
}

/* The router the leaf hangs under. */
static int leaf_router(void)
{
	return dev[LEAF].pt->pt->ft.long_id == A_ID ? RA : RB;
}

ZTEST(mesh_peer, test_one_cell)
{
	setup(81, false);
	zassert_true(send(RA, B_ID, 1, 20, ONRP_NODE_QOS_1) > 0);
	onrp_sim_run_for(&w, MS(20000));
	TC_PRINT("A to B, QoS 1: got %u from 0x%08x, %u hops, %d ms; A told %u/%u; the sink "
		 "turned %u, its app got %u, heard %u\n",
		 got[RB].n, (unsigned int)got[RB].from, got[RB].hops, (int)got[RB].delay_ms,
		 ok[RA], lost[RA], (unsigned int)dev[SINK].peer.turned, got[SINK].n,
		 ok[SINK] + lost[SINK]);
	zassert_equal(got[RB].n, 1, "once");
	zassert_equal(got[RB].from, A_ID, "from A");
	zassert_equal(got[RB].hops, 2, "up one, down one");
	zassert_equal(got[RB].qos, ONRP_NODE_QOS_1);
	zassert_true(got[RB].whole && got[RB].len == 20);
	zassert_true(got[RB].delay_ms >= 0 && got[RB].delay_ms < 5000, "the whole way's delay");
	zassert_equal(ok[RA], 1, "A told delivered");
	zassert_true(ok_after_got, "... once B had it");
	zassert_equal(lost[RA], 0);
	zassert_equal(got[SINK].n, 0, "not the sink app's");
	zassert_equal(ok[SINK] + lost[SINK], 0, "the sink's sent hook hears nothing of it");

	zassert_true(send(RB, A_ID, 2, 1, ONRP_NODE_QOS_0) > 0);
	onrp_sim_run_for(&w, MS(10000));
	zassert_equal(got[RA].n, 1, "QoS 0 too");
	zassert_equal(got[RA].qos, ONRP_NODE_QOS_0);
	zassert_equal(ok[RB], 1, "QoS 0: done when the way up is");
}

ZTEST(mesh_peer, test_through_routers)
{
	int r;

	setup(82, false);
	r = leaf_router();
	zassert_true(send(LEAF, r == RA ? B_ID : A_ID, 3, 40, ONRP_NODE_QOS_1) > 0);
	zassert_true(send(r, LEAF_ID, 4, 600, ONRP_NODE_QOS_1) > 0, "longer than one block");
	onrp_sim_run_for(&w, MS(30000));
	TC_PRINT("leaf to the other router: %u hops; its router to the leaf: %u octets, %u hops, "
		 "whole %d; told %u + %u\n",
		 got[r == RA ? RB : RA].hops, (unsigned int)got[LEAF].len, got[LEAF].hops,
		 got[LEAF].whole, ok[LEAF], ok[r]);
	zassert_equal(got[r == RA ? RB : RA].n, 1);
	zassert_equal(got[r == RA ? RB : RA].from, LEAF_ID);
	zassert_equal(got[r == RA ? RB : RA].hops, 3, "up two, down one");
	zassert_equal(got[LEAF].n, 1);
	zassert_equal(got[LEAF].from, r == RA ? A_ID : B_ID);
	zassert_equal(got[LEAF].hops, 3, "up one, down two");
	zassert_true(got[LEAF].whole && got[LEAF].len == 600, "the long one whole");
	zassert_equal(ok[LEAF] + ok[r], 2, "both told delivered");
	zassert_equal(lost[LEAF] + lost[r], 0);
}

ZTEST(mesh_peer, test_to_a_sleeper)
{
	setup(83, true);
	zassert_true(send(RA, LEAF_ID, 5, 10, ONRP_NODE_QOS_1) > 0);
	onrp_sim_run_for(&w, MS(60000));
	TC_PRINT("to the sleeping leaf: got %u after %d ms; A told %u/%u\n", got[LEAF].n,
		 (int)got[LEAF].delay_ms, ok[RA], lost[RA]);
	zassert_equal(got[LEAF].n, 1);
	zassert_equal(ok[RA], 1);
}

ZTEST(mesh_peer, test_gone)
{
	uint32_t life_ms;

	setup(84, false);
	life_ms = dev[RA].net.cfg.arq_life_ms;
	zassert_ok(onrp_node_stop(&dev[LEAF]));
	zassert_true(send(RA, LEAF_ID, 6, 10, ONRP_NODE_QOS_1) > 0);
	zassert_true(send(RB, LEAF_ID, 7, 10, ONRP_NODE_QOS_0) > 0);
	onrp_sim_run_for(&w, MS(20000));
	zassert_equal(ok[RB], 1, "QoS 0: the way up done");
	zassert_equal(ok[RA] + lost[RA], 0, "QoS 1: still trying");
	onrp_sim_run_for(&w, MS(life_ms + ONRP_NODE_PEER_GRACE_MS));
	TC_PRINT("to a node gone: A told %u delivered, %u not, after the life (%u ms); the sink "
		 "refused %u\n",
		 ok[RA], lost[RA], (unsigned int)life_ms, (unsigned int)dev[SINK].peer.refused);
	zassert_equal(lost[RA], 1, "not delivered");
	zassert_equal(ok[RA], 0);
	zassert_equal(got[SINK].n + ok[SINK] + lost[SINK], 0, "the sink's app: nothing");
}

ZTEST(mesh_peer, test_refused)
{
	const uint8_t x = 1;

	setup(85, false);
	zassert_equal(send(RA, A_ID, 8, 1, ONRP_NODE_QOS_0), -EINVAL, "itself");
	zassert_equal(send(RA, 0, 8, 1, ONRP_NODE_QOS_0), -EINVAL, "nobody");
	zassert_equal(send(RA, ONRP_NODE_BROADCAST, 8, 1, ONRP_NODE_QOS_1), -EINVAL,
		      "to all: QoS 0 only");
	zassert_equal(send(RA, B_ID, 8, ONRP_NODE_PEER_MAX + 1U, ONRP_NODE_QOS_0), -EMSGSIZE);
	zassert_equal(onrp_node_send(&dev[RA], B_ID, EP_X, ONRP_NODE_QOS_0, &x, 1), -ENOENT,
		      "not one of A's endpoints");
	zassert_true(onrp_node_send(&dev[LEAF], A_ID, EP_X, ONRP_NODE_QOS_0, &x, 1) > 0,
		     "one of the leaf's");
	onrp_sim_run_for(&w, MS(20000));
	zassert_equal(got[RA].n, 0, "not one of A's: dropped there");
	zassert_equal(dev[RA].peer.refused, 1, "... counted");
}

ZTEST_SUITE(mesh_peer, NULL, NULL, NULL, NULL, NULL);
