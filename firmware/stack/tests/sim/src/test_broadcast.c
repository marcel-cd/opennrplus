// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core on simulated radios: an FT's test broadcast (PLCF type 1,
 * Beacon header, cl. 5.2.3 / 6.3.3.2) reaches two PTs at different
 * distances with the RSSI the channel model predicts, on the FT's frame
 * grid at the Cluster Beacon period.
 */

#include <zephyr/ztest.h>

#include "scenario.h"

#define FT_ID  0x00000101U
#define PT1_ID 0x00000201U
#define PT2_ID 0x00000202U

static struct onrp_sim w;
static struct onrp_mac ft, pt1, pt2;
static struct ind_log ft_log, pt1_log, pt2_log;

/* RSSI-2 of the test broadcast at a PT, from the model (10 dBm, C2). */
static int16_t expected_rssi(int tx, int rx)
{
	return onrp_sim_rx_power_q1(&w, tx, rx, 10);
}

ZTEST(sim_broadcast, test_ft_two_pts)
{
	struct onrp_mac_cfg cfg;

	world_init(&w, 1, 0);
	int n_ft = node_at(&w, 0, 0);
	int n_pt1 = node_at(&w, 10, 0);
	int n_pt2 = node_at(&w, 0, 50);

	onrp_mac_cfg_defaults(&cfg);
	mac_node(&w, n_pt1, &pt1, ONRP_MAC_ROLE_PT, PT1_ID, &cfg, &pt1_log);
	mac_node(&w, n_pt2, &pt2, ONRP_MAC_ROLE_PT, PT2_ID, &cfg, &pt2_log);
	mac_node(&w, n_ft, &ft, ONRP_MAC_ROLE_FT, FT_ID, &cfg, &ft_log);

	/* Cluster Beacon period 2000 ms (default): broadcasts at frames 0,
	 * 200, 400, 600 within 7 s. */
	onrp_sim_run_for(&w, MS(7000));

	zassert_equal(onrp_sim_overflows(&w), 0);
	zassert_equal(ft_log.tx_done, 4, "FT sent %d", ft_log.tx_done);
	zassert_equal(ft_log.tx_ok, 4);
	zassert_equal(pt1_log.rx, 4, "PT1 got %d", pt1_log.rx);
	zassert_equal(pt2_log.rx, 4, "PT2 got %d", pt2_log.rx);

	uint16_t ft_short = onrp_phy_short_id(onrp_sim_phy(&w, n_ft));

	for (int i = 0; i < 4; i++) {
		const struct onrp_mac_rx_pdu *a = &pt1_log.rx_pdu[i];
		const struct onrp_mac_rx_pdu *b = &pt2_log.rx_pdu[i];

		/* What went on air (cl. 4.2.3.1, 6.3.3.2). */
		zassert_equal(a->plcf_type, ONRP_PHY_PLCF_TYPE_1);
		zassert_equal(a->tx_short_id, ft_short);
		zassert_equal(a->hdr.type, ONRP_MAC_HDR_BEACON);
		zassert_equal(a->hdr.tx_addr, FT_ID);
		zassert_equal(a->hdr.nid_msb24, TEST_NETWORK_ID >> 8);
		zassert_true(a->test);
		zassert_equal(a->test_seq, (uint32_t)i + 1);
		zassert_equal(a->test_frame, (uint32_t)i * 200U);
		zassert_equal(b->test_seq, a->test_seq);
		/* Same packet at both: same STF (no propagation delay). */
		zassert_equal(b->stf_time, a->stf_time);
		if (i > 0) {
			zassert_equal(a->stf_time - pt1_log.rx_pdu[i - 1].stf_time,
				      200ULL * ONRP_PHY_FRAME_TICKS, "not on the frame grid");
		}
		/* RSSI-2 as the channel model says, and plausible: 10 m
		 * ~ -58 dBm, 50 m ~ -79 dBm (38 dB at 1 m, exponent 3). */
		zassert_equal(a->rssi_2, expected_rssi(n_ft, n_pt1));
		zassert_equal(b->rssi_2, expected_rssi(n_ft, n_pt2));
		zassert_within(a->rssi_2, 2 * -58, 2 * 2, "PT1 RSSI %d", a->rssi_2);
		zassert_within(b->rssi_2, 2 * -79, 2 * 2, "PT2 RSSI %d", b->rssi_2);
		/* SNR against the -105 dBm noise floor, 0.25 dB steps. */
		zassert_equal(a->snr, 2 * (a->rssi_2 + 210));
	}
	zassert_equal(onrp_mac_stats(&pt1)->rx_err, 0);
	zassert_equal(onrp_mac_stats(&pt2)->rx_bad, 0);
}

ZTEST(sim_broadcast, test_short_ids_random)
{
	world_init(&w, 3, 0);
	int n_ft = node_at(&w, 0, 0);
	int n_pt = node_at(&w, 5, 0);
	uint16_t before = onrp_phy_short_id(onrp_sim_phy(&w, n_ft));

	mac_node(&w, n_pt, &pt1, ONRP_MAC_ROLE_PT, PT1_ID, NULL, &pt1_log);
	mac_node(&w, n_ft, &ft, ONRP_MAC_ROLE_FT, FT_ID, NULL, &ft_log);

	/* TS 103 636-4 4.2.3.3: the MAC picks a random Short RD ID. */
	uint16_t a = onrp_phy_short_id(onrp_sim_phy(&w, n_ft));
	uint16_t b = onrp_phy_short_id(onrp_sim_phy(&w, n_pt));

	zassert_not_equal(a, before);
	zassert_not_equal(a, b);
	zassert_true(a != 0 && a != ONRP_PHY_SHORT_ID_BROADCAST);
	zassert_true(b != 0 && b != ONRP_PHY_SHORT_ID_BROADCAST);
}

ZTEST_SUITE(sim_broadcast, NULL, NULL, NULL, NULL, NULL);
