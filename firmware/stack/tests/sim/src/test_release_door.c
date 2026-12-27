// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * An Association Release at a parent, through the door, that is not the
 * child's (rules S1 and J1; TS 103 636-4 5.8.6, 5.9.1). A stranger sends
 *  - a plain one that names a child with a secured link, in the child's
 *    name and under a Short RD ID of its own: a plain release ends a join
 *    link only;
 *  - the sealed release the child sent to end an earlier association,
 *    recorded then. The child began anew at a random HPC (5.9.1.1), so
 *    the recording can lie above the present counters: such a seed is
 *    taken.
 * Neither changes anything: the child stays, its reports go on. The
 * child's own release — sealed by its MAC with the link's next number —
 * through the same door ends the association.
 */

#include <string.h>

#include <zephyr/ztest.h>

#include <onrp/mac.h>
#include <onrp/mac/codes.h>

#include "../../../src/mac/core/data_priv.h"
#include "scenario.h"

#define FT_ID 0x101U
#define PT_ID 0x201U

static struct onrp_sim w;
static struct onrp_mac ft, pt;
static struct ind_log ft_log, pt_log;
static struct onrp_phy *bad;
static struct rec heard;
static int ftn, ptn;

/* The child's last sealed PDU with its own HPC, as the parent got it. */
static struct {
	uint8_t pdu[ONRP_PHY_RX_MAX_LEN];
	uint16_t len;
	uint32_t hpc;
} tape;
static onrp_phy_evt_cb_t taps;

static void tap(struct onrp_phy *phy, const struct onrp_phy_evt *e, void *user)
{
	static uint8_t x[ONRP_PHY_RX_MAX_LEN];
	struct onrp_sec_pdu sp;
	struct onrp_mac_hdr h;

	if (e->type == ONRP_PHY_EVT_RX && e->rx.len != 0 &&
	    onrp_mac_hdr_decode(e->rx.data, e->rx.len, &h) >= 0 &&
	    h.type == ONRP_MAC_HDR_UNICAST && h.tx_addr == PT_ID) {
		memcpy(x, e->rx.data, e->rx.len);
		if (onrp_sec_pdu_inspect(x, e->rx.len, &sp) == 0 && sp.sec_ie_hpc) {
			memcpy(tape.pdu, e->rx.data, e->rx.len);
			tape.len = e->rx.len;
			tape.hpc = sp.info.hpc;
		}
	}
	taps(phy, e, user);
}

static uint16_t short_of(int node)
{
	return onrp_phy_short_id(onrp_sim_phy(&w, node));
}

/* The recording is what the test takes it for: a release that opens with
 * the network's keys. */
static void tape_is_a_release(void)
{
	struct onrp_sec_keys k;
	struct onrp_mac_ie_iter it;
	struct onrp_mac_ie ie;
	struct onrp_mac_hdr h;
	struct onrp_sec_pdu sp;
	uint8_t x[ONRP_PHY_RX_MAX_LEN];
	bool rel = false;
	int n;

	zassert_true(tape.len > 0, "nothing recorded");
	memcpy(x, tape.pdu, tape.len);
	zassert_ok(onrp_sec_keys_import(&k, test_integrity_key, test_cipher_key));
	zassert_ok(onrp_sec_pdu_inspect(x, tape.len, &sp));

	const struct onrp_sec_iv iv = {.tx_id = PT_ID, .rx_id = FT_ID, .hpc = sp.info.hpc,
				       .psn = sp.hdr.sn};

	n = onrp_sec_open(&k, &iv, x, tape.len);
	zassert_true(n > 0, "the recording does not open");
	zassert_true(onrp_mac_pdu_parse(x, (size_t)n, &h, &it) > 0);
	while (onrp_mac_ie_next(&it, &ie) > 0) {
		rel = rel || ie.type == ONRP_MAC_IE_ASSOC_RELEASE;
	}
	zassert_true(rel, "the recording is no release");
}

