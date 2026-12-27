// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * A node that is asked to route and whose first scan finds no whole frame
 * (test_quiet_scan.c: a slot every frame) does not try for good
 * (src/mac/core/ft_scan.c, pt_route.c).
 *
 *  - After three tries, 10 s apart, the role goes back: its second MAC is
 *    stopped, its role hook and its status say it does not route. The ask
 *    that led there still comes with its parent's answers until it lapses
 *    and is not taken up again; a later one is.
 *  - While it still tries it is a node without a cell: when its parent is
 *    out of reach it searches and associates as the plain node beside it
 *    does, without waiting for its cell, and its cell does not listen or
 *    measure meanwhile (it has no parent's grid to do that on).
 * (Before: it tried every 10 s until it restarted, said all the while that
 * it routes, and did not associate while its cell waited; the next try
 * then listened for a Network Beacon period while its PT searched.)
 */

#include <zephyr/ztest.h>

#include <onrp/node.h>

#include "mesh_net.h"
#include "scenario.h"

static struct onrp_sim w;

static void spare_every_frame(struct onrp_mac_cfg *c)
{
	zassert_ok(onrp_mac_cfg_key_set(c, "airtime.spare.repetition", 1));
}

/* A second at a time, a report each, until node c's second MAC runs
 * (`on`) or is stopped, `most` seconds at the longest. Returns the
 * seconds it took. */
static int until_cell(struct mesh *m, int c, bool on, int most)
{
	int s = 0;

	while (s < most && m->node[c].dev.ft->running != on) {
		mesh_run(m, 1000, 1000);
		s++;
	}
	return s;
}

static bool routing(struct mesh *m, int c)
{
	struct onrp_node_status st;

	zassert_ok(onrp_node_status(&m->node[c].dev, &st));
	return st.routing;
}

ZTEST(quiet_scan_role, test_role_goes_back_after_three_tries)
{
	struct onrp_mac_status st;
	struct mesh *m;
	int s;

	world_init(&w, 64, 0);
	m = mesh_init(&w);
	m->tune = spare_every_frame;

	int gw = mesh_gw(m, 0, 0, TEST_CHANNEL(0));
	int c = mesh_capable(m, 20, 0, 0, 0);
	const struct mesh_node *nd = &m->node[c];
	const struct onrp_mac *ft = nd->dev.ft, *pt = nd->dev.pt;

	mesh_start(m);
	(void)until_cell(m, c, true, 60);
	zassert_true(ft->running, "asked to route within a minute");
	zassert_equal(nd->role_on, 1);
	zassert_true(routing(m, c));
	zassert_equal(onrp_mac_stats(ft)->plan_err, 1, "the first try, at once");

	/* The second try 10 s later; it is what it was meanwhile. */
	mesh_run(m, 15000, 1000);
	zassert_true(ft->running);
	zassert_equal(onrp_mac_stats(ft)->plan_err, 2);
	zassert_equal(nd->role_off, 0);

	/* The third, 20 s after the first, is the last. */
	s = until_cell(m, c, false, 10);
	zassert_false(ft->running, "the role went back");
	zassert_true(s >= 4 && s <= 6, "20 s after the first try: %d s", 15 + s);
	zassert_ok(onrp_mac_status_get(ft, &st));
	zassert_equal(st.state, ONRP_MAC_STATE_IDLE);
	zassert_equal(st.stats.plan_err, 3, "three tries");
	zassert_equal(st.stats.scans, 1);
	zassert_equal(st.stats.tx, 0, "no beacon of a cell it never had");
	zassert_equal(nd->role_off, 1, "the role hook");
	zassert_false(routing(m, c), "the node's status");
	zassert_false(pt->pt->as.appointed);
	zassert_equal(onrp_mac_stats(pt)->gave_back, 1);
	zassert_false(onrp_mac_child_routes(m->node[gw].dev.ft, nd->long_id));

	/* The ask stands at its parent until it lapses, and comes with every
	 * answer: not taken up a second time. */
	for (s = 0; s < 30 && onrp_mac_stats(m->node[gw].dev.ft)->appoint_lapsed == 0; s++) {
		mesh_run(m, 1000, 1000);
		zassert_false(ft->running, "started again by the same ask, %d s later", s + 1);
	}
	zassert_equal(onrp_mac_stats(m->node[gw].dev.ft)->appoint_lapsed, 1);
	zassert_equal(nd->role_on, 1);

	/* Its parent has no other child to ask, so it asks this one again:
	 * that ask is a new one, and the node takes it. */
	(void)until_cell(m, c, true, 60);
	zassert_true(ft->running, "asked again later");
	zassert_equal(onrp_mac_stats(pt)->appointed, 2);
	zassert_equal(nd->role_on, 2);
	zassert_true(routing(m, c));

	/* The node itself went on all the while. */
	zassert_equal(mesh_parent(m, c), gw);
	zassert_equal(onrp_mac_stats(pt)->lost, 0);
	zassert_true(nd->got >= 50, "%u reports", (unsigned int)nd->got);
	zassert_equal(nd->sent_lost, 0);
	zassert_equal(onrp_sim_overflows(&w), 0);
}

static void reach(struct mesh *m, int a, int b, int16_t loss)
{
	onrp_sim_link_loss_set(&w, m->node[a].ix, m->node[b].ix, loss);
}

ZTEST(quiet_scan_role, test_parent_lost_while_it_tries)
{
	struct onrp_mac_status st;
	struct mesh *m;
	int s;

	world_init(&w, 63, 0);
	m = mesh_init(&w);
	m->tune = spare_every_frame;

	int gw = mesh_gw(m, 0, 0, TEST_CHANNEL(0));
	int c = mesh_capable(m, 20, 0, 0, 0);
	int leaf = mesh_leaf(m, 0, 20, 0); /* as far from the gateway, never asked */
	const struct mesh_node *nd = &m->node[c];
	const struct onrp_mac *ft = nd->dev.ft, *pt = nd->dev.pt;
	int16_t loss_c = onrp_sim_link_loss(&w, m->node[gw].ix, nd->ix);
	int16_t loss_leaf = onrp_sim_link_loss(&w, m->node[gw].ix, m->node[leaf].ix);

	mesh_start(m);
	(void)until_cell(m, c, true, 60);
	zassert_true(ft->running, "asked to route within a minute");
	zassert_equal(onrp_mac_stats(ft)->plan_err, 1, "the first try found no frame");

	uint16_t to_listen = ft->ft->listen_left; /* all of its scan is still to do */

	/* The gateway out of reach of both nodes until both count it lost. */
	reach(m, gw, c, ONRP_SIM_LOSS_BLOCKED);
	reach(m, gw, leaf, ONRP_SIM_LOSS_BLOCKED);
	for (s = 0; s < 20 && (mesh_parent(m, c) == gw || mesh_parent(m, leaf) == gw); s++) {
		mesh_run(m, 1000, 1000);
	}
	zassert_equal(mesh_parent(m, c), -1);
	zassert_equal(mesh_parent(m, leaf), -1);
	zassert_true(ft->running, "its cell still tries");

	/* Back in reach: both search, find it and associate. The node asked
	 * to route is no later than the plain one beside it, although its
	 * second MAC runs without a channel, and it associates as a node
	 * that does not route. */
	reach(m, gw, c, loss_c);
	reach(m, gw, leaf, loss_leaf);
	for (s = 0; s < 10 && (mesh_parent(m, c) != gw || mesh_parent(m, leaf) != gw); s++) {
		mesh_run(m, 1000, 1000);
		/* A try in this time ran while its PT searched: no scan. */
		zassert_equal(ft->ft->listen_left, to_listen, "its cell listened off the grid");
	}
	zassert_equal(mesh_parent(m, c), gw, "back with its parent");
	zassert_equal(mesh_parent(m, leaf), gw);
	zassert_true(ft->running, "... while its cell still tries");
	zassert_true(nd->assoc_at <= m->node[leaf].assoc_at + MS(1000),
		     "%u ms after the plain node",
		     (unsigned int)((nd->assoc_at - m->node[leaf].assoc_at) / MS(1)));
	zassert_false(pt->pt->as.ft_mode, "as a node without a cell");
	zassert_ok(onrp_mac_status_get(ft, &st));
	zassert_equal(st.state, ONRP_MAC_STATE_SCAN);
	zassert_equal(st.carrier, 0, "no channel chosen off the grid");
	zassert_equal(onrp_mac_stats(pt)->lost, 1);

	/* The last try, with its new link's times: no frame either, and the
	 * role goes back as it does without the loss. */
	(void)until_cell(m, c, false, 15);
	zassert_false(ft->running, "the role went back");
	zassert_equal(onrp_mac_stats(ft)->plan_err, 2, "two tries found no frame, one no parent");
	zassert_equal(onrp_mac_stats(ft)->tx, 0);
	zassert_equal(nd->role_on, 1);
	zassert_equal(nd->role_off, 1);
	zassert_false(routing(m, c));
	zassert_equal(onrp_mac_stats(pt)->gave_back, 1);
	zassert_equal(mesh_parent(m, c), gw);
	zassert_equal(onrp_sim_overflows(&w), 0);
}

ZTEST_SUITE(quiet_scan_role, NULL, NULL, NULL, NULL, NULL);
