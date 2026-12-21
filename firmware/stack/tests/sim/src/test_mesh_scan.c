// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * Rule T3: a router's first scan leaves its PT what it needs,
 * also when the PT has no slot. The gateway; a node that may route whose
 * link is random access only and always listening ("listening", as a
 * Thingy without Power Const has it). Its parent makes it a router; its
 * new cell scans: with the network's beacon channel it listens there for
 * a Network Beacon period and measures a frame per channel, about 5 s
 * (ft_scan_listen.c); without it, every channel for a Cluster Beacon
 * period (E1), about 20 s. Both ways:
 *  - Its PT hears its parent's Cluster Beacons all the while: no window
 *    refused, skipped or missed, nothing overlapped on its radio.
 *  - A report sent by random access in the middle of the scan arrives
 *    before the scan ends.
 *  - Then it routes.
 * (Before: the measurement ran 200 frames back to back, the PT's windows
 * and its random access were refused for the whole scan.)
 *
 * And what the listening is for: a cell nearby that the new router's
 * parent does not name — another gateway's — announces itself on the
 * beacon channel, and the new router keeps off its channel. Every other
 * channel carries a weak signal here, so a measurement of one frame alone
 * takes that cell's channel: its beacons come once in 2 s.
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
	return ft->running && ft->state == ONRP_MAC_STATE_SCAN && !ft->ft->scanned;
}

static void report(struct mesh_node *nd)
{
	uint8_t p[8];

	sys_put_le32(nd->long_id, p);
	sys_put_le32(nd->seq, &p[4]);
	if (onrp_node_send(&nd->dev, ONRP_NODE_BACKEND, ONRP_NODE_ENDPOINT_APP, ONRP_NODE_QOS_0, p,
			   sizeof(p)) > 0) {
		nd->seq++;
	}
}

static uint32_t secs(uint64_t ticks)
{
	return (uint32_t)(ticks / ONRP_PHY_TICKS_PER_MS / 1000U);
}

