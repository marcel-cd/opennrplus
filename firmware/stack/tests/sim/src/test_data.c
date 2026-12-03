// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * Data on the allocation (4.2f; TS 103 636-4 5.4.3, 5.5; doc/stack/
 * mac.md): an SDU up in the PT's UL part, ACK in the FT's answer at
 * n + D + 1; a payload error -> NACK -> the next RV -> delivered once;
 * DL data waits for the battery PT's listen occurrence, the PT's
 * feedback comes in its next UL, a lost DL TB is sent again at the
 * next listen occurrence; same seed, same trace.
 */

#include <string.h>

#include <zephyr/ztest.h>

#include <onrp/mac.h>

#include "scenario.h"

#define FT_ID 0x00000101U
#define PT_ID 0x00000201U
#define S     ((uint64_t)ONRP_PHY_SUBSLOT_TICKS)
#define F     ((uint64_t)ONRP_PHY_FRAME_TICKS)

static struct onrp_sim w;
static struct onrp_mac ft, pt;
static struct ind_log ft_log, pt_log;
static struct rec sn;
static int ftn, ptn;

static void world(uint64_t seed, const struct onrp_mac_cfg *cfg, bool battery)
{
	world_init(&w, seed, 0);
	ftn = node_at(&w, 0, 0);
	mac_node_keyed(&w, ftn, &ft, ONRP_MAC_ROLE_FT, FT_ID, cfg, &ft_log);
	onrp_sim_run_for(&w, MS(10));
	ptn = node_at(&w, 10, 0);
	mac_attach(&w, ptn, &pt, ONRP_MAC_ROLE_PT, PT_ID, cfg, &pt_log);
	zassert_ok(onrp_mac_keys_set(&pt, test_cipher_key, test_integrity_key));
	zassert_ok(onrp_mac_power_constrained_set(&pt, battery));
	zassert_ok(onrp_mac_start(&pt));
}

static void print_status(const struct onrp_mac *m)
{
	struct onrp_mac_status st;
	char text[900];

	zassert_ok(onrp_mac_status_get(m, &st));
	(void)onrp_mac_status_format(&st, text, sizeof(text));
	TC_PRINT("%s\n", text);
}

ZTEST(mac_data, test_ul_round_trip)
{
	struct onrp_mac_cfg cfg = cfg_on_carrier();
	struct onrp_mac_child_info c;
	uint8_t big[ONRP_MAC_SDU_MAX + 1] = {0};

	world(41, &cfg, false); /* mains: an occurrence every second */
	until_link(&w, &pt, 6000);
	zassert_equal(onrp_mac_data_max(&pt), 27, "MCS1, 2 subslots: 37 - 10");
	zassert_equal(onrp_mac_data_max(&ft), 20, "... - 7 for T2");
	zassert_equal(onrp_mac_data_send(&pt, 0, big, onrp_mac_data_max(&pt) + 1), -EMSGSIZE);

	int h = onrp_mac_data_send(&pt, 0, (const uint8_t *)"hello", 5);

	zassert_true(h > 0, "send %d", h);
	onrp_sim_run_for(&w, MS(2000));
	zassert_equal(onrp_sim_overflows(&w), 0);
	zassert_equal(ft_log.data_rx, 1, "FT got %d", ft_log.data_rx);
	zassert_equal(ft_log.data[0].peer, PT_ID);
	zassert_equal(ft_log.data[0].len, 5);
	zassert_mem_equal(ft_log.data[0].sdu, "hello", 5);
	zassert_equal(pt_log.data_ok, 1);
	zassert_equal(pt_log.dtx_last.handle, (uint32_t)h);
	zassert_equal(pt_log.dtx_last.transmissions, 1);
	/* ACK in the physical header of the answer; nothing lost. */
	zassert_equal(onrp_mac_stats(&pt)->data.nacked, 0);
	zassert_equal(onrp_mac_stats(&pt)->data.failed, 0);
	zassert_true(onrp_mac_stats(&pt)->data.acked >= 2, "resync + data");
	zassert_true(onrp_mac_stats(&ft)->data.resp >= 2);
	zassert_equal(onrp_mac_stats(&ft)->sec_err, 0);
	zassert_equal(onrp_mac_stats(&pt)->sec_err, 0);
	/* Every window as the radio (lead, 26 956-tick gap) allows. */
	zassert_equal(onrp_mac_stats(&ft)->data.win_err, 0);
	zassert_equal(onrp_mac_stats(&pt)->data.win_err, 0);
	zassert_equal(onrp_mac_stats(&ft)->data.late, 0);
	zassert_ok(onrp_mac_child_get(&ft, 0, &c));
	zassert_true(c.t2_valid);
	zassert_true(c.t2_corr >= -2 && c.t2_corr <= 2, "T2 %d", c.t2_corr);
	print_status(&pt);
	print_status(&ft);
}

