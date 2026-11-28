// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * Simulator additions of 4.2d: node clocks (offset and drift), carriers
 * that do not interfere with each other, background interferers per
 * carrier (RSSI-1, LBT, receptions).
 */

#include <errno.h>

#include <zephyr/ztest.h>

#include "scenario.h"

#define US(us) ONRP_PHY_US_TO_TICKS(us)

static struct onrp_sim w;
static struct rec ra, rb, rc, rd;
static uint8_t payload[20];

static int send(struct onrp_phy *phy, uint64_t t, uint32_t handle, uint16_t carrier,
		uint32_t lbt)
{
	const struct onrp_phy_tx tx = {
		.start_time = t,
		.handle = handle,
		.carrier = carrier,
		.receiver_id = ONRP_PHY_SHORT_ID_BROADCAST,
		.mcs = 1,
		.tx_power = onrp_phy_tx_power_code(10),
		.lbt_period = lbt,
		.lbt_threshold_dbm = -85,
		.data = payload,
		.len = sizeof(payload),
	};

	return onrp_phy_tx(phy, &tx);
}

static int listen(struct onrp_phy *phy, uint64_t t, uint32_t d, uint32_t handle, uint16_t carrier)
{
	const struct onrp_phy_rx rx = {
		.start_time = t, .handle = handle, .duration = d, .carrier = carrier,
		.mode = ONRP_PHY_RX_CONTINUOUS,
	};

	return onrp_phy_rx(phy, &rx);
}

ZTEST(sim_clock, test_mapping)
{
	world_init(&w, 1, 0);
	int a = node_at(&w, 0, 0);
	int b = node_at(&w, 1, 0);
	const uint64_t s1 = MS(1000);

	zassert_equal(onrp_sim_node_clock_set(&w, a, 0, ONRP_SIM_PPM(2000)), -EINVAL);
	zassert_ok(onrp_sim_node_clock_set(&w, a, 1000, ONRP_SIM_PPM(20)));
	zassert_ok(onrp_sim_node_clock_set(&w, b, 0, ONRP_SIM_PPM(-20)));
	/* local = offset + world × (1 + ppb / 1e9): 20 ppm of 1 s = 1382.4. */
	zassert_equal(onrp_sim_local_time(&w, a, 0), 1000);
	zassert_equal(onrp_sim_local_time(&w, a, s1), 1000 + s1 + 1382);
	zassert_equal(onrp_sim_local_time(&w, b, s1), s1 - 1383, "rounded towards -inf");

	uint64_t prev_a = 0, prev_b = 0;

	for (uint64_t g = 0; g < 3 * s1; g += s1 / 7 + 13) {
		uint64_t la = onrp_sim_local_time(&w, a, g);
		uint64_t lb = onrp_sim_local_time(&w, b, g);

		zassert_true(la >= prev_a && lb >= prev_b, "not monotonic");
		/* Back: the earliest world time at which the clock reads it. */
		zassert_true(onrp_sim_global_time(&w, a, la) <= g);
		zassert_true(onrp_sim_global_time(&w, b, lb) <= g);
		zassert_equal(onrp_sim_local_time(&w, a, onrp_sim_global_time(&w, a, la)), la);
		zassert_equal(onrp_sim_local_time(&w, b, onrp_sim_global_time(&w, b, lb)), lb);
		prev_a = la;
		prev_b = lb;
	}
	/* The radio reads its own clock. */
	struct onrp_phy *pa = raw_radio(&w, a, &ra);
	uint64_t t = 0;

	onrp_sim_run_until(&w, s1);
	zassert_ok(onrp_phy_time_get(pa, &t));
	zassert_equal(t, onrp_sim_local_time(&w, a, s1));
}

ZTEST(sim_clock, test_drifting_sender)
{
	world_init(&w, 1, 0);
	int a = node_at(&w, 0, 0);
	int b = node_at(&w, 10, 0);

	/* A: 3 ms ahead, 20 ppm fast; B: the world's clock. */
	zassert_ok(onrp_sim_node_clock_set(&w, a, MS(3), ONRP_SIM_PPM(20)));
	struct onrp_phy *pa = raw_radio(&w, a, &ra);
	struct onrp_phy *pb = raw_radio(&w, b, &rb);
	const uint64_t at = MS(1000); /* A's clock */

	zassert_ok(listen(pb, MS(900), MS(200), 1, TEST_CARRIER));
	zassert_ok(send(pa, at, 2, 0, 0));
	onrp_sim_run_for(&w, MS(1200));

	const struct onrp_phy_evt *rx = rec_nth(&rb, ONRP_PHY_EVT_RX, 0);
	uint64_t world = onrp_sim_global_time(&w, a, at);

	zassert_not_null(rx);
	/* B sees the STF at the world time A's clock reads 1.000 s: 3 ms
	 * earlier, minus 20 ppm of it. */
	zassert_equal(rx->rx.stf_time, world);
	zassert_within(world, MS(997) - US(20), US(1));
	/* A's OP_DONE is in A's clock: when its 2-subslot packet ended. */
	zassert_within(rec_done(&ra, 2)->time, at + 2U * ONRP_PHY_SUBSLOT_TICKS, 1);
}

