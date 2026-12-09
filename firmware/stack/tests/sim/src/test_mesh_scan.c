// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * Plan 4.11, rule T3: a router's first scan leaves its PT what it needs,
 * also when the PT has no slot. The gateway; a node that may route whose
 * link is random access only and always listening ("listening", as a
 * Thingy without Power Const has it). Its parent makes it a router; its
 * new cell measures every channel for a Cluster Beacon period (E1),
 * about 20 s.
 *  - Its PT hears its parent's Cluster Beacons all the while: no window
 *    refused, skipped or missed, nothing overlapped on its radio.
 *  - A report sent by random access in the middle of the scan arrives
 *    before the scan ends.
 *  - Then it routes.
 * (Before: the measurement ran 200 frames back to back, the PT's windows
 * and its random access were refused for the whole scan.)
 */

#include <zephyr/sys/byteorder.h>
#include <zephyr/ztest.h>

#include <onrp/mac/airtime.h>

#include "mesh_net.h"
#include "scenario.h"

#define GW 0
#define R  1

static struct onrp_sim w;

static const struct onrp_airtime_profile listening = {
	.id = 9,
	.name = "listening",
	.label = "Spares, no slot",
	.link = {.repetition = 0, .length = ONRP_AIRTIME_LENGTH_NETWORK, .listen_every = 1,
		 .always_listen = true},
};

static const struct onrp_airtime_profile *select_profile(const struct onrp_airtime_who *who)
{
	return who->pledge     ? NULL
	       : who->ft_mode   ? &test_router
	       : who->can_route ? &listening
				: NULL;
}

static bool scanning(const struct onrp_mac *ft)
{
	return ft->running && ft->state == ONRP_MAC_STATE_SCAN && !ft->ft.scanned;
}

static void report(struct mesh_node *nd)
{
	uint8_t p[8];

	sys_put_le32(nd->long_id, p);
	sys_put_le32(nd->seq, &p[4]);
	if (onrp_node_send(&nd->dev, ONRP_NODE_BACKEND, ONRP_CVG_EP_APP, ONRP_NODE_QOS_0, p,
			   sizeof(p)) > 0) {
		nd->seq++;
	}
}

static uint32_t secs(uint64_t ticks)
{
	return (uint32_t)(ticks / ONRP_PHY_TICKS_PER_MS / 1000U);
}

ZTEST(mesh_scan, test_first_scan_without_slot)
{
	struct mesh *m;
	struct mesh_node *nd;
	const struct onrp_mac *pt;

	world_init(&w, 41, 0);
	onrp_airtime_selector_set(select_profile);
	zassert_ok(onrp_airtime_profile_register(&listening));
	m = mesh_init(&w);
	m->router_idle_s = 65535; /* it stays a router */
	(void)mesh_gw(m, 0, 0, TEST_CHANNEL(0));
	(void)mesh_capable(m, 30, 0, 0, 0);
	nd = &m->node[R];
	pt = nd->dev.pt;
	mesh_start(m);

	/* Associated, reporting; then its parent makes it a router. */
	for (int t = 0; t < 1800 && !scanning(nd->dev.ft); t++) {
		onrp_sim_run_for(&w, MS(100));
		if (t % 50 == 49 && nd->assoc) {
			report(nd);
		}
	}
	zassert_true(scanning(nd->dev.ft), "made a router, its cell scans");
	zassert_false(pt->pt.as.alloc.valid, "its link has no slot");

	uint64_t t0 = onrp_sim_now(&w), sent = 0, arrived = 0;
	uint32_t b0 = pt->stats.beacons, w0 = pt->stats.data.win_err, k0 = pt->stats.claim_skip;
	uint32_t m0 = pt->stats.missed, o0 = nd->dev.mux.stats.overlaps, g0 = nd->got;

	for (int t = 0; t < 600 && scanning(nd->dev.ft); t++) {
		onrp_sim_run_for(&w, MS(100));
		zassert_equal(pt->state, ONRP_MAC_STATE_SYNCED, "its PT stays synced");
		zassert_equal(pt->pt.as.state, ONRP_MAC_ASSOC_DONE, "... and associated");
		if (sent == 0 && t == 50) {
			report(nd); /* random access, 5 s into the scan */
			sent = onrp_sim_now(&w);
		}
		if (sent != 0 && arrived == 0 && nd->got > g0) {
			arrived = onrp_sim_now(&w);
		}
	}

	uint32_t s = secs(onrp_sim_now(&w) - t0);
	uint32_t beacons = pt->stats.beacons - b0;

	TC_PRINT("scan %u s: %u beacons, %u windows refused, %u skipped, %u missed, %u overlaps; "
		 "the report in %u ms\n",
		 s, beacons, pt->stats.data.win_err - w0, pt->stats.claim_skip - k0,
		 pt->stats.missed - m0, nd->dev.mux.stats.overlaps - o0,
		 arrived != 0 ? (unsigned int)((arrived - sent) / ONRP_PHY_TICKS_PER_MS) : 0U);
	zassert_false(scanning(nd->dev.ft), "the scan ended");
	zassert_true(s >= 15, "a Cluster Beacon period per channel");
	zassert_true(beacons + 1U >= s / 2U, "every Cluster Beacon heard: %u in %u s", beacons, s);
	zassert_equal(pt->stats.data.win_err, w0, "no window refused");
	zassert_equal(pt->stats.claim_skip, k0, "no beacon window skipped");
	zassert_equal(pt->stats.missed, m0, "no beacon missed");
	zassert_equal(nd->dev.mux.stats.overlaps, o0, "nothing overlapped on its radio");
	zassert_true(arrived != 0, "the report sent during the scan arrived during it");

	/* Then it tells its parent and routes. */
	for (int t = 0; t < 300 && nd->dev.ft->state != ONRP_MAC_STATE_BEACON; t++) {
		onrp_sim_run_for(&w, MS(100));
	}
	zassert_equal(nd->dev.ft->state, ONRP_MAC_STATE_BEACON, "its cell beacons");
	zassert_true(pt->pt.as.ft_mode, "associated as a router");
	mesh_check(m);
}

ZTEST_SUITE(mesh_scan, NULL, NULL, NULL, NULL, NULL);
