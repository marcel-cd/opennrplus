// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * FT channel selection (TS 103 636-4 5.1.2): the background scan of band
 * 1 (its 11 channels without the network's beacon channel, which is no
 * cell's; one frame each, after a Network Beacon period of listening on
 * the beacon channel, ft_scan_listen.c), free (<= -85 dBm) / possible (<= -75
 * dBm, "-52 dBm - 23 dBm") / busy per subslot, the choice — all free
 * first, else fewest busy, then fewest possible; radio.channel overrides
 * it; scanStatusValid (300 s) starts a re-scan that does not disturb
 * the beacons.
 */

#include <stdio.h>
#include <string.h>

#include <zephyr/ztest.h>

#include "scenario.h"

#define FT_ID 0x00000101U
#define PT_ID 0x00000201U

static struct onrp_sim w;
static struct onrp_mac ft, pt;
static struct ind_log ft_log, pt_log;

/* Every channel except `skip` (and from `end` on) loaded at `dbm`. */
static void load_all_but(int skip, int end, int dbm)
{
	for (int i = 0; i < end; i++) {
		if (i != skip) {
			interferer(&w, TEST_CHANNEL(i), dbm);
		}
	}
}

static void burst(uint16_t carrier, int dbm, uint32_t subslots)
{
	const struct onrp_sim_interferer i = {
		.carrier = carrier, .power_q1 = (int16_t)(2 * dbm),
		.period = ONRP_PHY_FRAME_TICKS, .on = subslots * ONRP_PHY_SUBSLOT_TICKS,
	};

	zassert_true(onrp_sim_interferer_add(&w, &i) >= 0);
}

static void fresh_world(void)
{
	world_init(&w, 2, 0);
}

/* The first scan listens for a Network Beacon period (4 s) and two
 * frames before it measures. */
#define LISTEN_MS 4020U

/* An FT scanning (radio.channel 0); returns the channel it chose. */
static uint16_t run_ft(void)
{
	mac_node(&w, node_at(&w, 0, 0), &ft, ONRP_MAC_ROLE_FT, FT_ID, NULL, &ft_log);
	onrp_sim_run_for(&w, MS(LISTEN_MS + 500U));
	zassert_equal(ft_log.channel, 1);
	zassert_true(ft_log.chan.scanned);
	zassert_equal(ft_log.chan.channels, TEST_CHANNELS - 1, "all but the beacon channel");
	zassert_equal(onrp_mac_stats(&ft)->scans, 1);
	zassert_true(ft_log.tx_ok >= 1, "no beacon after the scan");
	return ft_log.chan.carrier;
}

ZTEST(mac_scan, test_quiet_channel_wins)
{
	struct onrp_mac_status st;

	fresh_world();
	/* Channels 1657..1677 except 1669 carry interferers: odd ones busy
	 * (-60 dBm), even ones possible (-80 dBm). */
	for (int i = 0; i < TEST_CHANNELS; i++) {
		if (TEST_CHANNEL(i) != 1669U) {
			interferer(&w, TEST_CHANNEL(i), (i % 2) ? -60 : -80);
		}
	}
	zassert_equal(run_ft(), 1669);
	zassert_equal(ft_log.chan.free, 48);
	zassert_equal(ft_log.chan.busy + ft_log.chan.possible, 0);
	zassert_ok(onrp_mac_status_get(&ft, &st));
	zassert_equal(st.state, ONRP_MAC_STATE_BEACON);
	zassert_equal(st.carrier, 1669);
	zassert_true(st.scan_valid);
	/* The listening, 10 frames of measurement, then the first beacon. */
	zassert_true(ft_log.tx[0].start_time < MS(LISTEN_MS + 140U), "first beacon at %u us",
		     (unsigned int)ONRP_PHY_TICKS_TO_US(ft_log.tx[0].start_time));
}

ZTEST(mac_scan, test_fewest_busy_then_fewest_possible)
{
	/* Nothing all free. 1675: possible all frame, never busy; 1677:
	 * free mostly, but 4 subslots busy per frame -> 1675 (fewest busy
	 * wins over fewer possible). */
	fresh_world();
	load_all_but(9, 9, -60);
	interferer(&w, TEST_CHANNEL(9), -80);
	burst(TEST_CHANNEL(10), -60, 4);
	zassert_equal(run_ft(), TEST_CHANNEL(9));
	zassert_equal(ft_log.chan.busy, 0);
	zassert_equal(ft_log.chan.possible, 48);

	/* Busy tie (0): 1675 possible all frame, 1677 possible in 10
	 * subslots -> 1677 (fewest possible). */
	fresh_world();
	load_all_but(9, 9, -60);
	interferer(&w, TEST_CHANNEL(9), -80);
	burst(TEST_CHANNEL(10), -80, 10);
	zassert_equal(run_ft(), TEST_CHANNEL(10));
	zassert_equal(ft_log.chan.busy, 0);
	zassert_within(ft_log.chan.possible, 10, 1, "possible %u", ft_log.chan.possible);
}

