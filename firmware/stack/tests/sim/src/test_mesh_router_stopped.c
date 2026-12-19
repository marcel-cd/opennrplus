// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * A router whose cell stopped is a plain node again: its uplinks go on and
 * its parent keeps it. The gateway; router A (by hand) with leaf L; A's
 * cell stops while L is in the middle of a move. Only a running cell may
 * hold back the node's uplinks (pt_data.c, pt_cb.c): a stopped one's state
 * is stale. On the bench of 2026-12-09 a router back from a stopped cell
 * sent nothing for minutes and its parent forgot it; this guards the
 * uplinks after a stop, it did not reproduce that case.
 */

#include <zephyr/ztest.h>

#include "mesh_net.h"
#include "scenario.h"

#define GW 0
#define A  1
#define L  2

static struct onrp_sim w;

ZTEST(mesh_router_stopped, test_uplinks_go_on)
{
	struct mesh *m;
	struct onrp_mac *ft;
	uint32_t ka0; /* A's uplink TBs before */

	world_init(&w, 91, 0);
	m = mesh_init(&w);
	(void)mesh_gw(m, 0, 0, TEST_CHANNEL(0));
	(void)mesh_router(m, 40, 0, TEST_CHANNEL(0), TEST_CHANNEL(1));
	(void)mesh_leaf(m, 80, 0, TEST_CHANNEL(1));
	mesh_start(m);
	for (int s = 0; s < 300 && mesh_parent(m, L) != A; s += 10) {
		mesh_run(m, 10000, 5000);
	}
	zassert_equal(mesh_parent(m, L), A, "L under A");

	/* L in the middle of a move, its old slot in every frame and block;
	 * then A's cell stops. */
	ft = m->node[A].dev.ft;
	for (unsigned int i = 0; i < ONRP_MAC_CHILD_MAX; i++) {
		struct onrp_mac_child *c = &ft->ft->child[i];

		if (c->used && c->long_id == m->node[L].long_id) {
			c->moving = true;
			c->old = (struct onrp_mac_alloc){
				.valid = true, .block = 0, .part = 4, .repeat = 1, .first = 0};
		}
	}
	zassert_ok(onrp_mac_stop(ft));
	ka0 = m->node[A].dev.pt->stats.data.tbs;
	mesh_run(m, 60000, 5000);
	zassert_true(m->node[A].dev.pt->stats.data.tbs > ka0 + 5U, "A's uplinks go on: %u",
		     m->node[A].dev.pt->stats.data.tbs - ka0);
	zassert_true(onrp_mac_child_is(m->node[GW].dev.ft, m->node[A].long_id),
		     "the gateway still has A");
}

ZTEST_SUITE(mesh_router_stopped, NULL, NULL, NULL, NULL, NULL);
