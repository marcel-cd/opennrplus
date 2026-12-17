// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * A node on mains searches on (rule N1): its router is off for 4 minutes,
 * then back. A node that saves power (power_constrained) pauses between
 * its passes, longer each time, and finds the router in its next pass
 * after the pause; one on mains has no pauses and is back within a pass
 * of the router's cell. Both runs from the same seed; the times are
 * printed.
 */

#include <stdio.h>
#include <zephyr/ztest.h>

#include "mesh_net.h"
#include "scenario.h"

#define OFF_MS 240000U

static struct onrp_sim w;

/* ms from the router's start until the leaf is under it again. */
static uint64_t back_after(uint64_t seed, bool saves_power)
{
	struct mesh *m;
	uint64_t t0;

	world_init(&w, seed, 0);
	m = mesh_init(&w);

	int gw = mesh_gw(m, 0, 0, TEST_CHANNEL(0));
	int r = mesh_router(m, 40, 0, TEST_CHANNEL(0), TEST_CHANNEL(1));
	int l = mesh_leaf(m, 80, 0, 0);

	onrp_sim_link_loss_set(&w, m->node[gw].ix, m->node[l].ix, ONRP_SIM_LOSS_BLOCKED);
	zassert_ok(onrp_node_power_constrained_set(&m->node[l].dev, saves_power));
	mesh_start(m);
	mesh_run(m, 60000, 10000);
	zassert_equal(mesh_parent(m, l), r, "the leaf under the router");

	mesh_stop_node(m, r);
	mesh_run(m, OFF_MS, 10000);
	zassert_true(mesh_parent(m, l) < 0, "the leaf lost it");

	t0 = onrp_sim_now(&w);
	mesh_start_node(m, r);
	for (int s = 0; s < 6000 && mesh_parent(m, l) != r; s++) {
		mesh_run(m, 100, 10000);
	}
	zassert_equal(mesh_parent(m, l), r, "the leaf back under the router");

	uint64_t back = (m->node[l].assoc_at - t0) / ONRP_PHY_TICKS_PER_MS;

	printf("mesh search on, %s: back %llu ms after the router's start\n",
	       saves_power ? "saves power" : "on mains", (unsigned long long)back);
	mesh_run(m, 30000, 10000);
	mesh_check(m);
	zassert_equal(onrp_sim_overflows(&w), 0);
	return back;
}

ZTEST(mesh_search_on, test_mains_back_at_once)
{
	uint64_t mains = back_after(61, false);
	uint64_t saving = back_after(61, true);

	zassert_true(mains < 60000U, "on mains: back after %llu ms", (unsigned long long)mains);
	zassert_true(mains < saving, "on mains %llu ms, saving power %llu ms",
		     (unsigned long long)mains, (unsigned long long)saving);
}

ZTEST_SUITE(mesh_search_on, NULL, NULL, NULL, NULL, NULL);