static void first_scan(bool beacon_channel)
{
	struct mesh *m;
	struct mesh_node *nd;
	const struct onrp_mac *pt;
	/* The report goes out in the middle of the scan. */
	int report_at = beacon_channel ? 20 : 50;

	world_init(&w, 41, 0);
	onrp_airtime_selector_set(select_profile);
	zassert_ok(onrp_airtime_profile_register(&listening));
	m = mesh_init(&w);
	m->router_idle_s = 65535; /* it stays a router */
	m->no_beacon_channel = !beacon_channel;
	(void)mesh_gw(m, 0, 0, TEST_CHANNEL(beacon_channel ? 2 : 0));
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
	zassert_false(pt->pt->as.alloc.valid, "its link has no slot");

	uint64_t t0 = onrp_sim_now(&w), sent = 0, arrived = 0;
	uint32_t b0 = pt->stats.beacons, w0 = pt->stats.data.win_err, k0 = pt->stats.claim_skip;
	uint32_t m0 = pt->stats.missed, o0 = nd->dev.mux.stats.overlaps, g0 = nd->got;

	for (int t = 0; t < 600 && scanning(nd->dev.ft); t++) {
		onrp_sim_run_for(&w, MS(100));
		zassert_equal(pt->state, ONRP_MAC_STATE_SYNCED, "its PT stays synced");
		zassert_equal(pt->pt->as.state, ONRP_MAC_ASSOC_DONE, "... and associated");
		if (sent == 0 && t == report_at) {
			report(nd); /* random access, 2 or 5 s into the scan */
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
	if (beacon_channel) {
		zassert_true(s >= 4 && s <= 8, "a Network Beacon period, a frame per channel: %u s", s);
		zassert_true(nd->dev.ft->ft->n_near >= 1, "its parent's channel was announced there");
	} else {
		zassert_true(s >= 15, "a Cluster Beacon period per channel");
	}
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
	zassert_true(pt->pt->as.ft_mode, "associated as a router");
	mesh_check(m);
}

ZTEST(mesh_scan, test_keeps_off_a_cell_announced_there)
{
	static struct onrp_mac other;
	static struct ind_log other_log;
	struct onrp_mac_cfg oc;
	struct mesh *m;
	const struct onrp_mac *ft;
	bool started = false;
	int od;

	world_init(&w, 43, 0);
	onrp_airtime_selector_set(select_profile);
	zassert_ok(onrp_airtime_profile_register(&listening));
	m = mesh_init(&w);
	m->router_idle_s = 65535;
	(void)mesh_gw(m, 0, 0, TEST_CHANNEL(2));
	(void)mesh_capable(m, 30, 0, 0, 0);
	ft = m->node[R].dev.ft;
	onrp_mac_cfg_defaults(&oc);
	oc.radio.channel = TEST_CHANNEL(5);
	for (int i = 1; i < TEST_CHANNELS; i++) {
		if (i != 2 && i != 5) {
			interferer(&w, TEST_CHANNEL(i), -80); /* "possible", not free */
		}
	}
	od = node_at(&w, 30, 45);
	mesh_start(m);
	for (int t = 0; t < 1800 && ft->state != ONRP_MAC_STATE_BEACON; t++) {
		onrp_sim_run_for(&w, MS(100));
		if (t % 50 == 49 && m->node[R].assoc) {
			report(&m->node[R]); /* its parent's ask comes in an answer */
		}
		/* The other gateway starts when the node has its parent: the
		 * node's own search did not hear it. */
		if (!started && m->node[R].assoc) {
			mac_node(&w, od, &other, ONRP_MAC_ROLE_FT, 0x00000900U, &oc, &other_log);
			started = true;
		}
	}
	zassert_equal(mesh_parent(m, R), GW, "under its own gateway");
	zassert_equal(ft->state, ONRP_MAC_STATE_BEACON, "made a router, its cell beacons");
	TC_PRINT("the new cell on channel %u; %u channels announced on the beacon channel\n",
		 ft->ft->carrier, ft->ft->n_near);
	zassert_true(ft->ft->n_near >= 2, "its parent's and the other gateway's");
	zassert_not_equal(ft->ft->carrier, TEST_CHANNEL(5), "on the other gateway's channel");
	zassert_not_equal(ft->ft->carrier, TEST_CHANNEL(2), "on its parent's channel");
}

/* A second gateway that starts beside a running one keeps off its
 * channel the same way: it listens on the beacon channel before it
 * measures. The weak signal everywhere else again: a frame alone took the
 * running one's channel (a second gateway of the bench did so). */
ZTEST(mesh_scan, test_gateway_keeps_off_a_cell_announced_there)
{
	static struct onrp_mac first, second;
	static struct ind_log first_log, second_log;
	struct onrp_mac_cfg fc, sc;
	int a, b;

	world_init(&w, 47, 0);
	onrp_mac_cfg_defaults(&fc);
	fc.radio.channel = TEST_CHANNEL(5);
	onrp_mac_cfg_defaults(&sc); /* radio.channel 0: it scans */
	for (int i = 1; i < TEST_CHANNELS; i++) {
		if (i != 5) {
			interferer(&w, TEST_CHANNEL(i), -80); /* "possible", not free */
		}
	}
	a = node_at(&w, 0, 0);
	b = node_at(&w, 30, 0);
	mac_node(&w, a, &first, ONRP_MAC_ROLE_FT, 0x00000900U, &fc, &first_log);
	onrp_sim_run_for(&w, MS(3000)); /* it beacons, on both channels */
	mac_node(&w, b, &second, ONRP_MAC_ROLE_FT, 0x00000a00U, &sc, &second_log);
	for (int t = 0; t < 300 && second.state != ONRP_MAC_STATE_BEACON; t++) {
		onrp_sim_run_for(&w, MS(100));
	}
	zassert_equal(second.state, ONRP_MAC_STATE_BEACON, "the second gateway's cell beacons");
	TC_PRINT("the second gateway on channel %u; %u channel(s) announced on the beacon "
		 "channel\n", second.ft->carrier, second.ft->n_near);
	zassert_true(second.ft->n_near >= 1, "the first gateway's channel was announced there");
	zassert_not_equal(second.ft->carrier, TEST_CHANNEL(5), "on the first gateway's channel");
}

ZTEST(mesh_scan, test_first_scan_without_slot)
{
	first_scan(true);
}

ZTEST(mesh_scan, test_first_scan_without_beacon_channel)
{
	first_scan(false);
}

ZTEST_SUITE(mesh_scan, NULL, NULL, NULL, NULL, NULL);
