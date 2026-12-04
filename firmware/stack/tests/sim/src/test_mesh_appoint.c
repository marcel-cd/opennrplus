// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * Plan 4.5b: a parent makes a child a router (rule E1). A node that may
 * route associates with the gateway as a PT (RD Capability: both modes);
 * the gateway asks it to route (the OpenNR+ route IE); it starts its FT,
 * tells the gateway (Association Request, "change operating mode", FT
 * Mode) and gets the router's slot; its cell starts; a leaf that hears
 * only it joins it and reports over 2 hops. Nothing collided (T3).
 */

#include <zephyr/ztest.h>

#include "mesh_net.h"
#include "scenario.h"

static struct onrp_sim w;

ZTEST(mesh_appoint, test_parent_appoints)
{
	struct mesh *m;

	world_init(&w, 48, 0);
	m = mesh_init(&w);

	int gw = mesh_gw(m, 0, 0, TEST_CHANNEL(0));
	int c = mesh_capable(m, 20, 0, TEST_CHANNEL(0), TEST_CHANNEL(1));
	int leaf = mesh_leaf(m, 40, 0, TEST_CHANNEL(1));

	mesh_start(m);
	mesh_run(m, 60000, 10000);
	mesh_print(m);

	struct onrp_mac_child_info ci;

	zassert_ok(onrp_mac_child_get(&m->node[gw].dev.ft, 0, &ci));
	zassert_true(ci.ft_mode, "the gateway's child routes");
	zassert_equal(onrp_mac_stats(&m->node[gw].dev.ft)->appointed, 1);
	zassert_equal(onrp_mac_stats(&m->node[c].dev.pt)->appointed, 1);
	zassert_equal(mesh_parent(m, c), gw);
	zassert_equal(mesh_parent(m, leaf), c);
	for (int i = 1; i < m->n; i++) {
		m->node[i].got = 0;
		m->node[i].max_gap = 0;
	}
	mesh_run(m, 120000, 10000);
	mesh_print(m);
	zassert_true(m->node[leaf].got >= 11, "%u reports", m->node[leaf].got);
	zassert_equal(m->node[leaf].hops, 2);
	zassert_true(m->node[c].got >= 11);
	zassert_equal(m->node[c].sent_lost + m->node[leaf].sent_lost, 0);
	mesh_check(m);
	zassert_equal(onrp_sim_overflows(&w), 0);
}

ZTEST_SUITE(mesh_appoint, NULL, NULL, NULL, NULL, NULL);
