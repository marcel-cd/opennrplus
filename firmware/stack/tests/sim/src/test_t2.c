// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * Time sync through the ACK (rule T2, doc/architecture.org; doc/stack/
 * mac.md "T2 implementation"): associated (CB_M = 1), a battery PT
 * follows no Cluster Beacon and keeps the FT's grid for a simulated
 * hour only by the corrections in the FT's answers to its keep-alives,
 * the FT's clock 20 ppm fast, the PT's 20 ppm slow. The grid error is
 * what the FT measures at each uplink (STF minus its block start).
 * Without corrections the PT follows the beacons again (fallback).
 */

#include <stdlib.h>

#include <zephyr/ztest.h>

#include <onrp/mac.h>

#include "scenario.h"

#define FT_ID 0x00000101U
#define PT_ID 0x00000201U

static struct onrp_sim w;
static struct onrp_mac ft, pt;
static struct ind_log ft_log, pt_log;

static int world(uint64_t seed, const struct onrp_mac_cfg *cfg, int32_t ft_ppm, int32_t pt_ppm)
{
	world_init(&w, seed, 0);
	int a = node_at(&w, 0, 0);
	int b = node_at(&w, 12, 0);

	zassert_ok(onrp_sim_node_clock_set(&w, a, 0, ONRP_SIM_PPM(ft_ppm)));
	zassert_ok(onrp_sim_node_clock_set(&w, b, MS(123), ONRP_SIM_PPM(pt_ppm)));
	mac_node_keyed(&w, a, &ft, ONRP_MAC_ROLE_FT, FT_ID, cfg, &ft_log);
	onrp_sim_run_for(&w, MS(10));
	mac_attach(&w, b, &pt, ONRP_MAC_ROLE_PT, PT_ID, cfg, &pt_log);
	zassert_ok(onrp_mac_keys_set(&pt, test_cipher_key, test_integrity_key));
	zassert_ok(onrp_mac_power_constrained_set(&pt, true));
	zassert_ok(onrp_mac_start(&pt));
	return b;
}

ZTEST(mac_t2, test_grid_by_t2_for_an_hour)
{
	struct onrp_mac_cfg cfg = cfg_on_carrier();
	struct onrp_mac_child_info c;
	struct onrp_mac_status st = {0};
	int32_t first_min = 0, after = 0;
	uint32_t samples = 0, seen = 0;

	(void)world(51, &cfg, 20, -20);
	until_link(&w, &pt, 8000);
	/* Beacons until the first correction (in the answer to its second
	 * uplink, the keep-alive 10 s later), then T2 alone. */
	for (int i = 0; i < 150 && !st.data.t2_only; i++) {
		onrp_sim_run_for(&w, MS(100));
		zassert_ok(onrp_mac_status_get(&pt, &st));
	}
	zassert_true(st.data.t2_only, "no first correction");

	uint32_t beacons = onrp_mac_stats(&pt)->beacons;
	uint64_t t0 = onrp_sim_now(&w);

	/* One step per occurrence (battery: 2.5 s): every new measurement. */
	for (uint32_t i = 0; i < 3600U * 2U / 5U; i++) {
		onrp_sim_run_for(&w, MS(2500));
		zassert_ok(onrp_mac_child_get(&ft, 0, &c), "child gone at step %u", i);
		if (!c.t2_valid || onrp_mac_stats(&ft)->data.t2 == seen) {
			continue;
		}
		seen = onrp_mac_stats(&ft)->data.t2;
		samples++;
		if (onrp_sim_now(&w) - t0 < MS(60000)) {
			first_min = MAX(first_min, abs(c.t2_corr));
		} else {
			after = MAX(after, abs(c.t2_corr));
		}
	}
	zassert_ok(onrp_mac_status_get(&pt, &st));
	zassert_equal(onrp_sim_overflows(&w), 0);
	/* Beacons ignored: none received in the hour, the grid by T2 only. */
	zassert_equal(onrp_mac_stats(&pt)->beacons, beacons, "beacons heard: %u",
		      onrp_mac_stats(&pt)->beacons - beacons);
	zassert_true(st.data.t2_only);
	zassert_equal(pt_log.lost, 0);
	zassert_equal(pt_log.assoc[ONRP_MAC_ASSOC_LOST], 0);
	zassert_equal(onrp_mac_stats(&pt)->data.miss, 0, "every uplink answered");
	zassert_equal(onrp_mac_stats(&ft)->data.win_err + onrp_mac_stats(&pt)->data.win_err, 0);
	zassert_true(samples >= 350, "%u corrections", samples);
	TC_PRINT("T2 alone, 1 h, FT +20 ppm / PT -20 ppm: %u corrections, |grid error| <= %d ticks "
		 "(%d ns) in the first minute, <= %d ticks (%d ns) after; PT max %d; drift %d ppb\n",
		 samples, first_min, first_min * 1000 / 69, after, after * 1000 / 69,
		 st.data.t2_max, st.drift_ppb);
	/* Well inside the guard (t2.guard_us 50 µs = 3456 ticks; 1844 ticks
	 * fit in front of a window after the radio's gap). */
	zassert_true(after <= 4, "grid error %d ticks", after);
	zassert_true(first_min <= 100, "first minute %d ticks", first_min);
	/* -20 ppm against +20 ppm: the FT's frames last 40 ppm less of ours. */
	zassert_within(st.drift_ppb, -39999, 50, "drift %d", st.drift_ppb);
}

ZTEST(mac_t2, test_no_correction_falls_back_to_beacons)
{
	struct onrp_mac_cfg cfg = cfg_on_carrier();
	struct onrp_mac_status st;

	/* An outage of 20 s: with the time since the last correction longer
	 * than t2.fallback_after (2) UL periods, shorter than the FT's
	 * keepalive.forget_after (3); with loss.max_missed 50 no loss either.
	 * The PT follows the beacons again, and T2 alone once answers with
	 * corrections come. */
	cfg.loss.max_missed = 50;
	cfg.t2.fallback_after = 2;
	int b = world(52, &cfg, 5, -5);

	until_link(&w, &pt, 8000);
	onrp_sim_run_for(&w, MS(25000));
	zassert_ok(onrp_mac_status_get(&pt, &st));
	zassert_true(st.data.t2_only, "corrections come");

	uint32_t beacons = onrp_mac_stats(&pt)->beacons;

	onrp_sim_link_loss_set(&w, 0, b, ONRP_SIM_LOSS_BLOCKED);
	onrp_sim_run_for(&w, MS(20000));
	zassert_ok(onrp_mac_status_get(&pt, &st));
	zassert_false(st.data.t2_only, "fallback during the outage");
	zassert_true(st.data.missed > 0);
	onrp_sim_link_loss_set(&w, 0, b, 2 * 70);
	onrp_sim_run_for(&w, MS(6000));
	zassert_true(onrp_mac_stats(&pt)->beacons > beacons, "follows the beacons again");
	onrp_sim_run_for(&w, MS(40000));
	zassert_ok(onrp_mac_status_get(&pt, &st));
	zassert_true(st.data.t2_only, "T2 alone again");
	zassert_equal(st.data.missed, 0);
	zassert_equal(pt_log.assoc[ONRP_MAC_ASSOC_LOST], 0);
	zassert_equal(pt_log.lost, 0);
}

ZTEST_SUITE(mac_t2, NULL, NULL, NULL, NULL, NULL);
