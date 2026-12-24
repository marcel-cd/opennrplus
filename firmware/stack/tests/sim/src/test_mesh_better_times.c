// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * A better parent whose times meet a router's own (doc/stack/mesh.org
 * section 7; rule T3), in the chain of mesh_chain.h. The frames of a door
 * and of a cell's beacons come from the node's ID (rule N1), the slots
 * from chance, so the IDs make the case. R2 moves to the gateway once, no
 * leaf loses its link, where, of the first 24 IDs,
 *  - the gateway's door lies in the time of R2's own slot or door, which
 *    come again as often: R2 asks it all the same;
 *  - R2's new slot takes the place of its door: it moves the door, not
 *    onto a leaf's slot.
 * R2 stays with R1, keeps its leaves and goes on looking around, where
 *  - the gateway's Cluster Beacons come right after its own, which leaves
 *    the cell no place around them: it does not even ask;
 *  - the window for the gateway's beacon always meets the times of its
 *    cell: it gives up measuring it.
 */

#include <stdio.h>

#include <zephyr/ztest.h>

#include "mesh_chain.h"
#include "scenario.h"

static struct onrp_sim w;

/* The gateway in R2's range, until R2 has it or for max_s: the links R2's
 * leaves lost. */
static uint32_t reach(struct mesh_chain *c, int before, int leaves, uint32_t max_s)
{
	const struct onrp_node *r2;
	uint32_t s = 0, lost;

	mesh_chain_init(c, &w, 900U + (uint64_t)before, before, leaves);
	mesh_chain_up(c);
	r2 = &c->m->node[c->r2].dev;
	lost = mesh_chain_lost(c);
	mesh_chain_reach(c);
	for (; s < max_s && mesh_parent(c->m, c->r2) != c->gw; s += 10U) {
		mesh_run(c->m, 10000, 1000);
	}
	mesh_run(c->m, 60000, 1000);
	lost = mesh_chain_lost(c) - lost;
	printf("mesh better, R2 0x%08x: %s after %u s, %u looks, %u tries failed; links of its "
	       "leaves lost %u\n",
	       c->m->node[c->r2].long_id,
	       mesh_parent(c->m, c->r2) == c->gw ? "with the gateway" : "still with R1", s,
	       r2->pt->stats.looks, r2->pt->stats.moves_failed, lost);
	zassert_equal(r2->ft->stats.plan_err, 0);
	mesh_check(c->m);
	return lost;
}

static void moves(int before)
{
	struct mesh_chain c;

	zassert_equal(reach(&c, before, 5, 1200), 0);
	zassert_equal(mesh_parent(c.m, c.r2), c.gw);
	zassert_equal(c.m->node[c.r2].dev.pt->stats.moves, 1);
}

static void stays(int before)
{
	struct mesh_chain c;
	const struct onrp_mac *pt;
	uint32_t looks;

	zassert_equal(reach(&c, before, 2, 1800), 0);
	pt = c.m->node[c.r2].dev.pt;
	looks = pt->stats.looks;
	mesh_run(c.m, 1200000, 5000);
	zassert_equal(mesh_parent(c.m, c.r2), c.r1);
	zassert_equal(pt->stats.moves + pt->stats.moves_failed, 0);
	zassert_true(pt->stats.looks - looks >= 20U, "it looks around as before");
}

ZTEST(mesh_better_times, test_the_gateways_door_in_its_own_times)
{
	moves(3);
	moves(4);
	moves(19);
}

ZTEST(mesh_better_times, test_a_new_place_for_its_door)
{
	moves(10);
	moves(23);
}

ZTEST(mesh_better_times, test_no_place_around_the_gateways_beacons)
{
	stays(20);
}

ZTEST(mesh_better_times, test_a_beacon_it_can_never_measure)
{
	stays(22);
}

ZTEST_SUITE(mesh_better_times, NULL, NULL, NULL, NULL, NULL);
