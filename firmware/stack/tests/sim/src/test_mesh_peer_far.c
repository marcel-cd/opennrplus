// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * Rule D2: a message from a node to a node under another gateway of the
 * network. Two sinks, GA and GB, each with nodes next to it (A1, A2 under
 * GA, B1 under GB), the two sides out of each other's reach. The test is
 * the two gateway hosts and the cloud: what GA's app gets with `to` set
 * it holds a while and gives to GB (onrp_sink_send_from()), its age
 * grown by the hold; what GB's sent hook says it tells GA
 * (onrp_sink_tell()).
 *  - A1 to B1 and back, QoS 1 and 0: once, from the sender, the hops up
 *    and down, the delay with the hold; the sender told delivered.
 *  - A1 to A2 stays under GA: the app sees nothing of it.
 *  - Held past its life: GB does not take it, A1 hears not delivered.
 *  - Other gateways off: nothing to the app, not delivered.
 */

#include <string.h>

#include <zephyr/ztest.h>

#include <onrp/sim/node_env.h>
#include <onrp/sink.h>

#include "scenario.h"

#define GA_ID 0x00000100U
#define GB_ID 0x00000110U
#define A1_ID 0x00000201U
#define A2_ID 0x00000202U
#define B1_ID 0x00000211U

enum { GA, GB, A1, A2, B1, N };

static struct onrp_sim w;
static struct onrp_node dev[N];
static unsigned int got[N], ok[N], lost[N], away[N];
static uint32_t got_from[N];
static uint8_t got_hops[N];
static int32_t got_delay[N];

/* The cloud: one message between the gateways, held until its time. */
static struct {
	struct onrp_node_msg m;
	uint8_t data[64];
	int to_gw;        /* the sink it goes to */
	uint64_t at_ms;   /* given then */
	int handle;       /* that sink's handle */
	int from_gw;      /* the sink that told it */
} cl;
static uint32_t hold_ms;

static void on_data(void *u, const struct onrp_node_msg *m)
{
	int k = (int)(intptr_t)u;

	if (m->to != 0U) {
		away[k]++;
		cl.m = *m;
		memcpy(cl.data, m->data, MIN(m->len, sizeof(cl.data)));
		cl.m.data = cl.data;
		cl.to_gw = k == GA ? GB : GA;
		cl.from_gw = k;
		cl.at_ms = onrp_sim_now(&w) / ONRP_PHY_TICKS_PER_MS + hold_ms;
		return;
	}
	got[k]++;
	got_from[k] = m->from;
	got_hops[k] = m->hops;
	got_delay[k] = m->delay_ms;
}

static void on_sent(void *u, int handle, bool delivered)
{
	int k = (int)(intptr_t)u;

	if ((k == GA || k == GB) && handle == cl.handle && cl.handle > 0) {
		cl.handle = 0;
		if (cl.m.qos == ONRP_NODE_QOS_1) {
			zassert_ok(onrp_sink_tell(&dev[cl.from_gw], cl.m.from, cl.m.num, delivered));
		}
		return;
	}
	ok[k] += delivered;
	lost[k] += !delivered;
}

/* The cloud's turn: a message held until its time goes to the other sink. */
static void cloud(void)
{
	struct onrp_node_msg m;

	if (cl.at_ms == 0U || onrp_sim_now(&w) / ONRP_PHY_TICKS_PER_MS < cl.at_ms) {
		return;
	}
	m = cl.m;
	m.delay_ms += (int32_t)hold_ms; /* its age: the hold added */
	cl.at_ms = 0;
	cl.handle = onrp_sink_send_from(&dev[cl.to_gw], &m);
	if (cl.handle == -ETIMEDOUT && m.qos == ONRP_NODE_QOS_1) {
		zassert_ok(onrp_sink_tell(&dev[cl.from_gw], m.from, m.num, false));
	}
}

static void run(uint32_t ms)
{
	for (uint32_t t = 0; t < ms; t += 100U) {
		onrp_sim_run_for(&w, MS(100));
		cloud();
	}
}

static void add(int k, uint32_t id, int d, uint16_t cell)
{
	static const uint16_t eps[] = {ONRP_NODE_ENDPOINT_APP};
	static const struct onrp_node_hooks h = {.received = on_data, .sent = on_sent};
	struct onrp_mac_cfg cfg = cfg_firmware();
	const struct onrp_node_cfg nc = {
		.role = cell != 0U ? ONRP_NODE_ROLE_SINK : ONRP_NODE_ROLE_NODE,
		.long_id = id,
		.channel = cell,
		.settings = &cfg,
		.endpoints = eps,
		.endpoint_count = 1,
		.hooks = &h,
		.user = (void *)(intptr_t)k,
	};
	const struct onrp_sim_node_env_cfg ec = {.fixed = test_fixed, .phy = test_phy_cfg()};

	cfg.radio.channel = 0;
	zassert_ok(onrp_sim_node_env(&w, d, &dev[k], &nc, &ec));
	zassert_ok(onrp_node_keys_set(&dev[k], 0, test_cipher_key, test_integrity_key));
}

