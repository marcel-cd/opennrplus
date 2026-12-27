// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * A link whose counter comes to its end (rule S1; TS 103 636-4 5.9.1.1:
 * the counter only grows, no value twice with the same keys). A link's
 * first HPC is drawn from the lower half of the range, so the last HPC,
 * 0xFFFFFFFF, is 2^31 HPCs away; here the counters are set there by
 * hand. The PDUs up to the last one go through; then nothing is sealed
 * with a counter that went round: the side whose counter is at its end
 * ends the link as a lost one, the other follows, and the next
 * association runs on newly drawn counters — the child's, the parent's,
 * and when a resynchronisation finds no HPC above the peer's.
 */

#include <zephyr/ztest.h>

#include <onrp/mac.h>

#include "../../../src/mac/core/data_priv.h"
#include "scenario.h"

#define FT_ID 0x00000101U
#define PT_ID 0x00000201U
#define LAST  ONRP_SEC_HPC_LAST
#define LOW   (ONRP_SEC_HPC_FIRST_MAX + 2U)

static struct onrp_sim w;
static struct onrp_mac ft, pt;
static struct ind_log ft_log, pt_log;

/* A parent and its child with the link set up, a first report through. */
static struct onrp_mac_child *world(uint64_t seed)
{
	struct onrp_mac_cfg cfg = cfg_on_carrier();

	cfg.keepalive.ul_period_s = 90; /* the child sends what the test sends */
	world_init(&w, seed, 0);
	mac_node_keyed(&w, node_at(&w, 0, 0), &ft, ONRP_MAC_ROLE_FT, FT_ID, &cfg, &ft_log);
	onrp_sim_run_for(&w, MS(10));
	mac_node_keyed(&w, node_at(&w, 10, 0), &pt, ONRP_MAC_ROLE_PT, PT_ID, &cfg, &pt_log);
	until_link(&w, &pt, 9000);
	onrp_sim_run_for(&w, MS(1500));
	zassert_true(ft.ft->child[0].used && ft.ft->child[0].long_id == PT_ID);
	zassert_true(pt.pt->as.tx.hpc <= ONRP_SEC_HPC_FIRST_MAX, "drawn from the upper half");
	zassert_true(ft.ft->child[0].tx.hpc <= ONRP_SEC_HPC_FIRST_MAX + 1U);
	return &ft.ft->child[0];
}

/* A report from the child: 1 if it was told delivered and arrived. */
static int report(void)
{
	int rx0 = ft_log.data_rx, ok0 = pt_log.data_ok;

	if (onrp_mac_data_send(&pt, 0, (const uint8_t *)"x1", 2) <= 0) {
		return 0;
	}
	onrp_sim_run_for(&w, MS(1500));
	zassert_equal(ft_log.data_rx - rx0, pt_log.data_ok - ok0, "told and arrived differ");
	return pt_log.data_ok - ok0;
}

/* The link is set up anew within `ms`, on counters from the lower half,
 * and carries data again. */
static void anew(uint32_t ms)
{
	const struct onrp_mac_child *c = &ft.ft->child[0];

	for (uint32_t t = 0; t < ms && pt_log.assoc[ONRP_MAC_ASSOC_ACCEPTED] < 2; t += 100) {
		onrp_sim_run_for(&w, MS(100));
	}
	zassert_equal(pt_log.assoc[ONRP_MAC_ASSOC_ACCEPTED], 2, "not associated again");
	until_link(&w, &pt, 9000);
	zassert_true(c->used && c->long_id == PT_ID);
	/* From the lower half, then the link's set-up: a few above at most. */
	zassert_true(pt.pt->as.tx.hpc <= LOW, "the child's new counter: %08x",
		     (unsigned int)pt.pt->as.tx.hpc);
	zassert_true(c->tx.hpc <= LOW, "the parent's new counter: %08x", (unsigned int)c->tx.hpc);
	zassert_true(c->d.rx.hpc <= LOW && pt.pt->d.rx.hpc <= LOW);
	zassert_equal(report() + report() + report(), 3, "no data on the new link");
	zassert_equal(pt_log.assoc[ONRP_MAC_ASSOC_ACCEPTED], 2);
}

