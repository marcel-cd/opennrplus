// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * A node out of every router's range asks for one ("route for
 * me", rule E1; doc/stack/mesh.org section 1, case 2). A room: the
 * gateway and four nodes that may route; the routers it made have given
 * the role back (mesh.router_idle_s 60 s, without a child), so it makes
 * routers on need only. Then a node starts that cannot hear the gateway
 * (the path blocked) but hears the four. After a search pass without a
 * parent it asks; the members, listening always (their airtime profile,
 * airtime_app.c), pass it on; the gateway asks the one that heard it
 * best to route; the node finds that cell and joins it, its reports
 * reach the gateway over two hops. Without a member that may route
 * nobody serves it: it asks on, alone, and nothing else changes.
 */

#include <stdio.h>

#include <zephyr/ztest.h>

#include "mesh_net.h"
#include "scenario.h"

#define SETTLE_MS 150000U /* the first routers made and given back */

static struct onrp_sim w;

/* The room; *late: the node out of the gateway's range, not started. */
static struct mesh *room(uint64_t seed, bool capable, int *late)
{
	struct mesh *m;

	world_init(&w, seed, 0);
	m = mesh_init(&w);
	m->routers_per_parent = 2;
	m->router_idle_s = 60;
	(void)mesh_gw(m, 0, 0, TEST_CHANNEL(0));
	for (int i = 0; i < 4; i++) {
		int32_t y = i * 10 - 15;

		(void)(capable ? mesh_capable(m, 40, y, 0, 0) : mesh_leaf(m, 40, y, 0));
	}
	*late = mesh_leaf(m, 80, 0, 0);
	m->node[*late].late = true;
	onrp_sim_link_loss_set(&w, m->node[0].ix, m->node[*late].ix, ONRP_SIM_LOSS_BLOCKED);
	for (int i = 0; i < m->n; i++) {
		zassert_ok(onrp_sim_node_clock_set(&w, m->node[i].ix, 777U * (uint64_t)i,
						   ONRP_SIM_PPM((i * 7) % 21 - 10)));
	}
	mesh_start(m);
	return m;
}

ZTEST(mesh_ask, test_member_routes)
{
	int late;
	struct mesh *m = room(91, true, &late);
	const struct mesh_node *nd = &m->node[late];
	const struct onrp_mac *gw = m->node[0].dev.ft;
	unsigned int passed = 0;
	uint64_t t0;
	int p;

	mesh_run(m, SETTLE_MS, 5000);
	zassert_true(gw->ft->by_need, "the gateway still makes routers on its own");
	zassert_true(gw->stats.appointed > 0, "no router was made at all");

	t0 = onrp_sim_now(&w);
	mesh_start_node(m, late);
	/* Its passes pause longer each time; the new cell starts after a
	 * 2 s scan per channel: up to 4 min. */
	for (int s = 0; s < 240 && !nd->assoc; s += 5) {
		mesh_run(m, 5000, 5000);
	}
	p = mesh_parent(m, late);
	for (int i = 1; i < m->n; i++) {
		passed += m->node[i].dev.pt->stats.asks_passed;
	}
	printf("mesh ask: joined node %d after %llu ms, %u asks sent, %u passed on, %u made "
	       "router on need\n",
	       p, (unsigned long long)((nd->assoc_at - t0) / ONRP_PHY_TICKS_PER_MS),
	       (unsigned int)nd->dev.pt->stats.asks, passed, (unsigned int)gw->stats.appointed_need);
	zassert_true(nd->assoc, "the node out of range found no parent");
	zassert_true(p > 0 && m->node[p].kind == MESH_ROUTER, "its parent: %d", p);
	zassert_true(nd->dev.pt->stats.asks > 0);
	zassert_true(passed > 0);
	zassert_equal(gw->stats.appointed_need, 1, "%u made on need",
		      (unsigned int)gw->stats.appointed_need);

	/* A minute of reports: there, over two hops. */
	mesh_run(m, 60000, 5000);
	mesh_print(m);
	zassert_true(nd->got >= 10, "%u reports", nd->got);
	zassert_equal(nd->hops, 2, "%u hops", nd->hops);
	mesh_check(m);
	zassert_equal(onrp_sim_overflows(&w), 0);
}

ZTEST(mesh_ask, test_nobody_may_route)
{
	int late;
	struct mesh *m = room(92, false, &late);
	const struct mesh_node *nd = &m->node[late];
	const struct onrp_mac *gw = m->node[0].dev.ft;

	mesh_run(m, 30000, 5000);
	mesh_start_node(m, late);
	mesh_run(m, 120000, 5000);
	printf("mesh ask, nobody may route: %u asks sent in 2 min, %u made router\n",
	       (unsigned int)nd->dev.pt->stats.asks, (unsigned int)gw->stats.appointed);
	zassert_false(nd->assoc);
	/* Every channel in every pass after the first (LBT may skip one). */
	zassert_true(nd->dev.pt->stats.asks + nd->dev.pt->stats.ra_busy >= 2U * nd->dev.pt->pt->n_chan,
		     "%u asks on %u channels", (unsigned int)nd->dev.pt->stats.asks, nd->dev.pt->pt->n_chan);
	zassert_equal(gw->stats.appointed, 0);
	for (int i = 1; i < m->n; i++) {
		zassert_equal(m->node[i].dev.pt->stats.asks_passed, 0, "node %d", i);
		zassert_true(i == late || m->node[i].assoc, "node %d", i);
	}
	mesh_check(m);
	zassert_equal(onrp_sim_overflows(&w), 0);
}

/* A new node (a pledge, no keys yet) asks plain; the members pass it
 * on as such, and the gateway takes it only while joining is open (J1).
 * Its join through the router: doc/stack/mesh.org, "Joining through
 * routers". */
ZTEST(mesh_ask, test_pledge_while_joining)
{
	int late;
	struct mesh *m = room(93, true, &late);
	struct mesh_node *nd = &m->node[late];
	struct onrp_mac *gw = m->node[0].dev.ft;
	unsigned int passed = 0;

	zassert_ok(onrp_mac_pledge_set(nd->dev.pt, true));
	mesh_run(m, SETTLE_MS, 5000);
	mesh_start_node(m, late);
	mesh_run(m, 60000, 5000);
	for (int i = 1; i < m->n; i++) {
		passed += m->node[i].dev.pt->stats.asks_passed;
	}
	printf("mesh ask, a pledge: %u asks, %u passed on; joining closed: %u made router\n",
	       (unsigned int)nd->dev.pt->stats.asks, passed, (unsigned int)gw->stats.appointed_need);
	zassert_true(passed > 0, "the members did not hear it");
	zassert_equal(gw->stats.appointed_need, 0, "a router for a pledge, joining closed");

	/* Open: one router for it — its later asks count no more while that
	 * one routes (it cannot join there without the downlink over hops). */
	zassert_ok(onrp_mac_join_open(gw, 120));
	mesh_run(m, 50000, 5000);
	printf("mesh ask, a pledge: joining open: %u made router\n",
	       (unsigned int)gw->stats.appointed_need);
	zassert_equal(gw->stats.appointed_need, 1);
	mesh_check(m);
	zassert_equal(onrp_sim_overflows(&w), 0);
}

ZTEST_SUITE(mesh_ask, NULL, NULL, NULL, NULL, NULL);