static void setup(uint64_t seed, bool others)
{
	int d[N];

	world_init(&w, seed, 0);
	memset(&cl, 0, sizeof(cl));
	memset(got, 0, sizeof(got));
	memset(ok, 0, sizeof(ok));
	memset(lost, 0, sizeof(lost));
	memset(away, 0, sizeof(away));
	hold_ms = 2000U;
	d[GA] = node_at(&w, 0, 0);
	d[A1] = node_at(&w, 20, 0);
	d[A2] = node_at(&w, 0, 20);
	d[GB] = node_at(&w, 400, 0);
	d[B1] = node_at(&w, 420, 0);
	for (int a = GA; a < N; a++) {
		for (int b = GA; b < N; b++) {
			if ((a == GB || a == B1) != (b == GB || b == B1)) {
				onrp_sim_link_loss_set(&w, d[a], d[b], ONRP_SIM_LOSS_BLOCKED);
			}
		}
	}
	add(GA, GA_ID, d[GA], TEST_CHANNEL(0));
	add(GB, GB_ID, d[GB], TEST_CHANNEL(4));
	add(A1, A1_ID, d[A1], 0);
	add(A2, A2_ID, d[A2], 0);
	add(B1, B1_ID, d[B1], 0);
	for (int k = GA; k < N; k++) {
		zassert_ok(onrp_node_start(&dev[k]));
	}
	zassert_ok(onrp_sink_other_gateways_set(&dev[GA], others));
	zassert_ok(onrp_sink_other_gateways_set(&dev[GB], others));
	zassert_equal(onrp_sink_other_gateways_set(&dev[A1], true), -EINVAL, "a sink's only");
	run(60000);
	zassert_equal(dev[A1].pt->pt->ft.long_id, GA_ID);
	zassert_equal(dev[B1].pt->pt->ft.long_id, GB_ID);
}

static int send(int k, uint32_t to, enum onrp_node_qos qos)
{
	static const uint8_t p[20] = {1, 2, 3};

	return onrp_node_send(&dev[k], to, ONRP_NODE_ENDPOINT_APP, qos, p, sizeof(p));
}

ZTEST(mesh_peer_far, test_other_gateway)
{
	setup(91, true);
	zassert_true(send(A1, B1_ID, ONRP_NODE_QOS_1) > 0);
	run(20000);
	TC_PRINT("A1 to B1 under the other gateway: got %u from 0x%08x, %u hops, %d ms; A1 told "
		 "%u/%u; GA handed on %u\n",
		 got[B1], (unsigned int)got_from[B1], got_hops[B1], (int)got_delay[B1], ok[A1],
		 lost[A1], (unsigned int)dev[GA].peer.away);
	zassert_equal(got[B1], 1, "once");
	zassert_equal(got_from[B1], A1_ID);
	zassert_equal(got_hops[B1], 2, "up one, down one");
	zassert_true(got_delay[B1] >= (int32_t)hold_ms && got_delay[B1] < 10000,
		     "the whole way's delay, the hold in it");
	zassert_equal(ok[A1], 1, "A1 told delivered");
	zassert_equal(lost[A1], 0);
	zassert_equal(away[GA], 1);
	zassert_equal(got[GA] + got[GB], 0, "nothing else for the sinks' apps");

	zassert_true(send(B1, A1_ID, ONRP_NODE_QOS_0) > 0, "back, QoS 0");
	run(20000);
	zassert_equal(got[A1], 1);
	zassert_equal(got_from[A1], B1_ID);
	zassert_equal(ok[B1], 1, "QoS 0: done when the way up is");

	zassert_true(send(A1, A2_ID, ONRP_NODE_QOS_1) > 0, "under the same gateway");
	run(20000);
	zassert_equal(got[A2], 1);
	zassert_equal(ok[A1], 2);
	zassert_equal(away[GA], 1, "turned at GA, not handed on");
}

ZTEST(mesh_peer_far, test_held_too_long)
{
	setup(92, true);
	hold_ms = dev[GA].net.cfg.arq_life_ms;
	zassert_true(send(A1, B1_ID, ONRP_NODE_QOS_1) > 0);
	run(hold_ms + 20000U);
	TC_PRINT("held past its life: B1 got %u, A1 told %u/%u\n", got[B1], ok[A1], lost[A1]);
	zassert_equal(got[B1], 0, "its life over: not sent down");
	zassert_equal(lost[A1], 1, "A1 told not delivered");
	zassert_equal(ok[A1], 0);
}

ZTEST(mesh_peer_far, test_off)
{
	uint32_t life_ms;

	setup(93, false);
	life_ms = dev[A1].net.cfg.arq_life_ms;
	zassert_true(send(A1, B1_ID, ONRP_NODE_QOS_1) > 0);
	run(life_ms + ONRP_NODE_PEER_GRACE_MS);
	TC_PRINT("other gateways off: GA's app got %u, B1 %u, A1 told %u/%u\n", away[GA], got[B1],
		 ok[A1], lost[A1]);
	zassert_equal(away[GA], 0, "not to the app");
	zassert_equal(got[B1], 0);
	zassert_equal(lost[A1], 1, "not delivered");
}

ZTEST_SUITE(mesh_peer_far, NULL, NULL, NULL, NULL, NULL);
