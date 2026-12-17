// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * HARQ fast path in the sim backend (TS 103 636-4 5.5): the responder
 * runs at header time, the response starts at subslot n + D + 1 of the
 * receiver's grid (5.5.1) and carries format 1 feedback for the
 * sender's process — ACK if the payload passed, NACK if not.
 */

#include <string.h>

#include <zephyr/ztest.h>

#include "scenario.h"

#define S       ((uint64_t)ONRP_PHY_SUBSLOT_TICKS)
#define GRID    MS(10)         /* the FT's frame start: a subslot boundary */
#define DELAY   2U             /* D */
#define RESP_H  0xABCU

static struct onrp_sim w;
static struct rec rf, rp;
static uint8_t up[30], resp_pdu[10];

static struct {
	int calls;
	uint64_t at;
	struct onrp_phy_harq_req req;
} seen;

static bool responder(struct onrp_phy *phy, const struct onrp_phy_harq_req *req,
		      struct onrp_phy_tx *resp, void *user)
{
	ARG_UNUSED(phy);
	seen.calls++;
	seen.at = onrp_sim_now(user);
	seen.req = *req;
	resp->handle = RESP_H;
	resp->mcs = 1;
	resp->tx_power = onrp_phy_tx_power_code(10);
	resp->data = resp_pdu;
	resp->len = sizeof(resp_pdu);
	return true;
}

/* F answers, P sends a 2-subslot format 000 packet at t (mcs) and
 * listens for the answer as soon as its radio allows: the gap between
 * two operations (nRF9151: 26 956 ticks) leaves 1 844 ticks before
 * subslot n + D + 1 — D = 2 is just enough (doc/stack/mac.org). */
static void run(uint64_t t, uint8_t mcs, int16_t loss_q1)
{
	memset(&seen, 0, sizeof(seen));
	memset(up, 0x11, sizeof(up));
	memset(resp_pdu, 0x22, sizeof(resp_pdu));
	world_init(&w, 1, 0);
	struct onrp_phy *f = raw_radio(&w, node_at(&w, 0, 0), &rf);
	struct onrp_phy *p = raw_radio(&w, node_at(&w, 10, 0), &rp);

	if (loss_q1 != 0) {
		onrp_sim_link_loss_set(&w, 0, 1, loss_q1);
	}
	zassert_ok(onrp_phy_harq_responder_set(f, responder, &w));
	zassert_ok(onrp_phy_harq_timing_set(f, GRID, DELAY));

	const struct onrp_phy_rx f_rx = {
		.start_time = GRID,
		.handle = 1,
		.duration = (uint32_t)MS(10),
		.mode = ONRP_PHY_RX_SINGLE_SHOT,
		.receiver_filter = onrp_phy_short_id(f),
	};
	const struct onrp_phy_tx p_tx = {
		.start_time = t,
		.handle = 2,
		.receiver_id = onrp_phy_short_id(f),
		.mcs = mcs,
		.tx_power = onrp_phy_tx_power_code(10),
		.hdr = ONRP_PHY_HDR_T2_HARQ,
		.harq = {.process = 3, .ndi = 1, .rv = 0},
		.data = up,
		.len = (uint16_t)(mcs == 1 ? sizeof(up) : 20),
	};
	const struct onrp_phy_rx p_rx = {
		.start_time = t + 2 * S + onrp_phy_caps(p)->timing[ONRP_PHY_PROFILE_IMMEDIATE].gap,
		.handle = 3,
		.duration = (uint32_t)(4 * S),
		.mode = ONRP_PHY_RX_SINGLE_SHOT,
		.receiver_filter = onrp_phy_short_id(p),
	};

	zassert_ok(onrp_phy_rx(f, &f_rx));
	zassert_ok(onrp_phy_tx(p, &p_tx));
	zassert_ok(onrp_phy_rx(p, &p_rx));
	onrp_sim_run_for(&w, MS(40));
}