ZTEST(mac_link_end, test_the_childs_counter)
{
	struct onrp_mac_child *c = world(81);
	uint32_t replays = onrp_mac_stats(&ft)->replay, bad = onrp_mac_stats(&ft)->sec_err;

	/* Two PDUs before its end, the parent's view of it with it. */
	pt.pt->as.tx = (struct onrp_sec_tx_ctr){.hpc = LAST, .next_sn = 4094};
	onrp_sec_rx_sync(&c->d.rx, LAST, 4093);
	zassert_equal(report(), 1, "(0xFFFFFFFF, 4094)");
	zassert_equal(report(), 1, "(0xFFFFFFFF, 4095), the last one");
	zassert_true(onrp_sec_tx_spent(&pt.pt->as.tx));
	zassert_equal(c->d.rx.hpc, LAST);
	zassert_equal(c->d.rx.psn, 4095);
	/* The child ends the link at once, not after the uplink watch. */
	(void)onrp_mac_data_send(&pt, 0, (const uint8_t *)"x2", 2);
	onrp_sim_run_for(&w, MS(3000));
	zassert_equal(pt_log.lost, 1, "the child did not end the link");
	zassert_equal(pt_log.assoc[ONRP_MAC_ASSOC_LOST], 1);
	anew(60000);
	zassert_equal(onrp_mac_stats(&ft)->replay, replays, "a PDU of a counter that went round");
	zassert_equal(onrp_mac_stats(&ft)->sec_err, bad);
	/* The parent had no room above the child's last HPC for the new
	 * association: a new counter there too, the child was never dropped. */
	zassert_equal(ft_log.assoc[ONRP_MAC_ASSOC_LOST], 0);
	zassert_equal(onrp_mac_stats(&ft)->assoc_req, 2, "a request left unanswered");
}

ZTEST(mac_link_end, test_the_parents_counter)
{
	struct onrp_mac_child *c = world(82);

	/* The parent's counter for this child two PDUs before its end, the
	 * child's view with it; the answer it had sealed, sealed again. */
	c->tx = (struct onrp_sec_tx_ctr){.hpc = LAST, .next_sn = 4094};
	onrp_sec_rx_sync(&pt.pt->d.rx, LAST, 4093);
	mac_ft_resp_prepare(&ft, c);
	zassert_equal(report(), 1, "answered with (0xFFFFFFFF, 4094)");
	/* The answer after it takes the last number: the parent has none
	 * for the one after, and lets the child go. */
	onrp_sim_run_for(&w, MS(1000));
	zassert_equal(ft_log.assoc[ONRP_MAC_ASSOC_LOST], 1, "the parent did not end the link");
	zassert_equal(ft_log.assoc_last[ONRP_MAC_ASSOC_LOST].peer_long_id, PT_ID);
	zassert_false(c->used);
	/* The child's uplinks stay unanswered: lost, and anew. */
	(void)onrp_mac_data_send(&pt, 0, (const uint8_t *)"x2", 2);
	anew(90000);
	zassert_equal(pt_log.lost, 1);
}

ZTEST(mac_link_end, test_no_hpc_above_the_parents)
{
	struct onrp_mac_child *c = world(83);

	/* The parent at the last HPC, and the child has to resynchronise:
	 * "increase the HPC at least by one" (5.9.1.3) finds none. */
	c->tx = (struct onrp_sec_tx_ctr){.hpc = LAST, .next_sn = 100};
	onrp_sec_rx_sync(&pt.pt->d.rx, LAST, 99);
	mac_ft_resp_prepare(&ft, c);
	pt.pt->d.resync = true;
	(void)onrp_mac_data_send(&pt, 0, (const uint8_t *)"x2", 2);
	onrp_sim_run_for(&w, MS(3000));
	zassert_equal(pt_log.lost, 1, "the child did not end the link");
	anew(60000);
}

/* A better parent being tried: its counter belongs to no link yet, at its
 * end it gets a new one. */
ZTEST(mac_link_end, test_a_tried_parents_counter)
{
	struct onrp_mac_pt_look *lk;

	(void)world(84);
	lk = &pt.pt->look;
	lk->tgt.long_id = lk->tx_peer = 0x00000301U;
	lk->tx = (struct onrp_sec_tx_ctr){.hpc = LAST, .next_sn = 0};
	zassert_false(onrp_sec_tx_spent(mac_pt_try_tx(&pt)));
	zassert_true(lk->tx.hpc <= ONRP_SEC_HPC_FIRST_MAX);
}

/* Whatever is built on a counter at its end is not built: no PDU gets a
 * number a second time. */
