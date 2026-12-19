// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * A received message's delay_ms (<onrp/node_types.h>; the Delay field,
 * TS 103 636-5 5.3.4) against the world's time: a gateway, two routers
 * and a leaf in a line, every clock off by a few ppm. Each node on the
 * way adds its time with the message and the wait for its link's next
 * occurrence (onrp_mac_data_wait_us()); the receiver of a HARQ
 * retransmission the occurrences before it (the block's RV).
 */

#include <string.h>

#include <zephyr/ztest.h>

#include "mesh_net.h"
#include "scenario.h"

#define GW   0
#define R1   1
#define R2   2
#define LEAF 3

/* How far delay_ms may be from the world's time, ms: the rounding (the
 * simulated nodes take no time to work). */
#define NEAR_MS 2

static struct onrp_sim w;

static struct mesh *setup(uint64_t seed)
{
	struct mesh *m;

	world_init(&w, seed, 0);
	m = mesh_init(&w);
	(void)mesh_gw(m, 0, 0, TEST_CHANNEL(0));
	(void)mesh_router(m, 20, 0, TEST_CHANNEL(0), TEST_CHANNEL(1));
	(void)mesh_router(m, 40, 0, TEST_CHANNEL(1), TEST_CHANNEL(2));
	(void)mesh_leaf(m, 60, 0, TEST_CHANNEL(2));
	for (int i = 0; i < m->n; i++) {
		zassert_ok(onrp_sim_node_clock_set(&w, m->node[i].ix, 777U * (uint64_t)i,
						   ONRP_SIM_PPM((i * 7) % 21 - 10)));
	}
	mesh_start(m);
	mesh_run(m, 60000, 5000);
	zassert_equal(mesh_parent(m, LEAF), R2);
	zassert_equal(mesh_parent(m, R2), R1);
	zassert_equal(mesh_parent(m, R1), GW);
	for (int i = 1; i < m->n; i++) {
		m->node[i].got = 0;
		m->node[i].delay_under = m->node[i].delay_over = 0;
	}
	return m;
}

static void print(const struct mesh *m, const char *what)
{
	for (int i = 1; i < m->n; i++) {
		const struct mesh_node *nd = &m->node[i];

		printf("mesh delay, %s: node %d, %u hops, %u reports, the last %d ms on its way; "
		       "delay_ms at most %d ms under, %d ms over\n",
		       what, i, nd->hops, (unsigned int)nd->got, (int)nd->delay_ms,
		       (int)nd->delay_under, (int)nd->delay_over);
	}
}

/* Reports at a pace that meets the links' occurrences everywhere in their
 * period: each one's delay_ms is its time on the way. */
ZTEST(mesh_delay, test_uplink)
{
	struct mesh *m = setup(201);

	mesh_run(m, 150000, 3730);
	print(m, "uplink");
	for (int i = 1; i < m->n; i++) {
		const struct mesh_node *nd = &m->node[i];

		zassert_true(nd->got >= 35, "node %d: %u reports", i, (unsigned int)nd->got);
		zassert_equal(nd->hops, i);
		zassert_true(nd->delay_under <= NEAR_MS, "node %d: %d ms under", i,
			     (int)nd->delay_under);
		zassert_true(nd->delay_over <= NEAR_MS, "node %d: %d ms over", i,
			     (int)nd->delay_over);
	}
	mesh_check(m);
}

/* A block the parent could not read goes again in the link's next
 * occurrence: the receiver counts that occurrence (the block's RV). */
ZTEST(mesh_delay, test_repeated_block)
{
	struct mesh *m = setup(202);
	const struct onrp_mac_stats *st = &m->node[LEAF].dev.pt->stats;
	uint32_t retx = st->data.retx;

	for (int i = 0; i < 10; i++) {
		onrp_sim_run_for(&w, MS(1900));
		onrp_sim_payload_drop(&w, m->node[LEAF].ix, 1);
		mesh_run(m, 3730, 3730);
	}
	mesh_run(m, 5000, 5000);
	print(m, "a block again");
	zassert_true(st->data.retx >= retx + 5U, "%u retransmissions",
		     (unsigned int)(st->data.retx - retx));
	zassert_true(m->node[LEAF].got >= 10, "%u reports", (unsigned int)m->node[LEAF].got);
	zassert_true(m->node[LEAF].delay_under <= NEAR_MS, "%d ms under",
		     (int)m->node[LEAF].delay_under);
	zassert_true(m->node[LEAF].delay_over <= NEAR_MS, "%d ms over",
		     (int)m->node[LEAF].delay_over);
}

/* A message from the gateway to the leaf: its time from the gateway. */
ZTEST(mesh_delay, test_downlink)
{
	struct mesh *m = setup(203);
	struct mesh_node *leaf = &m->node[LEAF];

	mesh_run(m, 30000, 5000); /* the leaf registered with the gateway */
	for (int i = 0; i < 8; i++) {
		uint32_t was = leaf->dl_got;
		uint64_t t0;
		int32_t on_way;

		onrp_sim_run_for(&w, MS(1337));
		t0 = onrp_sim_now(&w);
		zassert_true(onrp_node_send(&m->node[GW].dev, leaf->long_id, ONRP_NODE_ENDPOINT_APP,
					    ONRP_NODE_QOS_0, (const uint8_t *)"down", 4) > 0);
		for (int s = 0; s < 20 && leaf->dl_got == was; s++) {
			mesh_run(m, 1000, 5000);
		}
		zassert_equal(leaf->dl_got, was + 1U, "downlink %d", i);
		on_way = (int32_t)((leaf->dl_at - t0) / MS(1));
		printf("mesh delay, downlink %d: %d ms on its way, delay_ms %d, %u hops\n", i,
		       (int)on_way, (int)leaf->dl_delay_ms, leaf->dl_hops);
		zassert_within(leaf->dl_delay_ms, on_way, NEAR_MS);
	}
	mesh_check(m);
}

/* The same with the leaf's block lost once on the last hop: its parent
 * sends it again, the leaf counts the time between. */
ZTEST(mesh_delay, test_downlink_repeated)
{
	struct mesh *m = setup(204);
	struct mesh_node *leaf = &m->node[LEAF];
	const struct onrp_mac *ft = m->node[R2].dev.ft;

	mesh_run(m, 30000, 5000);
	for (int i = 0; i < 6; i++) {
		uint32_t was = leaf->dl_got, tbs, retx = ft->stats.data.retx;
		uint64_t t0;
		int32_t on_way;

		onrp_sim_run_for(&w, MS(1700));
		t0 = onrp_sim_now(&w);
		zassert_true(onrp_node_send(&m->node[GW].dev, leaf->long_id, ONRP_NODE_ENDPOINT_APP,
					    ONRP_NODE_QOS_0, (const uint8_t *)"down", 4) > 0);
		/* With the leaf's parent: its next block fails at the leaf. */
		for (int s = 0; s < 2000 && onrp_mac_data_wait_us(ft, leaf->long_id) < 1000000U &&
				!m->node[R2].dev.net.fwd[0].used; s++) {
			onrp_sim_run_for(&w, MS(1));
		}
		tbs = ft->stats.data.tbs;
		onrp_sim_payload_drop(&w, m->node[R2].ix, 255);
		for (int s = 0; s < 2000 && ft->stats.data.tbs == tbs; s++) {
			onrp_sim_run_for(&w, MS(1));
		}
		onrp_sim_run_for(&w, MS(15));
		onrp_sim_payload_drop(&w, m->node[R2].ix, 0);
		for (int s = 0; s < 20 && leaf->dl_got == was; s++) {
			mesh_run(m, 1000, 5000);
		}
		zassert_equal(leaf->dl_got, was + 1U, "downlink %d", i);
		on_way = (int32_t)((leaf->dl_at - t0) / MS(1));
		printf("mesh delay, downlink %d again (%u retransmissions): %d ms on its way, "
		       "delay_ms %d\n", i, (unsigned int)(ft->stats.data.retx - retx), (int)on_way,
		       (int)leaf->dl_delay_ms);
		zassert_within(leaf->dl_delay_ms, on_way, NEAR_MS);
	}
}

/* Links without an allocation: up in the parent's next door,
 * down at once to a node that always listens. The backoff is not counted:
 * under a millisecond here. */
static const struct onrp_airtime_profile listening = {
	.id = 8,
	.name = "mains",
	.label = "Mains nodes, no slot",
	.link = {.repetition = 0, .length = ONRP_AIRTIME_LENGTH_NETWORK, .listen_every = 1,
		 .always_listen = true},
};

static const struct onrp_airtime_profile *all_listen(const struct onrp_airtime_who *who)
{
	return who->pledge ? NULL : who->ft_mode ? &test_router : &listening;
}

ZTEST(mesh_delay, test_random_access)
{
	struct mesh_node *leaf;
	struct mesh *m;

	world_init(&w, 205, 0);
	onrp_airtime_selector_set(all_listen);
	zassert_ok(onrp_airtime_profile_register(&listening));
	m = mesh_init(&w);
	(void)mesh_gw(m, 0, 0, TEST_CHANNEL(0));
	(void)mesh_router(m, 20, 0, TEST_CHANNEL(0), TEST_CHANNEL(1));
	(void)mesh_leaf(m, 40, 0, TEST_CHANNEL(1));
	leaf = &m->node[2];
	mesh_start(m);
	mesh_run(m, 60000, 5000);
	zassert_equal(mesh_parent(m, 2), 1);
	zassert_false(leaf->dev.pt->pt->as.alloc.valid, "its link has no allocation");
	leaf->got = 0;
	leaf->delay_under = leaf->delay_over = 0;

	mesh_run(m, 150000, 3730);
	print(m, "random access");
	zassert_true(leaf->got >= 35, "%u reports", (unsigned int)leaf->got);
	zassert_true(leaf->dev.pt->stats.data.ra_tx >= 35U);
	zassert_true(leaf->delay_under <= NEAR_MS, "%d ms under", (int)leaf->delay_under);
	zassert_true(leaf->delay_over <= NEAR_MS, "%d ms over", (int)leaf->delay_over);
	for (int i = 0; i < 5; i++) {
		uint32_t was = leaf->dl_got;
		uint64_t t0;
		int32_t on_way;

		onrp_sim_run_for(&w, MS(1337));
		t0 = onrp_sim_now(&w);
		zassert_true(onrp_node_send(&m->node[GW].dev, leaf->long_id, ONRP_NODE_ENDPOINT_APP,
					    ONRP_NODE_QOS_0, (const uint8_t *)"down", 4) > 0);
		for (int s = 0; s < 20 && leaf->dl_got == was; s++) {
			mesh_run(m, 1000, 5000);
		}
		zassert_equal(leaf->dl_got, was + 1U, "downlink %d", i);
		on_way = (int32_t)((leaf->dl_at - t0) / MS(1));
		printf("mesh delay, random access, downlink %d: %d ms on its way, delay_ms %d\n", i,
		       (int)on_way, (int)leaf->dl_delay_ms);
		zassert_within(leaf->dl_delay_ms, on_way, NEAR_MS);
	}
}

ZTEST_SUITE(mesh_delay, NULL, NULL, NULL, NULL, NULL);
