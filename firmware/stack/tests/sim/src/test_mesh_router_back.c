// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * A router back after a restart (rule E1, onrp_mac_routed_for()): the
 * gateway; node A that may route; leaf L that hears only A. The gateway
 * makes routers on need only (the first one it made gave the role back),
 * so L asks, A passes it on, A routes for L. Then A restarts. It kept
 * that it routed for L: at its association it asks for L itself and the
 * gateway makes it a router at once. Without that, A first has to hear L
 * ask in one of L's passes and pass it on. L finds the cell in its next
 * search either way. Both runs from the same seed; the times are
 * printed.
 */

#include <stdio.h>
#include <zephyr/ztest.h>

#include "mesh_net.h"
#include "scenario.h"
#include <onrp/node_adv.h>

#define GW 0
#define A  1
#define L  2

#define SETTLE_MS 150000U /* the first router made and given back */

static struct onrp_sim w;

static struct mesh *room(uint64_t seed)
{
	struct mesh *m;

	world_init(&w, seed, 0);
	m = mesh_init(&w);
	m->routers_per_parent = 2;
	m->router_idle_s = 60;
	(void)mesh_gw(m, 0, 0, TEST_CHANNEL(0));
	(void)mesh_capable(m, 40, 0, 0, 0);
	(void)mesh_leaf(m, 80, 0, 0);
	m->node[L].late = true;
	onrp_sim_link_loss_set(&w, m->node[GW].ix, m->node[L].ix, ONRP_SIM_LOSS_BLOCKED);
	for (int i = 0; i < m->n; i++) {
		zassert_ok(onrp_sim_node_clock_set(&w, m->node[i].ix, 555U * (uint64_t)i,
						   ONRP_SIM_PPM((i * 7) % 21 - 10)));
	}
	mesh_start(m);
	mesh_run(m, SETTLE_MS, 5000);
	zassert_true(m->node[GW].dev.ft->ft->by_need, "the gateway still makes routers on its own");
	mesh_start_node(m, L);
	for (int s = 0; s < 300 && mesh_parent(m, L) != A; s += 5) {
		mesh_run(m, 5000, 5000);
	}
	zassert_equal(mesh_parent(m, L), A, "L under A");
	mesh_run(m, 20000, 5000);
	return m;
}

/* When A's cell runs again and L is back under it, ms after A's restart. */
struct back {
	uint64_t cell, leaf;
};

/* A restarts (off 5 s); `keep`: with what it routed for. */
static struct back restart_a(uint64_t seed, bool keep)
{
	struct mesh *m = room(seed);
	struct onrp_node *a = &m->node[A].dev;
	struct back r = {0};
	uint64_t t0;
	int s = 0;

	zassert_equal(onrp_node_routed_for(a), m->node[L].long_id, "A keeps that it routes for L");
	t0 = onrp_sim_now(&w);
	mesh_stop_node(m, A);
	mesh_run(m, 5000, 5000);
	if (!keep) {
		zassert_ok(onrp_node_routed_for_set(a, 0));
	}
	mesh_start_node(m, A);
	/* L counts A as gone after loss.max_missed Cluster Beacon periods
	 * without an answer (6 s): after A's restart. */
	for (bool gone = false; s < 6000 && !(gone && mesh_parent(m, L) == A); s++) {
		gone |= mesh_parent(m, L) != A;
		if (r.cell == 0 && a->ft->running) {
			r.cell = (onrp_sim_now(&w) - t0) / ONRP_PHY_TICKS_PER_MS;
		}
		mesh_run(m, 100, 5000);
	}
	zassert_equal(mesh_parent(m, L), A, "L back under A");
	r.leaf = (m->node[L].assoc_at - t0) / ONRP_PHY_TICKS_PER_MS;
	printf("mesh router back, %s: its cell after %llu ms, L under it after %llu ms\n",
	       keep ? "A kept it" : "A forgot it", (unsigned long long)r.cell,
	       (unsigned long long)r.leaf);
	zassert_equal(mesh_loops(m), 0);
	mesh_run(m, 20000, 5000);
	mesh_check(m);
	zassert_equal(onrp_sim_overflows(&w), 0);
	return r;
}

/* Kept: its parent makes it a router at its association, not after an
 * ask of L's it heard — the cell is up sooner. When L comes back depends
 * on L's next search pass as well. */
ZTEST(mesh_router_back, test_router_restarts)
{
	struct back kept = restart_a(121, true);
	struct back forgot = restart_a(121, false);

	zassert_true(kept.cell > 0 && kept.cell < forgot.cell, "cell: kept %llu ms, forgot %llu ms",
		     (unsigned long long)kept.cell, (unsigned long long)forgot.cell);
	zassert_true(kept.leaf <= forgot.leaf);
}

ZTEST_SUITE(mesh_router_back, NULL, NULL, NULL, NULL, NULL);
