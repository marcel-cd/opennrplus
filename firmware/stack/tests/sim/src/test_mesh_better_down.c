// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * Downlinks after a move that failed (doc/stack/mesh.org section 7;
 * net_route.c), in the chain of mesh_chain.h: the gateway takes R2 as its
 * child, but R2 never hears its answers. R2 stays with R1 and registers
 * again: the gateway, which holds it as a child for a while, sends what
 * is for R2 and its leaf over R1 all the same — also the one it had just
 * handed to its MAC for R2 when the registration came (net_mac_recall()).
 */

#include <stdio.h>

#include <zephyr/ztest.h>

#include <onrp/node_adv.h>
#include <onrp/node_net.h>

#include "mesh_chain.h"
#include "scenario.h"

static struct onrp_sim w;

/* One every 3 s to node `to`; how many of n came. */
static uint32_t downlinks(struct mesh_chain *c, int to, uint32_t n)
{
	struct mesh_node *gw = &c->m->node[c->gw], *nd = &c->m->node[to];
	uint32_t was = nd->dl_got;

	for (uint32_t i = 0; i < n; i++) {
		(void)onrp_net_send(&gw->dev.net, gw->dev.ft, nd->long_id, ONRP_NODE_ENDPOINT_APP,
				    (const uint8_t *)"down", 4);
		mesh_run(c->m, 3000, 1000);
	}
	mesh_run(c->m, 10000, 1000);
	return nd->dl_got - was;
}

static void answers_lost(uint64_t seed, bool leaf)
{
	struct mesh_chain c;
	const struct onrp_node *gw, *r2;
	uint32_t before, after;
	int to;

	mesh_chain_init(&c, &w, seed, 0, 1);
	mesh_chain_up(&c);
	gw = &c.m->node[c.gw].dev;
	r2 = &c.m->node[c.r2].dev;
	to = leaf ? c.leaf[0] : c.r2;
	before = downlinks(&c, to, 20);
	mesh_chain_gain(&c, 1); /* at the first look */
	onrp_sim_unicast_block(&w, c.m->node[c.gw].ix, c.m->node[c.r2].ix, true);
	mesh_chain_reach(&c);
	for (int s = 0; s < 3600 && r2->pt->stats.moves_failed == 0U; s++) {
		mesh_run(c.m, 1000, 1000);
	}
	zassert_equal(r2->pt->stats.moves_failed, 1);
	zassert_equal(mesh_parent(c.m, c.r2), c.r1);
	zassert_true(onrp_mac_child_is(gw->ft, c.m->node[c.r2].long_id),
		     "the gateway holds it as a child: else the case is another one");
	after = downlinks(&c, to, 20);
	printf("mesh better, the gateway's answers lost: downlinks to %s %u of 20 before, %u of 20 "
	       "after\n",
	       leaf ? "R2's leaf" : "R2", before, after);
	zassert_equal(before, 20);
	zassert_true(after >= 19U, "seed %u: %u", (unsigned int)seed, after);
	mesh_check(c.m);
}

ZTEST(mesh_better_down, test_to_the_router)
{
	for (uint64_t seed = 401; seed <= 406; seed++) {
		answers_lost(seed, false);
	}
}

ZTEST(mesh_better_down, test_to_its_leaf)
{
	answers_lost(403, true);
}

ZTEST_SUITE(mesh_better_down, NULL, NULL, NULL, NULL, NULL);
