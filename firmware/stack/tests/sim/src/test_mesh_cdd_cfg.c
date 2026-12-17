// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The network's settings by configuration data (rule C1): the
 * gateway with a leaf and a router, the router with two leaves; one more
 * leaf at the gateway is off when the settings change. The gateway shares
 * settings of a new version (onrp_sink_settings_share()): every node runs
 * them, the two behind the router too, without a message from the gateway
 * to each node; the leaf that was off runs them once it is back. The same
 * settings shared again change nothing.
 */

#include <stdio.h>
#include <string.h>

#include <zephyr/ztest.h>

#include "mesh_net.h"
#include "scenario.h"
#include <onrp/sink.h>

#define GW   0
#define L1   1
#define R    2
#define L2   3
#define L3   4
#define AWAY 5

static struct onrp_sim w;

static bool runs(const struct mesh *m, int i, uint32_t version, uint16_t retry_s)
{
	const struct onrp_mac_cfg *c = &m->node[i].dev.settings;

	return c->version == version && c->rekey.retry_s == retry_s;
}

ZTEST(mesh_cdd_cfg, test_settings_reach_every_node)
{
	struct onrp_mac_cfg cfg;
	struct mesh *m;
	uint8_t seq;
	uint32_t t;
	int all;

	world_init(&w, 241, 0);
	m = mesh_init(&w);
	(void)mesh_gw(m, 0, 0, TEST_CHANNEL(0));
	(void)mesh_leaf(m, 20, 0, TEST_CHANNEL(0));
	(void)mesh_router(m, 0, 20, TEST_CHANNEL(0), TEST_CHANNEL(1));
	(void)mesh_leaf(m, 0, 40, TEST_CHANNEL(1));
	(void)mesh_leaf(m, 10, 40, TEST_CHANNEL(1));
	(void)mesh_leaf(m, -20, 0, TEST_CHANNEL(0));
	mesh_start(m);
	mesh_run(m, 60000, 5000);
	zassert_equal(mesh_parent(m, L3), R);
	mesh_stop_node(m, AWAY); /* off when they change */
	mesh_run(m, 5000, 5000);

	cfg = m->node[GW].dev.settings;
	cfg.version = 9;
	cfg.rekey.retry_s = 45;
	zassert_ok(onrp_node_settings_set(&m->node[GW].dev, &cfg, NULL)); /* its own, as the radio */
	zassert_equal(onrp_sink_settings_share(&m->node[GW].dev, &cfg), 1, "given");
	seq = m->node[GW].dev.cdd.cdc.seq;
	for (t = 0, all = 0; t < 60000U && all < 4; t += 1000U) {
		mesh_run(m, 1000, 1000);
		all = runs(m, L1, 9, 45) + runs(m, R, 9, 45) + runs(m, L2, 9, 45) + runs(m, L3, 9, 45);
	}
	printf("mesh cdd cfg: every running node runs v9 after %u ms\n", (unsigned int)t);
	zassert_equal(all, 4, "every running node, two hops too");
	zassert_false(runs(m, AWAY, 9, 45), "the node that is off has not");

	mesh_start_node(m, AWAY);
	for (t = 0; t < 120000U && !runs(m, AWAY, 9, 45); t += 1000U) {
		mesh_run(m, 1000, 1000);
	}
	printf("mesh cdd cfg: the node that was off runs v9 %u ms after its start\n",
	       (unsigned int)t);
	zassert_true(runs(m, AWAY, 9, 45), "the node that was off takes them when it is back");

	/* The same settings again: no change, nobody fetches anything. */
	zassert_equal(onrp_sink_settings_share(&m->node[GW].dev, &cfg), 0, "the same");
	zassert_equal(m->node[GW].dev.cdd.cdc.seq, seq, "the same settings change nothing");
	mesh_check(m);
}

ZTEST_SUITE(mesh_cdd_cfg, NULL, NULL, NULL, NULL, NULL);