/* An association the child ends by its release (recorded), then the
 * present one on new counters. */
static void two_associations(uint64_t seed)
{
	struct onrp_mac_cfg cfg = cfg_on_carrier();
	struct onrp_phy *phy;

	cfg.keepalive.ul_period_s = 90;
	world_init(&w, seed, 0);
	memset(&tape, 0, sizeof(tape));
	ftn = node_at(&w, 0, 0);
	mac_node_keyed(&w, ftn, &ft, ONRP_MAC_ROLE_FT, FT_ID, &cfg, &ft_log);
	onrp_sim_run_for(&w, MS(10));
	ptn = node_at(&w, 10, 0);
	mac_node_keyed(&w, ptn, &pt, ONRP_MAC_ROLE_PT, PT_ID, &cfg, &pt_log);
	bad = raw_radio(&w, node_at(&w, 5, 5), &heard);
	phy = onrp_sim_phy(&w, ftn);
	taps = phy->cb;
	phy->cb = tap;
	until_link(&w, &pt, 9000);
	onrp_sim_run_for(&w, MS(1500));
	zassert_ok(onrp_mac_pt_assoc_set(&pt, false));
	onrp_sim_run_for(&w, MS(4000));
	phy->cb = taps;
	zassert_equal(ft_log.assoc[ONRP_MAC_ASSOC_RELEASED], 1, "the child's own release");
	tape_is_a_release();
	zassert_ok(onrp_mac_stop(&pt));
	onrp_sim_run_for(&w, MS(5000));
	zassert_ok(onrp_mac_pt_assoc_set(&pt, true));
	zassert_ok(onrp_mac_start(&pt));
	until_link(&w, &pt, 20000);
	onrp_sim_run_for(&w, MS(1500));
}

/* pdu into the parent's next door, under Short RD ID `as`. */
static void door_send(const uint8_t *pdu, int len, uint16_t as)
{
	struct onrp_mac_status st;

	zassert_true(len > 0);
	zassert_ok(onrp_mac_status_get(&ft, &st));

	uint32_t f = (uint32_t)((onrp_sim_now(&w) - st.frame0) / ONRP_PHY_FRAME_TICKS) + 2U;

	f += (st.door_phase + 10U - f % 10U) % 10U; /* rach.every_frames, its phase (N1) */

	uint64_t t = st.frame0 + (uint64_t)f * ONRP_PHY_FRAME_TICKS +
		     (uint64_t)st.fmap.door_start * ONRP_PHY_SUBSLOT_TICKS;
	const struct onrp_phy_tx tx = {
		.start_time = t, .handle = 0x100 + f, .receiver_id = short_of(ftn),
		.mcs = mac_sig_mcs(&ft), .tx_power = onrp_phy_tx_power_code(10),
		.hdr = ONRP_PHY_HDR_T2_NO_HARQ, .data = pdu, .len = (uint16_t)len,
	};

	zassert_ok(onrp_phy_short_id_set(bad, as));
	zassert_ok(onrp_phy_tx(bad, &tx));
	onrp_sim_run_until(&w, t + 3U * ONRP_PHY_FRAME_TICKS);
}

/* A release in the child's name without MAC security (not padded: the
 * radio's zero fill behind it reads as padding, mux.c). */
static int plain_release(uint8_t *buf, size_t cap)
{
	const struct onrp_mac_hdr h = {
		.sec = ONRP_MAC_SEC_NONE, .type = ONRP_MAC_HDR_UNICAST, .reset = true,
		.sn = pt.pt->as.tx.next_sn, .rx_addr = FT_ID, .tx_addr = PT_ID,
	};
	const struct onrp_mac_ie_val v = {
		.type = ONRP_MAC_IE_ASSOC_RELEASE,
		.assoc_rel = {.cause = ONRP_MAC_RELEASE_TERMINATION},
	};
	struct onrp_mac_pdu_builder b;

	zassert_ok(onrp_mac_pdu_begin(&b, buf, cap, &h));
	zassert_ok(onrp_mac_pdu_add(&b, &v));
	return (int)onrp_mac_pdu_len(&b);
}