static void check_response(uint64_t t, bool ack)
{
	struct onrp_phy *f = onrp_sim_phy(&w, 0);
	struct onrp_phy *p = onrp_sim_phy(&w, 1);
	/* The packet is 2 subslots: it ends in subslot n = t/S + 1 of the
	 * grid, the answer starts at n + D + 1. */
	uint64_t want = (t - t % S) + (2 + DELAY) * S;

	zassert_equal(seen.calls, 1);
	zassert_equal(seen.req.stf_time, t);
	zassert_equal(seen.req.plcf.harq.process, 3);
	zassert_equal(seen.req.resp_time, want, "resp %llu want %llu", seen.req.resp_time, want);
	/* At header time, long before the answer has to go out. */
	zassert_equal(seen.at, t + 2 * ONRP_PHY_SYMBOL_TICKS);
	zassert_true(seen.at + onrp_phy_caps(f)->harq_budget < want);

	zassert_equal(rec_done(&rf, RESP_H)->result, ONRP_PHY_OK);
	zassert_equal(rec_count(&rp, ONRP_PHY_EVT_RX), 1);

	const struct onrp_phy_evt *e = rec_nth(&rp, ONRP_PHY_EVT_RX, 0);

	zassert_equal(e->rx.stf_time, want);
	zassert_equal(e->rx.plcf.receiver_id, onrp_phy_short_id(p));
	zassert_equal(e->rx.plcf.fb.format, ONRP_PHY_FB_FORMAT_1);
	zassert_equal(ONRP_PHY_FB1_PROCESS(e->rx.plcf.fb.info), 3);
	zassert_equal(ONRP_PHY_FB1_ACK(e->rx.plcf.fb.info), ack);
	zassert_mem_equal(e->rx.data, resp_pdu, sizeof(resp_pdu));
}

ZTEST(sim_harq, test_round_trip_aligned)
{
	uint64_t t = GRID + 20 * S;

	run(t, 1, 0);
	check_response(t, true);
	/* F got the packet, and its single-shot RX ended with it. */
	zassert_equal(rec_count(&rf, ONRP_PHY_EVT_RX), 1);
	zassert_equal(rec_done(&rf, 1)->time, t + 2 * S);
}

ZTEST(sim_harq, test_round_trip_late_sender)
{
	/* Up to a GI late still counts as the subslot it aimed at (impl.,
	 * onrp/phy/harq.h). */
	uint64_t t = GRID + 20 * S + 1000;

	run(t, 1, 0);
	check_response(t, true);
}

ZTEST(sim_harq, test_nack_on_payload_error)
{
	/* -100 dBm at F: the header passes (5 dB SNR), MCS4 does not. */
	uint64_t t = GRID + 20 * S;

	run(t, 4, 2 * 110);
	zassert_equal(onrp_phy_subslots_for(4, 20), 2);
	check_response(t, false);
	zassert_equal(rec_count(&rf, ONRP_PHY_EVT_RX_ERR), 1);
	zassert_equal(rec_nth(&rf, ONRP_PHY_EVT_RX_ERR, 0)->rx_err, ONRP_PHY_RX_ERR_PAYLOAD);
}

ZTEST(sim_harq, test_no_responder_no_answer)
{
	uint64_t t = GRID + 20 * S;

	run(t, 1, 0);
	/* A second exchange without a responder: nothing comes back. */
	struct onrp_phy *f = onrp_sim_phy(&w, 0);

	zassert_ok(onrp_phy_harq_responder_set(f, NULL, NULL));
	memset(&rf, 0, sizeof(rf));
	memset(&rp, 0, sizeof(rp));

	const struct onrp_phy_rx f_rx = {
		.start_time = MS(60), .handle = 11, .duration = (uint32_t)MS(10),
		.mode = ONRP_PHY_RX_SINGLE_SHOT, .receiver_filter = onrp_phy_short_id(f),
	};
	const struct onrp_phy_tx p_tx = {
		.start_time = MS(62), .handle = 12, .receiver_id = onrp_phy_short_id(f), .mcs = 1,
		.tx_power = 10, .hdr = ONRP_PHY_HDR_T2_HARQ, .data = up, .len = sizeof(up),
	};

	zassert_ok(onrp_phy_rx(f, &f_rx));
	zassert_ok(onrp_phy_tx(onrp_sim_phy(&w, 1), &p_tx));
	onrp_sim_run_for(&w, MS(40));
	zassert_equal(seen.calls, 1);
	zassert_equal(rec_count(&rf, ONRP_PHY_EVT_RX), 1);
	zassert_is_null(rec_done(&rf, RESP_H));
}

ZTEST_SUITE(sim_harq, NULL, NULL, NULL, NULL, NULL);
