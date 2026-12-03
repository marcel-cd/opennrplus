// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * Plan 4.5a: uplink over hops in a line — gateway, three routers, a leaf,
 * 20 m apart, every cell on its own channel, the roles set by hand. Each
 * router is a PT and an FT on one radio; its cell follows its parent's
 * frames and keeps its slot with the parent free (onrp_mac_ft_follow()).
 * Every node reports every 5 s; all of it reaches the gateway, the
 * leaf's over 4 hops.
 */

#include <zephyr/ztest.h>

#include "mesh_net.h"
#include "scenario.h"

static struct onrp_sim w;

ZTEST(mesh_line, test_four_hops)
{
	struct mesh *m;
	int gw, r[3], leaf;

	world_init(&w, 45, 0);
	m = mesh_init(&w);
	gw = mesh_gw(m, 0, 0, TEST_CHANNEL(0));
	r[0] = mesh_router(m, 20, 0, TEST_CHANNEL(0), TEST_CHANNEL(1));
	r[1] = mesh_router(m, 40, 0, TEST_CHANNEL(1), TEST_CHANNEL(2));
	r[2] = mesh_router(m, 60, 0, TEST_CHANNEL(2), TEST_CHANNEL(3));
	leaf = mesh_leaf(m, 80, 0, TEST_CHANNEL(3));
	mesh_start(m);

	/* Up: every router waits for its parent's beacons, then beacons. */
	mesh_run(m, 60000, 5000);
	mesh_print(m);
	zassert_equal(mesh_parent(m, r[0]), gw);
	zassert_equal(mesh_parent(m, r[1]), r[0]);
	zassert_equal(mesh_parent(m, r[2]), r[1]);
	zassert_equal(mesh_parent(m, leaf), r[2]);

	/* Two minutes of reports: each one there, over its number of hops. */
	for (int i = 1; i < m->n; i++) {
		m->node[i].got = 0;
		m->node[i].max_gap = 0;
	}
	mesh_run(m, 120000, 5000);
	mesh_print(m);
	for (int i = 1; i < m->n; i++) {
		const struct mesh_node *nd = &m->node[i];

		zassert_true(nd->got >= 22, "node %d: %u reports", i, nd->got);
		zassert_equal(nd->hops, i, "node %d: %u hops", i, nd->hops);
		zassert_equal(nd->sent_lost, 0, "node %d lost %u", i, nd->sent_lost);
	}
	mesh_check(m);
	zassert_equal(onrp_sim_overflows(&w), 0);
}

/* The same line with every clock off by up to the standard's limit
 * under extreme conditions, ±15 ppm (TS 103 636-2: ±10 normal, ±15
 * extreme): each router runs its cell at its parent's rate, so its slot
 * with the parent stays where its cell keeps it free, and its children
 * follow it. Ten minutes of reports, none missing. */
ZTEST(mesh_line, test_drift)
{
	static const int32_t ppm[] = {0, 15, -15, 10, -10};
	struct mesh *m;

	world_init(&w, 46, 0);
	m = mesh_init(&w);
	(void)mesh_gw(m, 0, 0, TEST_CHANNEL(0));
	(void)mesh_router(m, 20, 0, TEST_CHANNEL(0), TEST_CHANNEL(1));
	(void)mesh_router(m, 40, 0, TEST_CHANNEL(1), TEST_CHANNEL(2));
	(void)mesh_router(m, 60, 0, TEST_CHANNEL(2), TEST_CHANNEL(3));
	(void)mesh_leaf(m, 80, 0, TEST_CHANNEL(3));
	for (int i = 0; i < m->n; i++) {
		zassert_ok(onrp_sim_node_clock_set(&w, m->node[i].ix, 1000U * (uint64_t)i,
						   ONRP_SIM_PPM(ppm[i])));
	}
	mesh_start(m);
	mesh_run(m, 60000, 10000);
	for (int i = 1; i < m->n; i++) {
		zassert_equal(mesh_parent(m, i), i - 1, "node %d", i);
		m->node[i].got = 0;
		m->node[i].max_gap = 0;
	}
	mesh_run(m, 600000, 10000);
	mesh_print(m);
	for (int i = 1; i < m->n; i++) {
		const struct mesh_node *nd = &m->node[i];

		zassert_true(nd->got >= 59, "node %d: %u reports", i, nd->got);
		zassert_true(nd->max_gap <= MS(10000) + MS(2000), "node %d: a gap of %llu ms", i,
			     (unsigned long long)(nd->max_gap / ONRP_PHY_TICKS_PER_MS));
		zassert_equal(nd->sent_lost, 0, "node %d lost %u", i, nd->sent_lost);
	}
	mesh_check(m);
	zassert_equal(onrp_sim_overflows(&w), 0);
}

ZTEST_SUITE(mesh_line, NULL, NULL, NULL, NULL, NULL);
