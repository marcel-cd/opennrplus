// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * Plan 4.5b: who becomes a router (rule E1; doc/stack/mesh.org section
 * 15). 29 nodes that may route and a gateway, nothing set by hand: every
 * node searches all 11 channels, every router scans for its own. With 2,
 * 3 and 4 routers per parent:
 *  - one room (all within 30 m): the gateway appoints its limit, the
 *    edge first; every node stays with the gateway (16 through it against
 *    32 through a router);
 *  - a hall (450 × 50 m, the radio reaches about 180 m): the tree grows
 *    level by level; no node is left without a parent;
 *  - in both, a router without a child for mesh.router_idle_s (300 s)
 *    gives the role back, its parent then makes routers on need only (the
 *    user's choice b): in the end every router has a child.
 * Every node reports every 10 s; nothing may collide (T3).
 */

#include <zephyr/ztest.h>

#include "mesh_net.h"
#include "scenario.h"

static struct onrp_sim w;

static struct mesh *setup(uint64_t seed, uint8_t routers, bool hall)
{
	struct mesh *m;

	world_init(&w, seed, 0);
	m = mesh_init(&w);
	m->routers_per_parent = routers; /* the network's (C2) */

	(void)mesh_gw(m, 0, hall ? 25 : 0, TEST_CHANNEL(0));
	for (int i = 0; i < 29; i++) {
		int32_t x = hall ? 30 + (i / 3) * 45 : (i % 6) * 10 - 25;
		int32_t y = hall ? (i % 3) * 25 : (i / 6) * 10 - 20;

		(void)mesh_capable(m, x, y, 0, 0);
	}
	for (int i = 0; i < m->n; i++) {
		zassert_ok(onrp_sim_node_clock_set(&w, m->node[i].ix, 999U * (uint64_t)i,
						   ONRP_SIM_PPM((i * 7) % 21 - 10)));
	}
	mesh_start(m);
	return m;
}

static void judge(struct mesh *m, const char *what, uint8_t routers, bool hall)
{
	struct mesh_shape s;
	unsigned int got = 0, sent = 0;

	for (int i = 1; i < m->n; i++) {
		m->node[i].got = 0;
		m->node[i].seq = 0;
	}
	mesh_run(m, 120000, 10000);
	mesh_sum(m, &s);
	mesh_sum_print(what, &s);
	for (int i = 1; i < m->n; i++) {
		got += m->node[i].got;
		sent += m->node[i].seq;
	}
	printf("mesh %s: %u of %u reports in 2 min\n", what, got, sent);
	zassert_equal(s.orphans, 0, "%s: %u without a parent", what, s.orphans);
	zassert_equal(s.idle, 0, "%s: %u routers without a child", what, s.idle);
	if (!hall) {
		zassert_equal(s.routers, 0, "%s: %u route", what, s.routers);
		zassert_equal(s.depth, 1, "%s: all with the gateway", what);
	} else {
		zassert_true(s.depth >= 2, "%s: depth %u", what, s.depth);
	}
	zassert_true(got + 29U >= sent, "%s: %u of %u", what, got, sent); /* in flight */
	mesh_check(m);
	zassert_equal(onrp_sim_overflows(&w), 0);
}

ZTEST(mesh_who, test_room)
{
	static const char *const name[] = {"room, 2 per parent", "room, 3 per parent",
					   "room, 4 per parent"};

	for (uint8_t k = 2; k <= 4; k++) {
		struct mesh *m = setup(60 + k, k, false);

		/* The last routers start some 170 s in (a scan of 2 s per
		 * channel, 4.5c): past their mesh.router_idle_s. */
		mesh_run(m, 600000, 10000);
		judge(m, name[k - 2], k, false);
	}
}

ZTEST(mesh_who, test_hall)
{
	static const char *const name[] = {"hall, 2 per parent", "hall, 3 per parent",
					   "hall, 4 per parent"};

	for (uint8_t k = 2; k <= 4; k++) {
		struct mesh *m = setup(70 + k, k, true);

		/* The last routers start some 300 s in (a scan of 2 s per
		 * channel, 4.5c); one made on need waits for its first child
		 * the longest search pause and two passes (E1: 600 + 2 × 20 s;
		 * in the hall the askers mostly join another router): past
		 * that. */
		mesh_run(m, 900000, 10000);
		mesh_print(m);
		judge(m, name[k - 2], k, true);
	}
}

ZTEST_SUITE(mesh_who, NULL, NULL, NULL, NULL, NULL);
