// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The link HPC (rule S1, TS 103 636-4 5.9.1.3, Table 6.4.3.1-2): the
 * association goes with One time HPC; the PT's first uplink after it
 * carries a Resynchronizing HPC in the Unicast header (MAC security 10),
 * the FT takes it for both directions, and from then on both send DATA
 * MAC PDU headers with MAC security 01 on the link HPC. Replays of an
 * uplink (with a new NDI, so not a HARQ duplicate) and of the Resync
 * PDU are refused by the FT, a replayed DL by the PT.
 */

#include <string.h>

#include <zephyr/ztest.h>

#include <onrp/mac.h>

#include "scenario.h"

#define FT_ID 0x00000101U
#define PT_ID 0x00000201U
#define S     ((uint64_t)ONRP_PHY_SUBSLOT_TICKS)

static struct onrp_sim w;
static struct onrp_mac ft, pt;
static struct ind_log ft_log, pt_log;
static struct rec up, down;
static int ftn, ptn, upn, downn;

/* A raw radio hearing everything addressed to `to` (semi-continuous:
 * HARQ uplinks are not received in continuous RX). */
static struct onrp_phy *sniffer(int node, struct rec *r, uint16_t to, uint32_t ms)
{
	struct onrp_phy *p = raw_radio(&w, node, r);
	const struct onrp_phy_rx rx = {
		.start_time = onrp_sim_now(&w) + MS(1), .handle = 9, .duration = (uint32_t)MS(ms),
		.mode = ONRP_PHY_RX_SEMICONTINUOUS, .receiver_filter = to,
	};

	zassert_ok(onrp_phy_rx(p, &rx));
	return p;
}

/* The nth received packet whose MAC header octet is `hdr`. */
static const struct onrp_phy_rx_info *pdu(const struct rec *r, uint8_t hdr, int nth)
{
	for (int i = 0; i < r->n; i++) {
		const struct onrp_phy_evt *e = &r->ev[i];

		if (e->type == ONRP_PHY_EVT_RX && e->rx.len > 0 && e->rx.data[0] == hdr &&
		    nth-- == 0) {
			return &e->rx;
		}
	}
	return NULL;
}

/* Send `p` from the rogue as `as_short` at local (= world) time t, or
 * an occurrence (`every` ticks) later if t is too close. */
static void rogue_tx(struct onrp_phy *phy, uint16_t as_short, uint16_t to, uint64_t t,
		     uint64_t every, const struct onrp_phy_rx_info *p, enum onrp_phy_hdr hdr,
		     uint8_t ndi)
{
	const struct onrp_phy_tx tx = {
		.start_time = t, .handle = 77, .receiver_id = to, .mcs = 1,
		.tx_power = onrp_phy_tx_power_code(10), .hdr = hdr,
		.harq = {.process = 0, .ndi = ndi, .rv = 0}, .data = p->data, .len = p->len,
	};

	struct onrp_phy_tx a = tx;

	(void)onrp_phy_cancel(phy, ONRP_PHY_HANDLE_ALL);
	onrp_sim_run_for(&w, MS(1));
	while (a.start_time < onrp_sim_now(&w) + MS(2)) {
		a.start_time += every;
	}
	zassert_ok(onrp_phy_short_id_set(phy, as_short));
	zassert_ok(onrp_phy_tx(phy, &a));
}

