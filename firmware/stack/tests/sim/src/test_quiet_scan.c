// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * A scan that finds no whole frame to measure in (src/mac/core/
 * ft_quiet.c): the search ends, time moves on and the scan takes its way
 * out (ft_scan.c). Both with settings the stack takes — a slot every
 * frame is how a node sends in every frame.
 *
 *  - A node that may route has a slot every frame and is asked to route:
 *    its first scan finds no frame free of its PT's times. No cell: it
 *    stays a node that does not route, logged and counted, tries again
 *    10 s later, and its reports go on. Its parent's ask lapses. (After
 *    the third try the role goes back: test_quiet_scan_role.c.)
 *  - A gateway's child has a slot every frame: the re-scan of its cell,
 *    due after scanStatusValid (300 s), is left out and counted, and is
 *    due again one scanStatusValid later; once the child is gone it runs.
 *    A change of channel asked for meanwhile is off, said by its counter,
 *    and can be asked for again.
 * (Before: the search stepped on without an end, and the MAC did not come
 * back from it.)
 */

#include <zephyr/ztest.h>

#include "mesh_net.h"
#include "scenario.h"

static struct onrp_sim w;

static void spare_every_frame(struct onrp_mac_cfg *c)
{
	zassert_ok(onrp_mac_cfg_key_set(c, "airtime.spare.repetition", 1));
}

static void child_every_frame(struct onrp_mac_cfg *c)
{
	zassert_ok(onrp_mac_cfg_key_set(c, "airtime.default.repetition", 1));
	c->mesh.routers_per_parent = 0; /* a cell of its own, nobody routes */
}

ZTEST(quiet_scan, test_first_scan_finds_no_frame)
{
	struct onrp_mac_child_info ci;
	struct onrp_mac_status st;
	struct mesh *m;

	world_init(&w, 61, 0);
	m = mesh_init(&w);
	m->tune = spare_every_frame;

	int gw = mesh_gw(m, 0, 0, TEST_CHANNEL(0));
	int c = mesh_capable(m, 20, 0, 0, 0); /* it searches, and its cell scans */
	const struct onrp_mac *ft = m->node[c].dev.ft;

	mesh_start(m);
	mesh_run(m, 25000, 5000); /* asked after 10 s, and the run goes on */
	mesh_print(m);

	zassert_equal(mesh_parent(m, c), gw, "it has its link");
	zassert_ok(onrp_mac_child_get(m->node[gw].dev.ft, 0, &ci));
	zassert_equal(ci.alloc.repeat, 1, "a slot every frame");
	zassert_false(ci.ft_mode, "it does not route");
	zassert_equal(onrp_mac_stats(m->node[c].dev.pt)->appointed, 1, "it was asked once");

	/* Its FT: started on its parent's word, no channel, no beacon. */
	zassert_true(ft->running);
	zassert_ok(onrp_mac_status_get(ft, &st));
	zassert_equal(st.state, ONRP_MAC_STATE_SCAN);
	zassert_equal(st.carrier, 0);
	zassert_equal(st.stats.tx, 0, "no beacon of a cell it does not have");
	zassert_equal(st.stats.scans, 1, "one scan, waiting");
	/* Counted as a cell that could not be planned, once per try: the
	 * first when it was asked, the next 10 s later. */
	zassert_true(st.stats.plan_err >= 1 && st.stats.plan_err <= 2, "%u tries",
		     (unsigned int)st.stats.plan_err);

	/* On to 100 s: never a cell, its parent's ask lapsed, and the node
	 * itself went on: its reports arrived. */
	mesh_run(m, 75000, 10000);
	zassert_ok(onrp_mac_status_get(ft, &st));
	zassert_equal(st.carrier, 0);
	zassert_equal(st.stats.tx, 0);
	zassert_true(onrp_mac_stats(m->node[gw].dev.ft)->appoint_lapsed >= 1,
		     "its parent's ask lapsed");
	zassert_true(m->node[c].got >= 7, "%u reports", (unsigned int)m->node[c].got);
	zassert_equal(m->node[c].sent_lost, 0);
	zassert_equal(onrp_sim_overflows(&w), 0);
}

ZTEST(quiet_scan, test_rescan_left_out_and_due_again)
{
	struct onrp_mac_status st;
	struct mesh *m;

	world_init(&w, 62, 0);
	m = mesh_init(&w);
	m->tune = child_every_frame;

	int gw = mesh_gw(m, 0, 0, 0); /* it scans: its cell has a scanStatusValid */
	int leaf = mesh_leaf(m, 10, 0, 0);
	struct onrp_mac *ft = m->node[gw].dev.ft;

	mesh_start(m);
	mesh_run(m, 290000, 10000);
	zassert_equal(mesh_parent(m, leaf), gw);
	zassert_equal(onrp_mac_stats(ft)->scans, 1, "the first scan");
	zassert_equal(onrp_mac_stats(ft)->scan_skip, 0);

	/* scanStatusValid over: every frame holds the child's slot. */
	uint32_t beacons = onrp_mac_stats(ft)->tx;
	uint32_t got = m->node[leaf].got;

	mesh_run(m, 30000, 10000);
	zassert_ok(onrp_mac_status_get(ft, &st));
	zassert_equal(st.stats.scan_skip, 1, "left out once");
	zassert_equal(st.stats.scans, 2);
	zassert_equal(st.state, ONRP_MAC_STATE_BEACON);
	zassert_false(st.scan_valid, "no new measurement: the old one stays over");
	zassert_true(st.stats.tx >= beacons + 10, "its beacons go on");
	zassert_true(m->node[leaf].got >= got + 2, "its child's reports go on");

	/* A change of channel by scan, asked for now: no frame either. It is
	 * off, and can be asked for again. */
	zassert_ok(onrp_mac_ft_channel_move(ft, 0));
	zassert_equal(onrp_mac_stats(ft)->scan_skip, 2);
	zassert_ok(onrp_mac_ft_channel_move(ft, 0), "not -EALREADY: no wish is left over");
	zassert_equal(onrp_mac_stats(ft)->scan_skip, 3);

	/* Not again at once: due one scanStatusValid after it was left out. */
	mesh_run(m, 200000, 10000);
	zassert_equal(onrp_mac_stats(ft)->scan_skip, 3, "not before its time");
	mesh_run(m, 110000, 10000);
	zassert_equal(onrp_mac_stats(ft)->scan_skip, 4, "due again, left out again");

	/* The child gone, forgotten after three keep-alive periods: the
	 * next one due runs. */
	mesh_stop_node(m, leaf);
	mesh_run(m, 310000, 10000);
	zassert_ok(onrp_mac_status_get(ft, &st));
	zassert_equal(st.children, 0);
	zassert_equal(st.stats.scan_skip, 4);
	zassert_equal(st.stats.scans, 6, "1 at its start, 4 left out, 1 run");
	zassert_true(st.scan_valid, "measured again");
	zassert_equal(m->node[leaf].sent_lost, 0);
	zassert_equal(onrp_sim_overflows(&w), 0);
}

ZTEST_SUITE(quiet_scan, NULL, NULL, NULL, NULL, NULL);
