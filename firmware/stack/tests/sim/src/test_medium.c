// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * sim backend against the medium: LBT (TS 103 636-4 5.3.1) sees a
 * transmission in progress, RSSI-1 per subslot (5.1.2) shows it, and a
 * cancelled operation still ends in one OP_DONE.
 */

#include <string.h>

#include <zephyr/ztest.h>

#include "scenario.h"

static struct onrp_sim w;
static struct rec ra, rb, rc;
static uint8_t payload[100];

/* 100 bytes at MCS0: 8 subslots on air. */
static int send(struct onrp_phy *phy, uint64_t t, uint32_t handle, uint32_t lbt)
{
	const struct onrp_phy_tx tx = {
		.start_time = t,
		.handle = handle,
		.receiver_id = ONRP_PHY_SHORT_ID_BROADCAST,
		.mcs = 0,
		.tx_power = onrp_phy_tx_power_code(10),
		.lbt_period = lbt,
		.lbt_threshold_dbm = -80,
		.data = payload,
		.len = sizeof(payload),
	};

	return onrp_phy_tx(phy, &tx);
}

ZTEST(sim_medium, test_lbt)
{
	world_init(&w, 1, 0);
	struct onrp_phy *a = raw_radio(&w, node_at(&w, 0, 0), &ra);
	struct onrp_phy *b = raw_radio(&w, node_at(&w, 10, 0), &rb);
	int nc = node_at(&w, 20, 0);
	struct onrp_phy *c = raw_radio(&w, nc, &rc);

	zassert_equal(onrp_phy_subslots_for(0, sizeof(payload)), 8);
	/* C cannot hear A at all. */
	onrp_sim_link_loss_set(&w, 0, nc, ONRP_SIM_LOSS_BLOCKED);

	zassert_ok(send(a, MS(5), 1, 0));
	/* During A's packet: B (-58 dBm from A) finds the channel busy, C
	 * finds it free. */
	zassert_ok(send(b, MS(5) + 4 * ONRP_PHY_SUBSLOT_TICKS, 2, ONRP_PHY_LBT_PERIOD_MIN));
	zassert_ok(send(c, MS(5) + 4 * ONRP_PHY_SUBSLOT_TICKS, 3, ONRP_PHY_LBT_PERIOD_MIN));
	/* After A's packet: free for B too. */
	zassert_ok(send(b, MS(15), 4, ONRP_PHY_LBT_PERIOD_MIN));
	onrp_sim_run_for(&w, MS(30));

	zassert_equal(rec_done(&ra, 1)->result, ONRP_PHY_OK);
	zassert_equal(rec_done(&rb, 2)->result, ONRP_PHY_ERR_LBT_BUSY);
	zassert_equal(rec_done(&rb, 2)->time, MS(5) + 4 * ONRP_PHY_SUBSLOT_TICKS);
	zassert_equal(rec_done(&rc, 3)->result, ONRP_PHY_OK);
	zassert_equal(rec_done(&rb, 4)->result, ONRP_PHY_OK);
	/* LBT is not allowed without it in the profile. */
	zassert_ok(onrp_phy_profile_set(b, ONRP_PHY_PROFILE_STANDBY_NO_LBT));
	zassert_equal(send(b, MS(50), 5, ONRP_PHY_LBT_PERIOD_MIN), -ENOTSUP);
}

ZTEST(sim_medium, test_rssi)
{
	world_init(&w, 1, 0);
	struct onrp_phy *a = raw_radio(&w, node_at(&w, 0, 0), &ra);
	struct onrp_phy *r = raw_radio(&w, node_at(&w, 10, 0), &rb);
	const uint64_t t0 = MS(4);
	const struct onrp_phy_rssi m = {
		.start_time = t0,
		.handle = 7,
		.subslots = ONRP_PHY_SUBSLOTS_PER_FRAME,
		.interval = ONRP_PHY_RSSI_FRAME,
	};

	/* A's 8-subslot packet starts 6 subslots into the measurement. */
	zassert_ok(onrp_phy_rssi(r, &m));
	zassert_ok(send(a, t0 + 6 * ONRP_PHY_SUBSLOT_TICKS, 1, 0));
	onrp_sim_run_for(&w, MS(30));

	zassert_equal(rec_count(&rb, ONRP_PHY_EVT_RSSI), 1);

	const struct onrp_phy_evt *e = rec_nth(&rb, ONRP_PHY_EVT_RSSI, 0);
	int8_t sig = (int8_t)(onrp_sim_rx_power_q1(&w, 0, 1, 10) / 2);

	zassert_equal(e->rssi.start_time, t0);
	zassert_equal(e->rssi.n, ONRP_PHY_SUBSLOTS_PER_FRAME);
	for (int i = 0; i < e->rssi.n; i++) {
		int8_t want = (i >= 6 && i < 14) ? sig : -105;

		zassert_within(e->rssi.subslot[i], want, 1, "subslot %d: %d", i,
			       e->rssi.subslot[i]);
	}
	zassert_equal(rec_done(&rb, 7)->result, ONRP_PHY_OK);
}

ZTEST(sim_medium, test_cancel)
{
	world_init(&w, 1, 0);
	struct onrp_phy *a = raw_radio(&w, node_at(&w, 0, 0), &ra);
	const struct onrp_phy_rx rx = {
		.start_time = MS(1),
		.handle = 9,
		.duration = (uint32_t)MS(100),
	};

	zassert_ok(onrp_phy_rx(a, &rx));
	zassert_ok(send(a, MS(200), 8, 0));
	onrp_sim_run_for(&w, MS(10));
	zassert_ok(onrp_phy_cancel(a, ONRP_PHY_HANDLE_ALL));
	onrp_sim_run_for(&w, MS(300));

	zassert_equal(rec_count(&ra, ONRP_PHY_EVT_OP_DONE), 2);
	zassert_equal(rec_done(&ra, 9)->result, ONRP_PHY_ERR_CANCELED);
	zassert_equal(rec_done(&ra, 8)->result, ONRP_PHY_ERR_CANCELED);
	zassert_equal(rec_done(&ra, 9)->time, MS(10));
}

ZTEST_SUITE(sim_medium, NULL, NULL, NULL, NULL, NULL);
