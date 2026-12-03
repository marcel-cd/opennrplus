// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * Plan 4.5a: 30 nodes — a gateway, five routers set by hand (two below
 * the gateway, two below those, one more below), 24 leaves near their
 * parents, every cell on its own channel, clocks within ±10 ppm (TS
 * 103 636-2, normal conditions). Every node reports every 10 s; after
 * five minutes each one's reports are all at the gateway, over its
 * number of hops (up to 4), and nothing collided (rule T3).
 */

#include <zephyr/ztest.h>

#include "mesh_net.h"
#include "scenario.h"

static struct onrp_sim w;

/* A router: its parent's index in the table below, its cell's channel. */
struct spot {
	int parent;  /* -1: the gateway */
	int32_t x, y;
	int cell;    /* TEST_CHANNEL index; leaves: -1 */
};

static const struct spot routers[] = {
	{-1, 60, 0, 1},  /* R0 */
	{-1, -60, 0, 2}, /* R1 */
	{0, 120, 0, 3},  /* R2, below R0 */
	{1, -120, 0, 4}, /* R3, below R1 */
	{2, 180, 0, 5},  /* R4, below R2: its leaves are 4 hops out */
};

/* Leaves: which cell (-1 the gateway, else a router), where. */
static const struct spot leaves[] = {
	{-1, 5, 10, -1},   {-1, -5, 10, -1},  {-1, 5, -10, -1},  {-1, -5, -10, -1},
	{0, 60, 12, -1},   {0, 60, -12, -1},  {0, 70, 8, -1},    {0, 50, -8, -1},
	{1, -60, 12, -1},  {1, -60, -12, -1}, {1, -70, 8, -1},   {1, -50, -8, -1},
	{2, 120, 12, -1},  {2, 120, -12, -1}, {2, 130, 8, -1},   {2, 110, -8, -1},
	{3, -120, 12, -1}, {3, -120, -12, -1}, {3, -130, 8, -1}, {3, -110, -8, -1},
	{4, 180, 12, -1},  {4, 180, -12, -1}, {4, 190, 8, -1},   {4, 170, -8, -1},
};

ZTEST(mesh_grid, test_thirty_nodes)
{
	int rix[ARRAY_SIZE(routers)];
	int depth[MESH_MAX] = {0};
	struct mesh *m;

	world_init(&w, 47, 0);
	m = mesh_init(&w);

	int gw = mesh_gw(m, 0, 0, TEST_CHANNEL(0));

	for (size_t i = 0; i < ARRAY_SIZE(routers); i++) {
		const struct spot *s = &routers[i];
		int up = s->parent < 0 ? 0 : routers[s->parent].cell;

		rix[i] = mesh_router(m, s->x, s->y, TEST_CHANNEL(up), TEST_CHANNEL(s->cell));
		depth[rix[i]] = s->parent < 0 ? 1 : depth[rix[s->parent]] + 1;
	}
	for (size_t i = 0; i < ARRAY_SIZE(leaves); i++) {
		const struct spot *s = &leaves[i];
		int up = s->parent < 0 ? 0 : routers[s->parent].cell;
		int ix = mesh_leaf(m, s->x, s->y, TEST_CHANNEL(up));

		depth[ix] = s->parent < 0 ? 1 : depth[rix[s->parent]] + 1;
	}
	zassert_equal(m->n, 30);
	/* Crystals within ±10 ppm, spread over the nodes. */
	for (int i = 0; i < m->n; i++) {
		zassert_ok(onrp_sim_node_clock_set(&w, m->node[i].ix, 777U * (uint64_t)i,
						   ONRP_SIM_PPM((i * 7) % 21 - 10)));
	}
	mesh_start(m);

	/* Up: 90 s, then every node at its place in the tree. */
	mesh_run(m, 90000, 10000);
	mesh_print(m);
	for (size_t i = 0; i < ARRAY_SIZE(routers); i++) {
		int want = routers[i].parent < 0 ? gw : rix[routers[i].parent];

		zassert_equal(mesh_parent(m, rix[i]), want, "router %zu", i);
	}
	for (int i = 1; i < m->n; i++) {
		zassert_true(mesh_parent(m, i) >= 0, "node %d has no parent", i);
		m->node[i].got = 0;
		m->node[i].max_gap = 0;
	}

	mesh_run(m, 300000, 10000);
	mesh_print(m);
	for (int i = 1; i < m->n; i++) {
		const struct mesh_node *nd = &m->node[i];

		zassert_true(nd->got >= 29, "node %d: %u reports", i, nd->got);
		zassert_equal(nd->hops, depth[i], "node %d: %u hops, %d deep", i, nd->hops,
			      depth[i]);
		zassert_true(nd->max_gap <= MS(10000) + MS(2000), "node %d: a gap of %llu ms", i,
			     (unsigned long long)(nd->max_gap / ONRP_PHY_TICKS_PER_MS));
		zassert_equal(nd->sent_lost, 0, "node %d lost %u", i, nd->sent_lost);
	}
	mesh_check(m);
	zassert_equal(onrp_sim_overflows(&w), 0);
}

ZTEST_SUITE(mesh_grid, NULL, NULL, NULL, NULL, NULL);
