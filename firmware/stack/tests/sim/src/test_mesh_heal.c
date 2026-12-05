// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * Plan 4.5c-1: a router dies (rules L1, H1, T3 a-c). The gateway; A and
 * B near it, both made routers; C out of the gateway's reach, a child of
 * one of them and a router itself; D hears only C.
 *  - Another in range: C's parent dies. C says "no route", keeps its
 *    cell and its children, searches in the time its cell leaves (T3 a),
 *    finds the other and associates there with its cell kept (T3 b, c):
 *    D notices nothing.
 *  - None in range: both die. C holds D for mesh.orphan_hold_s, then
 *    lets it go (cause "not operating in FT mode") and stops its cell.
 * Every run: no overlap, nothing late, no window refused; no loop.
 */

#include <stdio.h>

#include <zephyr/ztest.h>

#include "mesh_net.h"
#include "scenario.h"

#define A 1
#define B 2
#define C 3
#define D 4

static struct onrp_sim w;

static void block(struct mesh *m, int a, int b)
{
	onrp_sim_link_loss_set(&w, m->node[a].ix, m->node[b].ix, ONRP_SIM_LOSS_BLOCKED);
}

static struct mesh *setup(uint64_t seed)
{
	struct mesh *m;

	world_init(&w, seed, 0);
	m = mesh_init(&w);
	m->routers_per_parent = 3;
	m->router_idle_s = 65535; /* routers stay (choice b is test_mesh_who's) */
	(void)mesh_gw(m, 0, 0, TEST_CHANNEL(0));
	(void)mesh_capable(m, 40, 0, 0, 0);
	(void)mesh_capable(m, 40, 30, 0, 0);
	(void)mesh_capable(m, 90, 15, 0, 0);
	(void)mesh_leaf(m, 130, 15, 0);
	block(m, 0, C);
	block(m, 0, D);
	block(m, A, D);
	block(m, B, D);
	for (int i = 0; i < m->n; i++) {
		zassert_ok(onrp_sim_node_clock_set(&w, m->node[i].ix, 555U * (uint64_t)i,
						   ONRP_SIM_PPM((i * 7) % 21 - 10)));
	}
	mesh_start(m);
	/* A, B made routers, C joins one and is made a router, D joins C. */
	for (int s = 0; s < 400 && mesh_parent(m, D) != C; s += 10) {
		mesh_run(m, 10000, 5000);
	}
	zassert_equal(mesh_parent(m, D), C, "D under C");
	zassert_true(m->node[C].dev.ft->running, "C routes");
	mesh_run(m, 30000, 5000);
	return m;
}

static void reset_counts(struct mesh *m)
{
	for (int i = 1; i < m->n; i++) {
		m->node[i].got = 0;
		m->node[i].max_gap = 0;
	}
}

ZTEST(mesh_heal, test_router_dies_another_in_range)
{
	struct mesh *m = setup(101);
	int p = mesh_parent(m, C), q = p == A ? B : A;
	uint64_t t0;

	reset_counts(m);
	t0 = onrp_sim_now(&w);
	mesh_stop_node(m, p);
	for (int s = 0; s < 120 && mesh_parent(m, C) != q; s += 5) {
		mesh_run(m, 5000, 5000);
	}
	printf("mesh heal: C (under %d) back under %d after %llu ms; D: lost %u, longest gap "
	       "%llu ms, %u reports; C's children moved %u, its beacons skipped %u\n",
	       p, mesh_parent(m, C),
	       (unsigned long long)((m->node[C].assoc_at - t0) / ONRP_PHY_TICKS_PER_MS),
	       (unsigned int)m->node[D].dev.pt->stats.lost,
	       (unsigned long long)(m->node[D].max_gap / ONRP_PHY_TICKS_PER_MS), m->node[D].got,
	       (unsigned int)m->node[C].dev.ft->stats.moved,
	       (unsigned int)m->node[C].dev.pt->stats.claim_skip);
	zassert_equal(mesh_parent(m, C), q, "C found the other router");
	mesh_run(m, 60000, 5000);
	printf("mesh heal: D a minute later: %u reports in all, longest gap %llu ms, %u lost; "
	       "C forwarded %u, lost %u\n",
	       m->node[D].got, (unsigned long long)(m->node[D].max_gap / ONRP_PHY_TICKS_PER_MS),
	       (unsigned int)m->node[D].sent_lost, (unsigned int)m->node[C].dev.net.stats.fwd_out,
	       (unsigned int)m->node[C].dev.net.stats.fwd_lost);
	zassert_true(m->node[D].got >= 12, "D's reports came through: %u", m->node[D].got);
	zassert_equal(mesh_parent(m, D), C, "D stayed with C");
	zassert_equal(m->node[D].dev.pt->stats.lost, 0, "D noticed nothing");
	zassert_equal(m->node[C].dev.ft->stats.let_go, 0);
	zassert_equal(mesh_loops(m), 0);
	mesh_check(m);
	zassert_equal(onrp_sim_overflows(&w), 0);
}

ZTEST(mesh_heal, test_router_dies_none_in_range)
{
	struct mesh *m = setup(102);
	uint64_t t0;

	t0 = onrp_sim_now(&w);
	mesh_stop_node(m, A);
	mesh_stop_node(m, B);
	for (int s = 0; s < 180 && m->node[D].assoc; s += 5) {
		mesh_run(m, 5000, 5000);
	}
	printf("mesh heal, none in range: D let go after %llu ms; C let go %u, C routes %d\n",
	       (unsigned long long)((onrp_sim_now(&w) - t0) / ONRP_PHY_TICKS_PER_MS),
	       (unsigned int)m->node[C].dev.ft->stats.let_go, m->node[C].dev.ft->running);
	zassert_false(m->node[D].assoc, "D still held");
	zassert_equal(m->node[C].dev.ft->stats.let_go, 1);
	mesh_run(m, 30000, 5000);
	zassert_false(m->node[C].dev.ft->running, "C's cell stopped");
	zassert_equal(mesh_loops(m), 0);
	mesh_check(m);
	zassert_equal(onrp_sim_overflows(&w), 0);
}

ZTEST_SUITE(mesh_heal, NULL, NULL, NULL, NULL, NULL);
