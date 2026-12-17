// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * A desk test made in the stack: every node hears the gateway and a
 * router. One node takes the gateway, as it should; one told to ignore
 * every gateway (ONRP_NODE_IGNORE_GATEWAYS) takes the router and
 * reports over 2 hops. The gateway is known by its Route Info IE, which
 * names itself as the sink; no ID was given.
 */

#include <zephyr/ztest.h>

#include "mesh_net.h"
#include "scenario.h"

static struct onrp_sim w;

ZTEST(mesh_ignore, test_gateways_ignored)
{
	struct mesh *m;

	world_init(&w, 57, 0);
	m = mesh_init(&w);

	int gw = mesh_gw(m, 0, 0, TEST_CHANNEL(0));
	int r = mesh_router(m, 20, 0, TEST_CHANNEL(0), TEST_CHANNEL(1));
	int plain = mesh_leaf(m, 10, 10, 0);
	int told = mesh_leaf(m, 10, -10, 0);

	zassert_ok(onrp_node_ignore_parent(&m->node[told].dev, ONRP_NODE_IGNORE_GATEWAYS));
	mesh_start(m);
	mesh_run(m, 60000, 10000);
	mesh_print(m);
	zassert_equal(mesh_parent(m, r), gw);
	zassert_equal(mesh_parent(m, plain), gw, "a node not told takes the gateway");
	zassert_equal(mesh_parent(m, told), r, "told: the router");

	for (int i = 1; i < m->n; i++) {
		m->node[i].got = 0;
	}
	mesh_run(m, 120000, 10000);
	zassert_true(m->node[told].got >= 11, "%u reports", m->node[told].got);
	zassert_equal(m->node[told].hops, 2);
	zassert_equal(m->node[plain].hops, 1);
	zassert_equal(m->node[told].sent_lost, 0);

	/* Off again: it may take the gateway; the router stays allowed. */
	zassert_ok(onrp_node_ignore_parent(&m->node[told].dev, 0));
	mesh_check(m);
	zassert_equal(onrp_sim_overflows(&w), 0);
}

ZTEST_SUITE(mesh_ignore, NULL, NULL, NULL, NULL, NULL);
