// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * Plan 4.5c: a slot that keeps failing is moved (TS 103 636-4 5.4.3: the
 * FT re-assigns resources that do not meet the target quality; rule
 * N1). A gateway and three nodes; then something on the channel hits one
 * node's uplink part in every period — as another cell's child on the
 * same channel would whose slot locks onto it — 7 dB below its signal:
 * the header decodes, the payload (MCS3 needs 9 dB) does not, the answer
 * after it is clean. Within two periods the gateway gives that node a
 * new slot in its answers; the node takes it, nothing is lost, the
 * others notice nothing.
 */

#include <stdio.h>

#include <zephyr/ztest.h>

#include "mesh_net.h"
#include "scenario.h"

static struct onrp_sim w;

/* The gateway's view of node i. */
static void child(const struct mesh *m, int i, struct onrp_mac_child_info *ci)
{
	for (unsigned int k = 0; onrp_mac_child_get(m->node[0].dev.ft, k, ci) == 0; k++) {
		if (ci->long_id == m->node[i].long_id) {
			return;
		}
	}
	zassert_unreachable("node %d is no child", i);
}

ZTEST(mesh_slot, test_failing_slot_moves)
{
	struct onrp_mac_child_info before, after;
	struct mesh *m;
	int hit;

	world_init(&w, 81, 0);
	m = mesh_init(&w);
	(void)mesh_gw(m, 0, 0, TEST_CHANNEL(0));
	for (int i = 0; i < 3; i++) {
		(void)mesh_leaf(m, 20, i * 10 - 10, TEST_CHANNEL(0));
	}
	hit = 2;
	mesh_start(m);
	mesh_run(m, 30000, 1000);
	zassert_true(m->node[hit].assoc);
	child(m, hit, &before);
	zassert_true(before.alloc.valid && before.alloc.next_time != 0);

	const struct onrp_sim_interferer in = {
		.carrier = TEST_CHANNEL(0),
		.power_q1 = (int16_t)(before.rssi_2 - 14), /* 7 dB below it */
		.period = before.alloc.repeat * ONRP_PHY_FRAME_TICKS,
		.on = before.alloc.len * ONRP_PHY_SUBSLOT_TICKS,
		.phase = before.alloc.next_time,
	};

	zassert_true(onrp_sim_interferer_add(&w, &in) >= 0);
	for (int i = 1; i < m->n; i++) {
		m->node[i].got = 0;
		m->node[i].max_gap = 0;
	}
	mesh_run(m, 30000, 1000);
	child(m, hit, &after);
	printf("mesh slot: node %d moved from block %u frame %u to block %u frame %u; "
	       "gateway moves %u, node %u, its reports %u, longest gap %llu ms\n",
	       hit, before.alloc.block, (unsigned int)before.alloc.first_frame, after.alloc.block,
	       (unsigned int)after.alloc.first_frame, (unsigned int)m->node[0].dev.ft->stats.moved,
	       (unsigned int)m->node[hit].dev.pt->stats.moved, m->node[hit].got,
	       (unsigned long long)(m->node[hit].max_gap / ONRP_PHY_TICKS_PER_MS));
	zassert_equal(m->node[0].dev.ft->stats.moved, 1);
	zassert_equal(m->node[hit].dev.pt->stats.moved, 1);
	zassert_equal(m->node[hit].dev.pt->stats.lost, 0, "the link held");
	/* Two uplinks failed and came again later: in flight at the end. */
	zassert_true(m->node[hit].got >= 25, "%u reports", m->node[hit].got);
	zassert_true(m->node[hit].max_gap <= ONRP_PHY_MS_TO_TICKS(4000), "a gap");
	for (int i = 1; i < m->n; i++) {
		zassert_equal(m->node[i].dev.pt->stats.lost, 0, "node %d", i);
		zassert_equal(m->node[i].sent_lost, 0, "node %d lost an SDU", i);
	}
	mesh_check(m);
	zassert_equal(onrp_sim_overflows(&w), 0);
}

ZTEST_SUITE(mesh_slot, NULL, NULL, NULL, NULL, NULL);