ZTEST(sim_clock, test_carriers_do_not_interfere)
{
	world_init(&w, 1, 0);
	struct onrp_phy *pa = raw_radio(&w, node_at(&w, 0, 0), &ra);
	struct onrp_phy *pb = raw_radio(&w, node_at(&w, 0, 1), &rb);
	struct onrp_phy *pc = raw_radio(&w, node_at(&w, 10, 0), &rc);
	struct onrp_phy *pd = raw_radio(&w, node_at(&w, 10, 1), &rd);

	/* Same time, carriers 1657 and 1659: both get through. */
	zassert_ok(listen(pc, MS(5), MS(10), 1, TEST_CHANNEL(0)));
	zassert_ok(listen(pd, MS(5), MS(10), 1, TEST_CHANNEL(1)));
	zassert_ok(send(pa, MS(10), 2, TEST_CHANNEL(0), 0));
	zassert_ok(send(pb, MS(10), 2, TEST_CHANNEL(1), 0));
	/* Same time, same carrier: they collide. */
	zassert_ok(listen(pc, MS(25), MS(10), 3, TEST_CHANNEL(2)));
	zassert_ok(send(pa, MS(30), 4, TEST_CHANNEL(2), 0));
	zassert_ok(send(pb, MS(30), 4, TEST_CHANNEL(2), 0));
	onrp_sim_run_for(&w, MS(50));

	zassert_equal(rec_count(&rc, ONRP_PHY_EVT_RX), 1);
	zassert_equal(rec_count(&rd, ONRP_PHY_EVT_RX), 1);
	zassert_equal(rec_count(&rc, ONRP_PHY_EVT_RX_ERR), 1, "collision on one carrier");
}

ZTEST(sim_clock, test_interferers)
{
	world_init(&w, 1, 0);
	struct onrp_phy *pa = raw_radio(&w, node_at(&w, 0, 0), &ra);
	struct onrp_phy *pb = raw_radio(&w, node_at(&w, 10, 0), &rb);
	/* Continuous at -60 dBm on channel 2; on channel 3 the first 4
	 * subslots of every frame at -70 dBm. */
	const struct onrp_sim_interferer burst = {
		.carrier = TEST_CHANNEL(3), .power_q1 = 2 * -70,
		.period = ONRP_PHY_FRAME_TICKS, .on = 4U * ONRP_PHY_SUBSLOT_TICKS,
	};

	interferer(&w, TEST_CHANNEL(2), -60);
	zassert_true(onrp_sim_interferer_add(&w, &burst) >= 0);

	const struct onrp_phy_rssi r2 = {.start_time = MS(10), .handle = 1,
					 .carrier = TEST_CHANNEL(2), .subslots = 48};
	const struct onrp_phy_rssi r3 = {.start_time = MS(30), .handle = 2,
					 .carrier = TEST_CHANNEL(3), .subslots = 48};
	const struct onrp_phy_rssi r4 = {.start_time = MS(50), .handle = 3,
					 .carrier = TEST_CHANNEL(4), .subslots = 48};

	zassert_ok(onrp_phy_rssi(pa, &r2));
	zassert_ok(onrp_phy_rssi(pa, &r3));
	zassert_ok(onrp_phy_rssi(pa, &r4));
	/* LBT on the loaded channel is busy, on the quiet one free; a
	 * packet under a -60 dBm interferer (-58 dBm wanted) is lost. */
	zassert_ok(send(pb, MS(80), 4, TEST_CHANNEL(2), ONRP_PHY_LBT_PERIOD_MIN));
	zassert_ok(send(pb, MS(90), 5, TEST_CHANNEL(4), ONRP_PHY_LBT_PERIOD_MIN));
	zassert_ok(listen(pa, MS(95), MS(10), 6, TEST_CHANNEL(2)));
	zassert_ok(send(pb, MS(100), 7, TEST_CHANNEL(2), 0));
	onrp_sim_run_for(&w, MS(120));

	const struct onrp_phy_evt *e2 = rec_nth(&ra, ONRP_PHY_EVT_RSSI, 0);
	const struct onrp_phy_evt *e3 = rec_nth(&ra, ONRP_PHY_EVT_RSSI, 1);
	const struct onrp_phy_evt *e4 = rec_nth(&ra, ONRP_PHY_EVT_RSSI, 2);

	zassert_not_null(e4);
	zassert_equal(e2->rssi.n, 48);
	for (int i = 0; i < 48; i++) {
		zassert_equal(e2->rssi.subslot[i], -60);
		zassert_equal(e3->rssi.subslot[i], i < 4 ? -70 : -105, "subslot %d", i);
		zassert_equal(e4->rssi.subslot[i], -105);
	}
	zassert_equal(rec_done(&rb, 4)->result, ONRP_PHY_ERR_LBT_BUSY);
	zassert_equal(rec_done(&rb, 5)->result, ONRP_PHY_OK);
	zassert_equal(rec_count(&ra, ONRP_PHY_EVT_RX), 0);
	zassert_equal(rec_count(&ra, ONRP_PHY_EVT_RX_ERR), 1);
}

ZTEST_SUITE(sim_clock, NULL, NULL, NULL, NULL, NULL);
