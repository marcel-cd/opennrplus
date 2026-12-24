// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * An old answer sent again: a stranger records the sealed Association
 * Response a router got when it associated, and sends it into the answer
 * window of the router's next request (its cell's new channel, rule F1).
 * Its Association Nonce is the old one (TS 103 636-4 5.8.5): the router
 * keeps its parent, and its report still gets through.
 */

#include <string.h>

#include <zephyr/ztest.h>

#include "../../../src/mac/core/assoc_priv.h"
#include "mesh_net.h"
#include "scenario.h"

#define R 1

static struct onrp_sim w;
static struct {
	uint8_t pdu[ONRP_PHY_RX_MAX_LEN];
	uint16_t len;
	uint16_t from;
	uint8_t mcs;
	uint32_t to;
} tape;

static void on_evt(struct onrp_phy *phy, const struct onrp_phy_evt *evt, void *user)
{
	struct onrp_mac_hdr h;

	ARG_UNUSED(phy);
	ARG_UNUSED(user);
	if (evt->type == ONRP_PHY_EVT_RX && tape.len == 0U &&
	    onrp_mac_hdr_decode(evt->rx.data, evt->rx.len, &h) >= 0 &&
	    h.type == ONRP_MAC_HDR_UNICAST && h.rx_addr == tape.to && h.tx_addr == MESH_GW_ID) {
		memcpy(tape.pdu, evt->rx.data, evt->rx.len);
		tape.len = evt->rx.len;
		tape.from = evt->rx.plcf.transmitter_id;
		tape.mcs = evt->rx.plcf.mcs;
	}
}

/* Runs until the PT waits for an answer: its window's start, 0: never. */
static uint64_t window(const struct onrp_mac *pt, uint32_t ms)
{
	for (uint32_t t = 0; t < ms; t++) {
		if (pt->pt->ra.job == MAC_RA_REQUEST && pt->pt->ra.rx_open) {
			return mac_pt_ra_window_open(pt, pt->pt->ra.tx_frame, pt->pt->ra.tx_time);
		}
		onrp_sim_run_for(&w, MS(1));
	}
	return 0;
}

ZTEST(mesh_replay, test_old_response)
{
	const struct onrp_phy_cfg pc = test_phy_cfg();
	struct onrp_phy *radio;
	const struct onrp_mac *pt;
	struct onrp_mac *ft;
	struct mesh *m;
	uint32_t syncs, sec;
	uint64_t t;

	world_init(&w, 11, 0);
	m = mesh_init(&w);
	m->router_idle_s = 65535;
	(void)mesh_gw(m, 0, 0, TEST_CHANNEL(0));
	(void)mesh_capable(m, 30, 0, 0, 0);
	radio = onrp_sim_phy(&w, node_at(&w, 31, 0));
	zassert_ok(onrp_phy_init(radio, &pc, on_evt, NULL));
	mesh_start(m);
	pt = m->node[R].dev.pt;
	ft = m->node[R].dev.ft;
	memset(&tape, 0, sizeof(tape));
	tape.to = m->node[R].long_id;
	while (tape.len == 0U) {
		t = window(pt, 600000);
		zassert_true(t != 0);

		const struct onrp_phy_rx rx = {
			.start_time = t - MS(1) / 4, .handle = 0x11, .duration = MS(12),
			.carrier = pt->pt->ft.carrier, .mode = ONRP_PHY_RX_CONTINUOUS,
		};

		zassert_ok(onrp_phy_rx(radio, &rx));
		onrp_sim_run_until(&w, t + MS(20));
	}
	for (int s = 0; s < 600 && ft->state != ONRP_MAC_STATE_BEACON; s += 5) {
		mesh_run(m, 5000, 5000);
	}
	mesh_run(m, 60000, 5000);

	zassert_ok(onrp_mac_ft_channel_move(ft, TEST_CHANNEL(8)));
	for (int s = 0; s < 600 && ft->ft->carrier != TEST_CHANNEL(8); s++) {
		onrp_sim_run_for(&w, MS(100));
	}
	syncs = pt->stats.syncs;
	sec = pt->stats.sec_err;
	t = window(pt, 60000);
	zassert_true(t != 0, "it reports the new channel");
	zassert_ok(onrp_phy_short_id_set(radio, tape.from));

	const struct onrp_phy_tx tx = {
		.start_time = t, .handle = 0x777, .carrier = pt->pt->ft.carrier,
		.receiver_id = onrp_phy_short_id(pt->env->phy), .mcs = tape.mcs,
		.tx_power = onrp_phy_tx_power_code(10), .hdr = ONRP_PHY_HDR_T2_NO_HARQ,
		.data = tape.pdu, .len = tape.len,
	};

	zassert_ok(onrp_phy_tx(radio, &tx));
	onrp_sim_run_for(&w, MS(30000));
	zassert_equal(pt->stats.sec_err, sec + 1U, "the old answer came");
	zassert_equal(pt->stats.syncs, syncs, "it lost its parent");
	zassert_equal(pt->pt->as.state, ONRP_MAC_ASSOC_DONE);
	zassert_equal(pt->pt->as.told_cell, TEST_CHANNEL(8), "the report got through");
}

ZTEST_SUITE(mesh_replay, NULL, NULL, NULL, NULL, NULL);
