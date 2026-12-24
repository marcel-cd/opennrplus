// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * A node starts while its gateway's channel is busy: it hears the beacons,
 * but they give no time to ask. It searches for another parent now and then
 * (pt_noresp.c), and is associated within one search once the channel is
 * free.
 */

#include <zephyr/ztest.h>

#include "mesh_net.h"
#include "scenario.h"

static struct onrp_sim w;

ZTEST(pt_busy, test_start_on_a_busy_channel)
{
	for (uint64_t seed = 1; seed <= 6; seed++) {
		struct mesh *m;
		uint32_t t;

		world_init(&w, seed, 0);
		m = mesh_init(&w);
		(void)mesh_gw(m, 0, 0, TEST_CHANNEL(0));
		(void)mesh_leaf(m, 8, 0, 0);
		m->node[1].late = true;
		mesh_start(m);
		mesh_run(m, 60000, 5000);
		interferer(&w, m->node[0].dev.ft->ft->carrier, -68);
		mesh_start_node(m, 1);
		mesh_run(m, 120000U + (uint32_t)seed * 5100U, 5000);
		zassert_not_equal(mesh_parent(m, 1), 0, "busy all the time");
		onrp_sim_interferers_clear(&w);
		for (t = 0; t < 30000U && mesh_parent(m, 1) != 0; t += 100U) {
			onrp_sim_run_for(&w, MS(100));
		}
		zassert_true(t < 30000U, "seed %u: not associated 30 s after it was free",
			     (unsigned int)seed);
	}
}

ZTEST_SUITE(pt_busy, NULL, NULL, NULL, NULL, NULL);