/* The PT's HARQ uplinks as a sniffer between them hears them. */
static void sniff(uint32_t ms)
{
	struct onrp_phy *p = raw_radio(&w, node_at(&w, 5, 5), &sn);
	const struct onrp_phy_rx rx = {
		.start_time = onrp_sim_now(&w) + MS(1), .handle = 7, .duration = (uint32_t)MS(ms),
		.mode = ONRP_PHY_RX_SEMICONTINUOUS,
		.receiver_filter = onrp_phy_short_id(onrp_sim_phy(&w, ftn)),
	};

	zassert_ok(onrp_phy_rx(p, &rx));
}

ZTEST(mac_data, test_nack_then_next_rv)
{
	struct onrp_mac_cfg cfg = cfg_on_carrier();
	const struct onrp_phy_plcf *got[2] = {0};
	int n = 0;

	world(42, &cfg, false);
	until_link(&w, &pt, 6000);
	sniff(3000);
	/* 5.5.2: the payload fails, the header decodes: the radio answers NACK. */
	onrp_sim_payload_drop(&w, ptn, 1);
	zassert_true(onrp_mac_data_send(&pt, 0, (const uint8_t *)"again", 5) > 0);
	onrp_sim_run_for(&w, MS(2900));

	zassert_equal(ft_log.data_rx, 1, "delivered once (%d)", ft_log.data_rx);
	zassert_mem_equal(ft_log.data[0].sdu, "again", 5);
	zassert_equal(pt_log.data_ok, 1);
	zassert_equal(pt_log.dtx_last.transmissions, 2);
	zassert_equal(onrp_mac_stats(&pt)->data.nacked, 1);
	zassert_equal(onrp_mac_stats(&pt)->data.retx, 1);
	zassert_equal(onrp_mac_stats(&ft)->data.dup, 0);
	for (int i = 0; i < sn.n && n < 2; i++) {
		const struct onrp_phy_evt *e = &sn.ev[i];

		if ((e->type == ONRP_PHY_EVT_RX ||
		     (e->type == ONRP_PHY_EVT_RX_ERR && e->rx_err == ONRP_PHY_RX_ERR_PAYLOAD)) &&
		    e->rx.plcf.type == ONRP_PHY_PLCF_TYPE_2 &&
		    e->rx.plcf.format == ONRP_PHY_FMT_HARQ) {
			got[n++] = &e->rx.plcf;
		}
	}
	zassert_equal(n, 2, "two HARQ uplinks heard");
	/* 5.5.1: the same TB (same NDI, process 0), RV 0 then 2. */
	zassert_equal(got[0]->harq.rv, 0);
	zassert_equal(got[1]->harq.rv, 2);
	zassert_equal(got[0]->harq.ndi, got[1]->harq.ndi);
	zassert_equal(got[0]->harq.process, 0);
	print_status(&pt);
}

/* World time of FT frame f (the FT's clock is the world's here). */
static uint64_t ft_frame(uint32_t f)
{
	struct onrp_mac_status st;

	zassert_ok(onrp_mac_status_get(&ft, &st));
	return st.frame0 + f * F;
}

/* The first listen occurrence of the child after FT frame `after`. */
static uint32_t next_listen(const struct onrp_mac_child_info *c, uint32_t after)
{
	uint32_t step = (uint32_t)c->alloc.repeat * c->alloc.listen_every;
	uint32_t f = c->alloc.first_frame;

	while (f <= after) {
		f += step;
	}
	return f;
}