/* The child is the parent's child as before, on the link it had. */
static void stays(const struct onrp_sec_rx_ctr *was, const char *what)
{
	const struct onrp_mac_child *c = &ft.ft->child[0];

	zassert_true(c->used && c->long_id == PT_ID && !c->release_pending, "%s: the child went",
		     what);
	zassert_equal(ft_log.assoc[ONRP_MAC_ASSOC_RELEASED], 1, "%s: released", what);
	zassert_true(c->d.rx.hpc == was->hpc && c->d.rx.psn == was->psn &&
			     c->d.rx.window == was->window,
		     "%s: the receive counter moved", what);
	zassert_equal(c->sec, ONRP_MAC_LINK_HPC, "%s", what);
}

ZTEST(release_door, test_not_the_childs)
{
	uint8_t pdu[ONRP_MAC_TB_MAX];
	struct onrp_sec_rx_ctr was;
	uint32_t errs, replays;
	uint64_t seed = 101;
	int ok0, rx0, len;

	/* A seed whose recording lies above the child's present counter:
	 * newer by its number, and still not this association's. */
	for (;; seed++) {
		zassert_true(seed < 121, "no seed with the recording above the present counter");
		two_associations(seed);
		if (tape.hpc > ft.ft->child[0].d.rx.hpc + ONRP_SEC_HPC_STEP) {
			break;
		}
	}
	was = ft.ft->child[0].d.rx;
	errs = onrp_mac_stats(&ft)->sec_err;
	replays = onrp_mac_stats(&ft)->replay;

	len = plain_release(pdu, sizeof(pdu));
	door_send(pdu, len, short_of(ptn));
	zassert_equal(onrp_mac_stats(&ft)->sec_err, errs + 1U, "plain, the child's Short RD ID");
	stays(&was, "plain");
	door_send(pdu, len, 0x4321);
	zassert_equal(onrp_mac_stats(&ft)->sec_err, errs + 2U, "plain, another Short RD ID");
	stays(&was, "plain, another Short RD ID");

	door_send(tape.pdu, tape.len, short_of(ptn));
	zassert_equal(onrp_mac_stats(&ft)->replay, replays + 1U, "the recording");
	zassert_equal(onrp_mac_stats(&ft)->sec_err, errs + 2U);
	stays(&was, "recorded");

	/* The honest PDUs after them. */
	ok0 = pt_log.data_ok;
	rx0 = ft_log.data_rx;
	for (int i = 0; i < 5; i++) {
		zassert_true(onrp_mac_data_send(&pt, 0, (const uint8_t *)"x1", 2) > 0);
		onrp_sim_run_for(&w, MS(2000));
	}
	zassert_equal(pt_log.data_ok - ok0, 5);
	zassert_equal(ft_log.data_rx - rx0, 5);
	zassert_equal(pt_log.assoc[ONRP_MAC_ASSOC_ACCEPTED], 2, "associated again");

	/* The child's own: sealed by its MAC with the link's next number. */
	len = mac_release_build(&pt, &pt.pt->as.tx, FT_ID, ONRP_MAC_RELEASE_TERMINATION, true, pdu,
				sizeof(pdu));
	door_send(pdu, len, short_of(ptn));
	zassert_equal(ft_log.assoc[ONRP_MAC_ASSOC_RELEASED], 2, "the child's own release");
	zassert_true(ft_log.assoc_last[ONRP_MAC_ASSOC_RELEASED].by_peer);
	zassert_equal(ft_log.assoc_last[ONRP_MAC_ASSOC_RELEASED].peer_long_id, PT_ID);
	zassert_false(ft.ft->child[0].used, "the child is still there");
	TC_PRINT("release through the door: seed %u\n", (unsigned int)seed);
}

ZTEST_SUITE(release_door, NULL, NULL, NULL, NULL, NULL);
