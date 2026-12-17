// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * Channel model, overlaps: two transmitters at the same time and power
 * collide at a receiver between them; a much stronger one is captured;
 * an overlap after the header breaks the payload only; half duplex.
 */

#include <string.h>

#include <zephyr/ztest.h>

#include "scenario.h"

static struct onrp_sim w;
static struct rec ra, rb, rr;
static uint8_t payload[20];

/* A broadcast (type 2, format 001) of 20 bytes at MCS1, 10 dBm. */
static int send_at(struct onrp_phy *phy, uint64_t t, uint32_t handle)
{
	const struct onrp_phy_tx tx = {
		.start_time = t,
		.handle = handle,
		.receiver_id = ONRP_PHY_SHORT_ID_BROADCAST,
		.mcs = 1,
		.tx_power = onrp_phy_tx_power_code(10),
		.data = payload,
		.len = sizeof(payload),
	};

	return onrp_phy_tx(phy, &tx);
}

static int listen(struct onrp_phy *phy, uint64_t t, uint32_t dur, uint32_t handle)
{
	const struct onrp_phy_rx rx = {
		.start_time = t,
		.handle = handle,
		.duration = dur,
		.mode = ONRP_PHY_RX_CONTINUOUS,
	};

	return onrp_phy_rx(phy, &rx);
}

/* A, B on either side of R; B at distance b_m. */
static void setup(int32_t b_m, struct onrp_phy **a, struct onrp_phy **b, struct onrp_phy **r)
{
	memset(payload, 0x5A, sizeof(payload));
	world_init(&w, 1, 0);
	*r = raw_radio(&w, node_at(&w, 0, 0), &rr);
	*a = raw_radio(&w, node_at(&w, -10, 0), &ra);
	*b = raw_radio(&w, node_at(&w, b_m, 0), &rb);
	zassert_ok(listen(*r, MS(1), (uint32_t)MS(20), 1));
}

ZTEST(sim_collision, test_simultaneous_collide)
{
	struct onrp_phy *a, *b, *r;

	setup(10, &a, &b, &r);
	zassert_ok(send_at(a, MS(5), 10));
	zassert_ok(send_at(b, MS(5), 20));
	onrp_sim_run_for(&w, MS(30));

	/* Both went out; R locked onto one and lost its header. */
	zassert_equal(rec_done(&ra, 10)->result, ONRP_PHY_OK);
	zassert_equal(rec_done(&rb, 20)->result, ONRP_PHY_OK);
	zassert_equal(rec_count(&rr, ONRP_PHY_EVT_RX), 0);
	zassert_equal(rec_count(&rr, ONRP_PHY_EVT_RX_ERR), 1);
	zassert_equal(rec_nth(&rr, ONRP_PHY_EVT_RX_ERR, 0)->rx_err, ONRP_PHY_RX_ERR_HEADER);
	zassert_equal(rec_nth(&rr, ONRP_PHY_EVT_RX_ERR, 0)->rx.stf_time, MS(5));
	zassert_equal(rec_done(&rr, 1)->result, ONRP_PHY_OK);
}

ZTEST(sim_collision, test_capture)
{
	struct onrp_phy *a, *b, *r;

	/* B 300 m away: ~44 dB below A, far above the 6 dB capture margin. */
	setup(300, &a, &b, &r);
	zassert_ok(send_at(a, MS(5), 10));
	zassert_ok(send_at(b, MS(5), 20));
	onrp_sim_run_for(&w, MS(30));

	zassert_equal(rec_count(&rr, ONRP_PHY_EVT_RX), 1);
	zassert_equal(rec_count(&rr, ONRP_PHY_EVT_RX_ERR), 0);

	const struct onrp_phy_evt *e = rec_nth(&rr, ONRP_PHY_EVT_RX, 0);

	zassert_equal(e->rx.plcf.transmitter_id, onrp_phy_short_id(a));
	zassert_mem_equal(e->rx.data, payload, sizeof(payload));
	/* SNR against the interferer, not the noise floor. */
	zassert_equal(e->rx.snr, 2 * (e->rx.rssi_2 - onrp_sim_rx_power_q1(&w, 2, 0, 10)));
}

ZTEST(sim_collision, test_overlap_after_header)
{
	struct onrp_phy *a, *b, *r;

	/* B starts one subslot into A's two-subslot packet: A's header is
	 * clean, its payload is not. */
	setup(10, &a, &b, &r);
	zassert_ok(send_at(a, MS(5), 10));
	zassert_ok(send_at(b, MS(5) + ONRP_PHY_SUBSLOT_TICKS, 20));
	onrp_sim_run_for(&w, MS(30));

	zassert_equal(rec_count(&rr, ONRP_PHY_EVT_RX), 0);
	zassert_equal(rec_count(&rr, ONRP_PHY_EVT_RX_ERR), 1);

	const struct onrp_phy_evt *e = rec_nth(&rr, ONRP_PHY_EVT_RX_ERR, 0);

	zassert_equal(e->rx_err, ONRP_PHY_RX_ERR_PAYLOAD);
	zassert_equal(e->rx.plcf.transmitter_id, onrp_phy_short_id(a));
}

ZTEST(sim_collision, test_half_duplex)
{
	struct onrp_phy *a, *b, *r;

	/* R is listening from 1 to 21 ms: its own TX inside the window is
	 * refused (one radio), and what A sends meanwhile still arrives. */
	setup(10, &a, &b, &r);
	zassert_ok(send_at(r, MS(5), 30));
	zassert_ok(send_at(a, MS(6), 10));
	onrp_sim_run_for(&w, MS(30));

	zassert_equal(rec_done(&rr, 30)->result, ONRP_PHY_ERR_CONFLICT);
	zassert_equal(rec_count(&rr, ONRP_PHY_EVT_RX), 1);
	zassert_equal(rec_count(&ra, ONRP_PHY_EVT_RX), 0); /* A never listened */
}

ZTEST(sim_collision, test_late_and_immediate)
{
	struct onrp_phy *a, *b, *r;

	setup(10, &a, &b, &r);
	onrp_sim_run_for(&w, MS(2));
	/* Closer than the radio's lead: accepted, then LATE. */
	zassert_ok(send_at(a, onrp_sim_now(&w) + 10, 10));
	/* start_time 0 = as soon as possible (IMMEDIATE profile). */
	zassert_ok(send_at(b, 0, 20));
	onrp_sim_run_for(&w, MS(10));

	zassert_equal(rec_done(&ra, 10)->result, ONRP_PHY_ERR_LATE);
	zassert_equal(rec_done(&rb, 20)->result, ONRP_PHY_OK);
	zassert_equal(rec_count(&rr, ONRP_PHY_EVT_RX), 1);
}

ZTEST_SUITE(sim_collision, NULL, NULL, NULL, NULL, NULL);
