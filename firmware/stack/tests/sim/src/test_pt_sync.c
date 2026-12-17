// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * PT: FT search and frame sync (TS 103 636-4 5.1.4, rule A1): it finds
 * the FT on a channel it does not know within one search pass; with
 * ±20 ppm clocks its copy of the FT's grid stays within a few ticks once
 * the drift is measured; of two FTs it takes the lower route cost, then
 * the stronger; a Network Beacon alone leads it to the Cluster Beacon.
 */

#include <zephyr/ztest.h>

#include "scenario.h"

#define FT_ID  0x00000101U
#define FT2_ID 0x00000102U
#define PT_ID  0x00000201U

/* Search dwell per channel: cluster period (2 s) + 2 frames. */
#define DWELL MS(2020)

static struct onrp_sim w;
static struct onrp_mac ft, ft2, pt;
static struct ind_log ft_log, ft2_log, pt_log;

static struct onrp_mac_cfg on_channel(uint16_t carrier)
{
	struct onrp_mac_cfg c;

	onrp_mac_cfg_defaults(&c);
	c.radio.channel = carrier;
	return c;
}

/* The FT frame whose start the PT has as its anchor (via world time). */
static uint32_t ft_frame_of(int n_ft, int n_pt, uint64_t pt_time)
{
	struct onrp_mac_status fs;
	uint64_t ft_time = onrp_sim_local_time(&w, n_ft, onrp_sim_global_time(&w, n_pt, pt_time));

	zassert_ok(onrp_mac_status_get(&ft, &fs));
	return (uint32_t)((ft_time - fs.frame0 + ONRP_PHY_FRAME_TICKS / 2U) / ONRP_PHY_FRAME_TICKS);
}

ZTEST(mac_pt_sync, test_finds_ft_on_unknown_channel)
{
	struct onrp_mac_cfg fc = on_channel(TEST_CHANNEL(7)); /* 1671 */
	struct onrp_mac_cfg pc = on_channel(0);

	/* Without the network's beacon channel (test_mesh_nbc.c has it). */
	fc.beacon.network_channel = 0;
	pc.beacon.network_channel = 0;
	world_init(&w, 3, 0);
	int n_pt = node_at(&w, 20, 0);
	int n_ft = node_at(&w, 0, 0);

	mac_node(&w, n_pt, &pt, ONRP_MAC_ROLE_PT, PT_ID, &pc, &pt_log);
	mac_node(&w, n_ft, &ft, ONRP_MAC_ROLE_FT, FT_ID, &fc, &ft_log);
	onrp_sim_run_for(&w, MS(30000));

	const struct onrp_mac_sync *s = &pt_log.syncs[0];

	zassert_equal(pt_log.locked, 1);
	zassert_equal(s->event, ONRP_MAC_SYNC_LOCKED);
	zassert_equal(s->ft_long_id, FT_ID);
	zassert_equal(s->carrier, TEST_CHANNEL(7));
	/* One pass over the 11 channels, then the choice: 22.2 s. */
	zassert_true(pt_log.locked_at >= TEST_CHANNELS * DWELL);
	zassert_true(pt_log.locked_at <= TEST_CHANNELS * DWELL + MS(5), "locked at %u ms",
		     (unsigned int)(pt_log.locked_at / ONRP_PHY_TICKS_PER_MS));
	TC_PRINT("FT on channel 1671 found after %u ms\n",
		 (unsigned int)(pt_log.locked_at / ONRP_PHY_TICKS_PER_MS));
	/* SFN = the FT's frame number of that Cluster Beacon, mod 256. */
	zassert_equal(s->sfn, (uint8_t)ft_frame_of(n_ft, n_pt, s->frame_start));
	/* Then it follows every Cluster Beacon (same clocks: offset 0). */
	zassert_true(pt_log.sync >= 3);
	zassert_equal(pt_log.syncs[2].event, ONRP_MAC_SYNC_TRACKED);
	zassert_within(pt_log.syncs[2].offset, 0, 1);
	zassert_equal(pt_log.lost, 0);
}

