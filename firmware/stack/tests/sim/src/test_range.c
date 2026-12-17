// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * Channel model, range: a PT out of range (or behind a blocked link)
 * receives nothing — no packet, no CRC error — while one in range gets
 * every Cluster Beacon.
 */

#include <zephyr/ztest.h>

#include "scenario.h"

static struct onrp_sim w;
static struct onrp_mac ft, near, far, blocked;
static struct ind_log ft_log, near_log, far_log, blocked_log;

ZTEST(sim_range, test_out_of_range_hears_nothing)
{
	struct onrp_mac_cfg cfg = cfg_on_carrier();

	cfg.beacon.cluster_period_ms = 100; /* 10 frames, more beacons */

	world_init(&w, 1, 0);
	int n_ft = node_at(&w, 0, 0);
	int n_near = node_at(&w, 20, 0);
	int n_far = node_at(&w, 5000, 0);  /* ~ -139 dBm: below the noise */
	int n_blk = node_at(&w, 0, 20);    /* close, but the link is blocked */

	onrp_sim_link_loss_set(&w, n_ft, n_blk, ONRP_SIM_LOSS_BLOCKED);
	zassert_true(onrp_sim_rx_power_q1(&w, n_ft, n_far, 10) < 2 * -105);

	mac_node(&w, n_near, &near, ONRP_MAC_ROLE_PT, 0x201, &cfg, &near_log);
	mac_node(&w, n_far, &far, ONRP_MAC_ROLE_PT, 0x202, &cfg, &far_log);
	mac_node(&w, n_blk, &blocked, ONRP_MAC_ROLE_PT, 0x203, &cfg, &blocked_log);
	mac_node(&w, n_ft, &ft, ONRP_MAC_ROLE_FT, 0x101, &cfg, &ft_log);

	onrp_sim_run_for(&w, MS(1000));

	zassert_true(ft_log.tx_ok >= 10, "FT sent %d", ft_log.tx_ok);
	/* Searching (12 frames), then every Cluster Beacon, none missed. */
	zassert_equal(near_log.locked, 1);
	zassert_true(near_log.beacons >= 9, "near got %d", near_log.beacons);
	zassert_equal(onrp_mac_stats(&near)->missed, 0);
	zassert_equal(onrp_mac_stats(&near)->rx_err, 0);
	zassert_equal(far_log.rx, 0);
	zassert_equal(onrp_mac_stats(&far)->rx_err, 0);
	zassert_equal(blocked_log.rx, 0);
	zassert_equal(onrp_mac_stats(&blocked)->rx_err, 0);
}

ZTEST(sim_range, test_path_loss_model)
{
	world_init(&w, 1, 0);
	int a = node_at(&w, 0, 0);
	int b = node_at(&w, 1, 0);
	int c = node_at(&w, 10, 0);
	int d = node_at(&w, 100, 0);
	int e = node_at(&w, 0, 0);

	/* 38 dB at 1 m, +30 dB per decade (exponent 3); closer than 1 m
	 * counts as 1 m. */
	zassert_equal(onrp_sim_link_loss(&w, a, b), 2 * 38);
	zassert_within(onrp_sim_link_loss(&w, a, c), 2 * 68, 1);
	zassert_within(onrp_sim_link_loss(&w, a, d), 2 * 98, 1);
	zassert_equal(onrp_sim_link_loss(&w, a, e), 2 * 38);
	zassert_equal(onrp_sim_link_loss(&w, c, a), onrp_sim_link_loss(&w, a, c));
	/* A set loss replaces the positions, both ways. */
	onrp_sim_link_loss_set(&w, a, d, 2 * 50);
	zassert_equal(onrp_sim_link_loss(&w, d, a), 2 * 50);
	zassert_equal(onrp_sim_rx_power_q1(&w, a, d, 10), 2 * (10 - 50));
}

ZTEST_SUITE(sim_range, NULL, NULL, NULL, NULL, NULL);
