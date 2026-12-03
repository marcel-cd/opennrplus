// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * One radio, two users (<onrp/phy/mux.h>, plan 4.5): each user keeps its
 * own handles and gets its own events back; an operation that overlaps one
 * of the other user is refused and counted, whichever comes first (rule
 * T3: no arbitration); one Short RD ID, the first user's; a cancel of all
 * touches only the caller's operations.
 */

#include <zephyr/ztest.h>

#include <onrp/phy/mux.h>

#include "scenario.h"

static struct onrp_sim w;
static struct onrp_phy_mux mux;
static struct rec r0, r1;
static struct onrp_phy *u0, *u1;

static void setup(void)
{
	world_init(&w, 9, 0);
	(void)node_at(&w, 0, 0);
	onrp_phy_mux_init(&mux, onrp_sim_phy(&w, 0));
	u0 = raw_phy(onrp_phy_mux_user(&mux, 0), &r0);
	u1 = raw_phy(onrp_phy_mux_user(&mux, 1), &r1);
}

static struct onrp_phy_rx rx_at(uint64_t start, uint32_t handle)
{
	return (struct onrp_phy_rx){
		.start_time = start,
		.handle = handle,
		.duration = (uint32_t)MS(1),
		.mode = ONRP_PHY_RX_CONTINUOUS,
	};
}

ZTEST(phy_mux, test_handles_and_events)
{
	setup();

	uint64_t t = onrp_sim_now(&w) + MS(10);
	struct onrp_phy_rx a = rx_at(t, 7);
	struct onrp_phy_rx b = rx_at(t + MS(5), 7); /* the same handle, the other user */

	zassert_ok(onrp_phy_rx(u0, &a));
	zassert_ok(onrp_phy_rx(u1, &b));
	onrp_sim_run_for(&w, MS(20));
	zassert_not_null(rec_done(&r0, 7), "user 0 got its OP_DONE");
	zassert_not_null(rec_done(&r1, 7), "user 1 got its OP_DONE");
	zassert_equal(rec_count(&r0, ONRP_PHY_EVT_OP_DONE), 1);
	zassert_equal(rec_count(&r1, ONRP_PHY_EVT_OP_DONE), 1);
	zassert_equal(rec_done(&r0, 7)->result, ONRP_PHY_OK);
	zassert_equal(mux.stats.overlaps + mux.stats.stray + mux.stats.full, 0);
}

ZTEST(phy_mux, test_overlap_refused_both_ways)
{
	setup();

	uint64_t t = onrp_sim_now(&w) + MS(10);
	struct onrp_phy_rx a = rx_at(t, 1);
	struct onrp_phy_rx b = rx_at(t + ONRP_PHY_US_TO_TICKS(500), 2);
	struct onrp_phy_rx c = rx_at(t + MS(20), 3);
	struct onrp_phy_rx d = rx_at(t + ONRP_PHY_US_TO_TICKS(20500), 4);

	/* The FT's operation in the PT's time, and the PT's in the FT's. */
	zassert_ok(onrp_phy_rx(u0, &a));
	zassert_equal(onrp_phy_rx(u1, &b), -EBUSY);
	zassert_ok(onrp_phy_rx(u1, &c));
	zassert_equal(onrp_phy_rx(u0, &d), -EBUSY);
	zassert_equal(mux.stats.overlaps, 2);
	onrp_sim_run_for(&w, MS(40));
	/* Neither was cancelled for the other. */
	zassert_equal(rec_done(&r0, 1)->result, ONRP_PHY_OK);
	zassert_equal(rec_done(&r1, 3)->result, ONRP_PHY_OK);
	zassert_is_null(rec_done(&r1, 2));
	zassert_is_null(rec_done(&r0, 4));
}

ZTEST(phy_mux, test_one_short_id_cancel_own)
{
	setup();

	zassert_ok(onrp_phy_short_id_set(u0, 0x1234));
	zassert_ok(onrp_phy_short_id_set(u1, 0x5678)); /* ignored */
	zassert_equal(onrp_phy_short_id(u1), 0x1234);
	zassert_equal(onrp_phy_short_id(onrp_sim_phy(&w, 0)), 0x1234);

	uint64_t t = onrp_sim_now(&w) + MS(10);
	struct onrp_phy_rx a = rx_at(t, 1);
	struct onrp_phy_rx b = rx_at(t + MS(5), 1);

	zassert_ok(onrp_phy_rx(u0, &a));
	zassert_ok(onrp_phy_rx(u1, &b));
	zassert_ok(onrp_phy_cancel(u0, ONRP_PHY_HANDLE_ALL));
	onrp_sim_run_for(&w, MS(20));
	zassert_equal(rec_done(&r0, 1)->result, ONRP_PHY_ERR_CANCELED);
	zassert_equal(rec_done(&r1, 1)->result, ONRP_PHY_OK, "the other user's goes on");
}

ZTEST_SUITE(phy_mux, NULL, NULL, NULL, NULL, NULL);