ZTEST(mac_scan, test_radio_channel_override)
{
	struct onrp_mac_cfg cfg;

	onrp_mac_cfg_defaults(&cfg);
	cfg.radio.channel = 1663;
	world_init(&w, 2, 0);
	/* 1669 is free, 1663 only "possible": the configuration wins. */
	load_all_but(6, TEST_CHANNELS, -80);
	mac_node(&w, node_at(&w, 5, 0), &pt, ONRP_MAC_ROLE_PT, PT_ID, &cfg, &pt_log);
	mac_node(&w, node_at(&w, 0, 0), &ft, ONRP_MAC_ROLE_FT, FT_ID, &cfg, &ft_log);
	onrp_sim_run_for(&w, MS(2500));

	zassert_equal(ft_log.channel, 1);
	zassert_false(ft_log.chan.scanned);
	zassert_equal(ft_log.chan.carrier, 1663);
	zassert_equal(onrp_mac_stats(&ft)->scans, 0, "no scan with radio.channel");
	zassert_equal(pt_log.locked, 1);
	zassert_equal(pt_log.syncs[0].carrier, 1663);
	zassert_equal(pt_log.beacon[0].carrier, 1663);
}

ZTEST(mac_scan, test_rescan_keeps_beacons)
{
	world_init(&w, 4, 0);
	load_all_but(3, TEST_CHANNELS, -60);
	mac_node(&w, node_at(&w, 10, 0), &pt, ONRP_MAC_ROLE_PT, PT_ID, NULL, &pt_log);
	mac_node(&w, node_at(&w, 0, 0), &ft, ONRP_MAC_ROLE_FT, FT_ID, NULL, &ft_log);
	/* scanStatusValid is 300 s: one re-scan in 310 s after the
	 * listening. */
	onrp_sim_run_for(&w, MS(LISTEN_MS + 310000U));

	const struct onrp_mac_stats *s = onrp_mac_stats(&ft);

	zassert_equal(onrp_sim_overflows(&w), 0);
	zassert_equal(ft_log.chan.carrier, TEST_CHANNEL(3));
	zassert_equal(s->scans, 2, "scans %u", s->scans);
	/* 155 Cluster + 78 Network Beacons, none lost to the re-scan. */
	zassert_within(s->tx, 233, 1, "beacons %u", s->tx);
	zassert_equal(s->tx_err, 0);
	zassert_equal(s->late, 0);
	/* The PT found it (one search pass) and never lost it. */
	zassert_equal(pt_log.locked, 1);
	zassert_equal(pt_log.lost, 0);
	zassert_equal(onrp_mac_stats(&pt)->missed, 0);
}

/* Re-scan lines "now looks better" in the MAC log. */
static int better_lines;

static void count_better(void *user, int node, const char *fmt, va_list ap)
{
	char line[160];

	ARG_UNUSED(user);
	ARG_UNUSED(node);
	(void)vsnprintf(line, sizeof(line), fmt, ap);
	better_lines += strstr(line, "now looks better") != NULL;
}

ZTEST(mac_scan, test_rescan_tie_quiet)
{
	/* Every channel all free at the same level (the quiet bench): the
	 * first pick among equals is the rotation's, the re-scan finds no
	 * better class and says nothing. */
	world_init(&w, 5, 0);
	better_lines = 0;
	onrp_sim_log_set(&w, count_better, NULL);
	mac_node(&w, node_at(&w, 0, 0), &ft, ONRP_MAC_ROLE_FT, FT_ID, NULL, &ft_log);
	onrp_sim_run_for(&w, MS(310000));
	zassert_equal(onrp_mac_stats(&ft)->scans, 2);
	zassert_equal(ft_log.chan.free, 48);
	zassert_equal(better_lines, 0, "a tie is not better");
}

ZTEST(mac_scan, test_rescan_own_channel_loaded)
{
	uint16_t own;

	/* The own channel turns busy after the first scan: the re-scan finds
	 * it loaded (CHANNEL_LOADED, 5.1.2) and the cell changes to another
	 * one, mesh.channel_lead_s (30 s) later (rule F1). */
	world_init(&w, 6, 0);
	better_lines = 0;
	onrp_sim_log_set(&w, count_better, NULL);
	own = run_ft();
	interferer(&w, own, -60);
	onrp_sim_run_for(&w, MS(310000));
	zassert_equal(onrp_mac_stats(&ft)->scans, 2);
	zassert_equal(ft_log.chan.carrier, own, "announced, not changed yet");
	onrp_sim_run_for(&w, MS(40000));
	zassert_equal(better_lines, 0);
	zassert_equal(onrp_mac_stats(&ft)->ch_moves, 1);
	zassert_true(ft_log.chan.carrier != own, "the cell left the loaded channel");
}

ZTEST_SUITE(mac_scan, NULL, NULL, NULL, NULL, NULL);