ZTEST(mac_link_end, test_nothing_built_at_the_end)
{
	const struct onrp_sec_tx_ctr end = {.hpc = LAST, .next_sn = 0};
	const struct mac_dpdu_tx in = {.hdr = MAC_DH_DATA, .mcs = 1, .peer = PT_ID,
				       .keepalive = true, .subslots = 2};
	const struct mac_ft_verdict vd = {.ok = true, .sec = true};
	struct onrp_mac_child *c = world(85);
	static struct mac_updu u;
	uint8_t pdu[ONRP_MAC_TB_MAX];
	uint16_t sn;
	uint32_t hpc;

	u.hdr.tx_addr = PT_ID;
	c->tx = end;
	zassert_equal(mac_dpdu_build(&ft, &c->tx, &in, pdu, sizeof(pdu), &sn, &hpc), -EOVERFLOW);
	zassert_equal(mac_release_build(&ft, &c->tx, PT_ID, ONRP_MAC_RELEASE_TERMINATION, true, pdu,
					sizeof(pdu)),
		      -EOVERFLOW);
	zassert_equal(mac_ft_assoc_resp_build(&ft, &u, &vd, &c->tx, pdu, sizeof(pdu)), -EOVERFLOW);
	zassert_true(onrp_sec_tx_spent(&c->tx));
	pt.pt->as.tx = end;
	zassert_equal(mac_pt_assoc_request(&pt), -EOVERFLOW);
	zassert_true(onrp_sec_tx_spent(&pt.pt->as.tx));
}

/* The broadcast window's counter is for all of a parent's children: at
 * its end nothing goes out in the window any more. */
ZTEST(mac_link_end, test_the_windows_counter)
{
	struct onrp_mac_win_status st = {0}, at;
	uint32_t errs;

	(void)world(86);
	zassert_ok(onrp_mac_win_open(&ft, NULL, 0));
	for (int i = 0; i < 200 && st.told == 0; i++) {
		onrp_sim_run_for(&w, MS(100));
		zassert_ok(onrp_mac_win_status(&ft, &st));
	}
	zassert_equal(st.told, 1, "the child does not know the window");
	zassert_true(onrp_mac_win_send(&ft, (const uint8_t *)"w1", 2) > 0);
	onrp_sim_run_for(&w, MS(2000));
	zassert_ok(onrp_mac_win_status(&ft, &st));
	zassert_ok(onrp_mac_win_status(&pt, &at));
	zassert_equal(st.sent, 1);
	zassert_equal(at.got, 1);

	errs = onrp_mac_stats(&ft)->tx_err;
	ft.ft->win.ctr = (struct onrp_sec_tx_ctr){.hpc = LAST, .next_sn = 0};
	zassert_true(onrp_mac_win_send(&ft, (const uint8_t *)"w2", 2) > 0);
	onrp_sim_run_for(&w, MS(2000));
	zassert_ok(onrp_mac_win_status(&ft, &st));
	zassert_ok(onrp_mac_win_status(&pt, &at));
	zassert_equal(st.sent, 1, "sent on a counter at its end");
	zassert_equal(at.got, 1);
	zassert_true(onrp_mac_stats(&ft)->tx_err > errs);
	zassert_true(onrp_sec_tx_spent(&ft.ft->win.ctr));
}

/* "Route for me", sent to all by a node without a parent: the same. */
ZTEST(mac_link_end, test_the_asking_counter)
{
	(void)world(87);
	zassert_ok(onrp_mac_stop(&ft));
	pt.pt->ask_tx = (struct onrp_sec_tx_ctr){.hpc = LAST, .next_sn = 0};
	pt.pt->ask_tx_ready = true;
	onrp_sim_run_for(&w, MS(90000));
	zassert_equal(pt_log.lost, 1, "it still has its parent");
	zassert_equal(onrp_mac_stats(&pt)->asks, 0, "asked on a counter at its end");
	zassert_true(onrp_sec_tx_spent(&pt.pt->ask_tx));
	/* With a counter that has numbers it does ask. */
	pt.pt->ask_tx_ready = false;
	onrp_sim_run_for(&w, MS(90000));
	zassert_true(onrp_mac_stats(&pt)->asks > 0, "it never asks: the test shows nothing");
}

ZTEST_SUITE(mac_link_end, NULL, NULL, NULL, NULL, NULL);