ZTEST(mac_pt_sync, test_grid_under_drift)
{
	struct onrp_mac_cfg cfg = cfg_on_carrier();
	struct onrp_mac_status st;
	uint64_t pred;

	world_init(&w, 6, 0);
	int n_ft = node_at(&w, 0, 0);
	int n_pt = node_at(&w, 10, 0);

	/* FT 20 ppm fast, PT 20 ppm slow, both with an offset. */
	zassert_ok(onrp_sim_node_clock_set(&w, n_ft, MS(123), ONRP_SIM_PPM(20)));
	zassert_ok(onrp_sim_node_clock_set(&w, n_pt, MS(7), ONRP_SIM_PPM(-20)));
	/* The PT 10 ms after the FT: its search dwell ends after Cluster
	 * Beacon 200 (the FT's grid starts two frames after it). */
	mac_node(&w, n_ft, &ft, ONRP_MAC_ROLE_FT, FT_ID, &cfg, &ft_log);
	onrp_sim_run_for(&w, MS(10));
	mac_node(&w, n_pt, &pt, ONRP_MAC_ROLE_PT, PT_ID, &cfg, &pt_log);
	onrp_sim_run_for(&w, MS(61000));

	zassert_equal(pt_log.lost, 0);
	zassert_equal(onrp_mac_stats(&pt)->missed, 0);
	zassert_true(pt_log.sync >= 29, "syncs %d", pt_log.sync);
	/* First prediction without a drift estimate: 40 ppm of 2 s early. */
	zassert_equal(pt_log.syncs[1].event, ONRP_MAC_SYNC_TRACKED);
	zassert_within(pt_log.syncs[1].offset, -5530, 3, "offset %d", pt_log.syncs[1].offset);
	zassert_true(pt_log.syncs[1].drift_valid);
	zassert_within(pt_log.syncs[1].drift_ppb, -40000, 20, "drift %d", pt_log.syncs[1].drift_ppb);
	/* From then on the grid error stays within 3 ticks (43 ns). */
	int32_t worst = 0;

	for (int i = 2; i < pt_log.sync && i < IND_MAX; i++) {
		zassert_within(pt_log.syncs[i].offset, 0, 3, "beacon %d: offset %d", i,
			       pt_log.syncs[i].offset);
		worst = MAX(worst, pt_log.syncs[i].offset < 0 ? -pt_log.syncs[i].offset
						       : pt_log.syncs[i].offset);
	}
	/* Mid-period (1 s after the last beacon): the PT's frame start
	 * against the FT's true one, both in the PT's clock. */
	zassert_ok(onrp_mac_status_get(&pt, &st));
	zassert_ok(onrp_mac_pt_frame_time(&pt, 100, &pred));

	uint32_t k = ft_frame_of(n_ft, n_pt, st.anchor) + 100U;
	struct onrp_mac_status fs;

	zassert_ok(onrp_mac_status_get(&ft, &fs));

	uint64_t truth_ft = fs.frame0 + (uint64_t)k * ONRP_PHY_FRAME_TICKS;
	uint64_t truth = onrp_sim_local_time(&w, n_pt, onrp_sim_global_time(&w, n_ft, truth_ft));
	int64_t err = (int64_t)(pred - truth);

	zassert_within(err, 0, 3, "grid error %d ticks", (int)err);
	TC_PRINT("±20 ppm: first offset %d ticks, drift %d ppb, then |offset| <= %d, "
		 "mid-period error %d ticks\n",
		 pt_log.syncs[1].offset, pt_log.syncs[1].drift_ppb, worst, (int)err);
}

/* PT at the origin, FT A at 60 m on 1661, FT B at 10 m on 1673. */
static void two_fts(uint64_t seed, uint8_t cost_b)
{
	struct onrp_mac_cfg fa = on_channel(TEST_CHANNEL(2));
	struct onrp_mac_cfg fb = on_channel(TEST_CHANNEL(8));

	world_init(&w, seed, 0);
	mac_node(&w, node_at(&w, 0, 0), &pt, ONRP_MAC_ROLE_PT, PT_ID, NULL, &pt_log);
	mac_attach(&w, node_at(&w, 60, 0), &ft, ONRP_MAC_ROLE_FT, FT_ID, &fa, &ft_log);
	mac_attach(&w, node_at(&w, 10, 0), &ft2, ONRP_MAC_ROLE_FT, FT2_ID, &fb, &ft2_log);
	/* B as a router one hop from a sink (in a mesh it comes from its parent). */
	zassert_ok(onrp_mac_ft_route_set(&ft2, 0x0000AAAAU, cost_b));
	zassert_ok(onrp_mac_start(&ft));
	zassert_ok(onrp_mac_start(&ft2));
	onrp_sim_run_for(&w, MS(25000));
	zassert_equal(pt_log.locked, 1);
}

ZTEST(mac_pt_sync, test_two_fts_cost_then_rssi)
{
	/* Lower route cost wins over a 23 dB stronger signal. */
	two_fts(7, 2);
	zassert_equal(pt_log.syncs[0].ft_long_id, FT_ID);
	zassert_equal(pt_log.syncs[0].carrier, TEST_CHANNEL(2));
	zassert_equal(pt_log.syncs[0].route_cost, 0);

	/* Equal cost: the stronger one. */
	two_fts(7, 0);
	zassert_equal(pt_log.syncs[0].ft_long_id, FT2_ID);
	zassert_equal(pt_log.syncs[0].carrier, TEST_CHANNEL(8));

	struct onrp_mac_status st;

	zassert_ok(onrp_mac_status_get(&pt, &st));
	zassert_equal(st.candidates, 2, "both FTs heard in the pass");
}

ZTEST(mac_pt_sync, test_network_beacon_leads_to_cluster_beacon)
{
	struct onrp_mac_cfg fc = cfg_on_carrier();
	struct onrp_mac_cfg pc = cfg_on_carrier();

	/* The PT dwells 520 ms; started at 0.8 s it hears only the Network
	 * Beacon of frame 100 (1.01 s), which points at frame 200. */
	pc.beacon.cluster_period_ms = 500;
	world_init(&w, 8, 0);
	int n_ft = node_at(&w, 0, 0);
	int n_pt = node_at(&w, 10, 0);

	mac_node(&w, n_ft, &ft, ONRP_MAC_ROLE_FT, FT_ID, &fc, &ft_log);
	mac_attach(&w, n_pt, &pt, ONRP_MAC_ROLE_PT, PT_ID, &pc, &pt_log);
	onrp_sim_run_for(&w, MS(800));
	zassert_ok(onrp_mac_start(&pt));
	onrp_sim_run_for(&w, MS(1600));

	zassert_equal(pt_log.beacon[0].kind, ONRP_MAC_BEACON_NETWORK);
	zassert_equal(pt_log.locked, 1);
	zassert_equal(pt_log.syncs[0].event, ONRP_MAC_SYNC_LOCKED);
	zassert_equal(pt_log.syncs[0].sfn, 200 & 0xFF);
	zassert_equal(ft_frame_of(n_ft, n_pt, pt_log.syncs[0].frame_start), 200);
	/* Predicted from the Network Beacon's Time to next: exact here. */
	zassert_within(pt_log.syncs[0].offset, 0, 1);
}

ZTEST_SUITE(mac_pt_sync, NULL, NULL, NULL, NULL, NULL);