ZTEST(mac_data, test_dl_waits_for_listen_occurrence)
{
	struct onrp_mac_cfg cfg = cfg_on_carrier();
	struct onrp_mac_child_info c;
	struct onrp_mac_status st;

	cfg.keepalive.ul_period_s = 90; /* no uplink in between: DL only by listening */
	world(43, &cfg, true);
	until_link(&w, &pt, 8000);
	onrp_sim_run_for(&w, MS(300));
	zassert_ok(onrp_mac_child_get(&ft, 0, &c));
	zassert_ok(onrp_mac_status_get(&ft, &st));

	uint32_t now_f = (uint32_t)((onrp_sim_now(&w) - st.frame0) / F);
	uint32_t l1 = next_listen(&c, now_f + 1U);
	uint64_t at = ft_frame(l1) + c.alloc.dl_start * S;

	zassert_true(onrp_mac_data_send(&ft, PT_ID, (const uint8_t *)"down", 4) > 0);
	onrp_sim_run_until(&w, at - MS(1));
	zassert_equal(pt_log.data_rx, 0, "before its listen occurrence");
	onrp_sim_run_until(&w, at + F);
	zassert_equal(pt_log.data_rx, 1, "in its listen occurrence");
	zassert_mem_equal(pt_log.data[0].sdu, "down", 4);
	zassert_true(pt_log.data[0].at >= at && pt_log.data[0].at <= at + 2U * S);
	/* Its feedback in its next UL, one occurrence (2.5 s) later. */
	onrp_sim_run_for(&w, MS(2600));
	zassert_equal(ft_log.data_ok, 1, "delivered");
	zassert_equal(onrp_mac_stats(&pt)->data.dup, 0, "not sent twice");
	TC_PRINT("DL: queued in frame %u, listen occurrence %u, ACK after %u ms\n", now_f, l1,
		 (unsigned int)((ft_log.dtx_at - at) / ONRP_PHY_TICKS_PER_MS));

	/* A DL TB whose payload fails: NACK in the next UL, again at the
	 * next listen occurrence, delivered once. */
	uint32_t l2 = next_listen(&c, l1);

	zassert_true(onrp_mac_data_send(&ft, PT_ID, (const uint8_t *)"twice", 5) > 0);
	onrp_sim_run_until(&w, ft_frame(l2) + 3U * S); /* after a beacon at subslot 0 */
	onrp_sim_payload_drop(&w, ftn, 1);
	onrp_sim_run_until(&w, ft_frame(next_listen(&c, l2)) + F + MS(2600));
	zassert_equal(pt_log.data_rx, 2);
	zassert_mem_equal(pt_log.data[1].sdu, "twice", 5);
	zassert_equal(ft_log.data_ok, 2);
	zassert_equal(ft_log.dtx_last.transmissions, 2, "%u transmissions, NACKs %u",
		      ft_log.dtx_last.transmissions, onrp_mac_stats(&ft)->data.nacked);
	zassert_equal(onrp_mac_stats(&ft)->data.nacked, 1);
	zassert_equal(onrp_sim_overflows(&w), 0);
	print_status(&ft);
}

ZTEST(mac_data, test_plain_mode)
{
	struct onrp_mac_cfg cfg = cfg_on_carrier();
	struct onrp_mac_status st;

	/* Security mode 0 (fixed, 4.10): DATA headers without MIC,
	 * duplicates by NDI and SN; no link HPC to set up. */
	test_fixed.security = 0;
	world(46, &cfg, false);
	onrp_sim_run_for(&w, MS(6000));
	zassert_equal(pt_log.assoc[ONRP_MAC_ASSOC_ACCEPTED], 1);
	zassert_equal(onrp_mac_data_max(&pt), 32, "37 - 3 - 2, no MIC");
	zassert_true(onrp_mac_data_send(&pt, 0, (const uint8_t *)"plain up", 8) > 0);
	zassert_true(onrp_mac_data_send(&ft, PT_ID, (const uint8_t *)"plain dn", 8) > 0);
	onrp_sim_run_for(&w, MS(3000));
	zassert_equal(ft_log.data_rx, 1);
	zassert_mem_equal(ft_log.data[0].sdu, "plain up", 8);
	zassert_equal(pt_log.data_rx, 1);
	zassert_mem_equal(pt_log.data[0].sdu, "plain dn", 8);
	zassert_equal(ft_log.data_ok, 1);
	zassert_equal(pt_log.data_ok, 1);
	zassert_ok(onrp_mac_status_get(&pt, &st));
	zassert_false(st.data.link);
}

ZTEST(mac_data, test_same_seed_same_trace)
{
	struct onrp_mac_cfg cfg = cfg_on_carrier();
	uint32_t hash[2];

	for (int i = 0; i < 2; i++) {
		world(45, &cfg, true);
		until_link(&w, &pt, 8000);
		zassert_true(onrp_mac_data_send(&pt, 0, (const uint8_t *)"up", 2) > 0);
		zassert_true(onrp_mac_data_send(&ft, PT_ID, (const uint8_t *)"dn", 2) > 0);
		onrp_sim_run_for(&w, MS(15000));
		zassert_equal(ft_log.data_rx, 1);
		zassert_equal(pt_log.data_rx, 1);
		hash[i] = onrp_sim_trace_hash(&w);
	}
	zassert_equal(hash[0], hash[1], "trace differs");
}

ZTEST_SUITE(mac_data, NULL, NULL, NULL, NULL, NULL);