ZTEST(mac_link, test_link_hpc_and_replays)
{
	struct onrp_mac_cfg cfg = cfg_on_carrier();
	struct onrp_mac_child_info c;
	struct onrp_mac_status st;

	cfg.keepalive.ul_period_s = 90; /* the PT stays silent between our sends */
	world_init(&w, 71, 0);
	ftn = node_at(&w, 0, 0);
	mac_node_keyed(&w, ftn, &ft, ONRP_MAC_ROLE_FT, FT_ID, &cfg, &ft_log);
	onrp_sim_run_for(&w, MS(10));
	ptn = node_at(&w, 10, 0);
	mac_node_keyed(&w, ptn, &pt, ONRP_MAC_ROLE_PT, PT_ID, &cfg, &pt_log);
	upn = node_at(&w, 5, 5);
	downn = node_at(&w, 5, -5);

	uint16_t ft_short = onrp_phy_short_id(onrp_sim_phy(&w, ftn));
	uint16_t pt_short = onrp_phy_short_id(onrp_sim_phy(&w, ptn));
	struct onrp_phy *rogue = sniffer(upn, &up, ft_short, 12000);
	struct onrp_phy *rogue2 = sniffer(downn, &down, pt_short, 12000);

	until_link(&w, &pt, 8000);
	zassert_true(onrp_mac_data_send(&pt, 0, (const uint8_t *)"x1", 2) > 0);
	onrp_sim_run_for(&w, MS(1500));
	zassert_equal(ft_log.data_rx, 1);

	/* S1: set up by the first unicast PDU after the association. */
	zassert_ok(onrp_mac_child_get(&ft, 0, &c));
	zassert_equal(c.sec, ONRP_MAC_LINK_HPC);
	zassert_ok(onrp_mac_status_get(&pt, &st));
	zassert_true(st.data.link);

	/* On air: request and Resync PDU with the Unicast header, MAC
	 * security 10 (0x22); the data with the DATA header, 01 (0x10). */
	const struct onrp_phy_rx_info *resync = pdu(&up, 0x22, 1);
	const struct onrp_phy_rx_info *data = pdu(&up, 0x10, 0);
	struct onrp_sec_pdu sp;
	uint8_t x[ONRP_PHY_RX_MAX_LEN];

	zassert_not_null(pdu(&up, 0x22, 0), "Association Request");
	zassert_not_null(resync, "Resync PDU");
	zassert_not_null(data, "data on the link HPC");
	zassert_equal(resync->plcf.format, ONRP_PHY_FMT_HARQ);
	memcpy(x, resync->data, resync->len);
	zassert_ok(onrp_sec_pdu_inspect(x, resync->len, &sp));
	zassert_equal(sp.info.iv_type, ONRP_MAC_IV_RESYNC_HPC);
	zassert_not_null(pdu(&down, 0x10, 0), "FT answers on the link HPC too");

	/* Replays to the FT in the PT's next occurrence (it is silent). */
	uint32_t replays = onrp_mac_stats(&ft)->replay;

	zassert_ok(onrp_mac_child_get(&ft, 0, &c));
	uint64_t every = (uint64_t)c.alloc.repeat * ONRP_PHY_FRAME_TICKS;

	rogue_tx(rogue, pt_short, ft_short, c.alloc.next_time, every, data, ONRP_PHY_HDR_T2_HARQ,
		 data->plcf.harq.ndi ^ 1U);
	onrp_sim_run_for(&w, MS(1100));
	zassert_ok(onrp_mac_child_get(&ft, 0, &c));
	/* An NDI other than the last TB's: else it reads as a HARQ duplicate
	 * (also not delivered, counted as dup). */
	rogue_tx(rogue, pt_short, ft_short, c.alloc.next_time, every, resync,
		 ONRP_PHY_HDR_T2_HARQ, data->plcf.harq.ndi ^ 1U);
	onrp_sim_run_for(&w, MS(1100));
	zassert_equal(onrp_mac_stats(&ft)->replay, replays + 2, "replays %u",
		      onrp_mac_stats(&ft)->replay - replays);
	zassert_equal(onrp_mac_stats(&ft)->data.dup, 0);
	zassert_equal(ft_log.data_rx, 1, "nothing delivered twice");
	zassert_equal(onrp_mac_stats(&ft)->sec_err, 0);

	/* A replayed answer of the FT in the PT's DL part (mains: it
	 * listens in every occurrence). */
	const struct onrp_phy_rx_info *answer = pdu(&down, 0x10, 0);
	uint32_t pt_replays = onrp_mac_stats(&pt)->replay;

	zassert_ok(onrp_mac_child_get(&ft, 0, &c));
	rogue_tx(rogue2, ft_short, pt_short,
		 c.alloc.next_time + (c.alloc.dl_start - c.alloc.ul_start) * S, every, answer,
		 ONRP_PHY_HDR_T2_NO_HARQ, 0);
	onrp_sim_run_for(&w, MS(1100));
	zassert_equal(onrp_mac_stats(&pt)->replay, pt_replays + 1);
	zassert_ok(onrp_mac_status_get(&pt, &st));
	zassert_equal(st.assoc, ONRP_MAC_ASSOC_DONE, "still associated");
	zassert_equal(onrp_sim_overflows(&w), 0);
}

ZTEST_SUITE(mac_link, NULL, NULL, NULL, NULL, NULL);
