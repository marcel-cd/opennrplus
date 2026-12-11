// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * A node that sleeps learns a new CDD (TS 103 636-5 Annex C) — the
 * update's control (7.1c), the network's settings — and its parent's
 * number from the answers to its uplinks. The gateway with a low-power leaf (every 250 frames,
 * listened to every 4th) that follows it by T2 only, hearing no beacons,
 * and a leaf that hears them. The gateway announces a new CDD number in its
 * beacons (C.2.1.1) and, since the bench of 2026-12-09, in the Route Info
 * IE of every answer: before, the low-power node never asked for the new
 * content and never took part in the update.
 */

#include <zephyr/ztest.h>

#include "mesh_net.h"
#include "scenario.h"
#include <onrp/sink.h>

#define GW    0
#define SLEEP 1
#define AWAKE 2

static struct onrp_sim w;

ZTEST(mesh_cdd_sleeper, test_a_sleeping_node_learns_a_new_cdd)
{
	static const uint8_t item[] = {1, 2, 3, 4};
	struct mesh *m;
	uint32_t s0, a0;

	world_init(&w, 77, 0);
	m = mesh_init(&w);
	(void)mesh_gw(m, 0, 0, TEST_CHANNEL(0));
	(void)mesh_leaf(m, 20, 0, 0);
	(void)mesh_leaf(m, 0, 20, 0);
	zassert_ok(onrp_mac_power_constrained_set(m->node[SLEEP].dev.pt, true));
	mesh_start(m);
	for (int s = 0; s < 600 && !m->node[SLEEP].dev.pt->pt.d.t2_only; s += 5) {
		mesh_run(m, 5000, 5000);
	}
	zassert_true(m->node[SLEEP].dev.pt->pt.d.t2_only, "it hears no beacons");
	mesh_run(m, 30000, 5000);

	s0 = m->node[SLEEP].cdd_got;
	a0 = m->node[AWAKE].cdd_got;
	zassert_ok(onrp_sink_config_data_set(&m->node[GW].dev, 0x1C74, item, sizeof(item)));
	/* Its uplinks: a keep-alive or a report within 10 s, so two of them. */
	for (int s = 0; s < 30 && m->node[SLEEP].cdd_got == s0; s++) {
		mesh_run(m, 1000, 5000);
	}
	zassert_true(m->node[AWAKE].cdd_got > a0, "the node that hears beacons has it");
	zassert_true(m->node[SLEEP].cdd_got > s0, "the sleeping node has it within 30 s");
	/* It knows its parent's number too, from the answers alone (no beacon
	 * heard): a later push it missed, it asks for itself. */
	uint32_t sink;

	mesh_run(m, 15000, 5000);
	zassert_true(m->node[SLEEP].dev.pt->pt.d.t2_only, "still no beacons");
	zassert_equal(onrp_mac_parent_app_seq(m->node[SLEEP].dev.pt, &sink),
		      onrp_mac_app_seq(m->node[GW].dev.ft), "its parent's number");
	mesh_check(m);
}

ZTEST_SUITE(mesh_cdd_sleeper, NULL, NULL, NULL, NULL, NULL);
