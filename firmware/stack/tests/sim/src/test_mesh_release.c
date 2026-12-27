// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * An Association Release at a node, in its answer window, that is not its
 * parent's (rules S1 and J1; TS 103 636-4 5.8.6, 5.9.1). A router reports
 * its cell's new channel with a new request (rule F1); a radio beside it
 * sends into the window that follows, in the parent's name,
 *  - a release without MAC security;
 *  - the sealed release with which the parent ended an earlier
 *    association of the two, recorded then. The router started again
 *    since, and both began at random HPCs (5.9.1.1), so the recording can
 *    lie above the present counters: such a seed is taken.
 * Neither changes anything: the router keeps its parent and its slot, the
 * request goes again. The parent's own release — sealed by its MAC with
 * the link's next number — in the same window ends the association.
 */

#include <string.h>

#include <zephyr/ztest.h>

#include <onrp/mac/codes.h>

#include "../../../src/mac/core/assoc_priv.h"
#include "answer_forge.h"
#include "mesh_net.h"
#include "scenario.h"

#define GW 0
#define R  1

static struct onrp_sim w;
static uint32_t r_id;

/* The parent's last sealed PDU with its own HPC, as the router got it. */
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
	    h.type == ONRP_MAC_HDR_UNICAST && h.tx_addr == MESH_GW_ID && h.rx_addr == r_id) {
		memcpy(x, e->rx.data, e->rx.len);
		if (onrp_sec_pdu_inspect(x, e->rx.len, &sp) == 0 && sp.sec_ie_hpc) {
			memcpy(tape.pdu, e->rx.data, e->rx.len);
			tape.len = e->rx.len;
			tape.hpc = sp.info.hpc;
		}
	}
	taps(phy, e, user);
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

	const struct onrp_sec_iv iv = {.tx_id = MESH_GW_ID, .rx_id = r_id, .hpc = sp.info.hpc,
				       .psn = sp.hdr.sn};

	n = onrp_sec_open(&k, &iv, x, tape.len);
	zassert_true(n > 0, "the recording does not open");
	zassert_true(onrp_mac_pdu_parse(x, (size_t)n, &h, &it) > 0);
	while (onrp_mac_ie_next(&it, &ie) > 0) {
		rel = rel || ie.type == ONRP_MAC_IE_ASSOC_RELEASE;
	}
	zassert_true(rel, "the recording is no release");
}

/* The router with its cell running, a member of the gateway's. */
static void until_router(struct mesh *m)
{
	const struct onrp_mac *ft = m->node[R].dev.ft;
	const struct onrp_mac *pt = m->node[R].dev.pt;

	for (int s = 0; s < 900 && (ft->state != ONRP_MAC_STATE_BEACON ||
				    pt->pt->as.state != ONRP_MAC_ASSOC_DONE || !pt->pt->d.link);
	     s += 5) {
		mesh_run(m, 5000, 5000);
	}
	zassert_equal(ft->state, ONRP_MAC_STATE_BEACON, "no router");
	zassert_equal(pt->pt->as.state, ONRP_MAC_ASSOC_DONE);
	mesh_run(m, 60000, 5000);
}

/* An association the gateway ends by its release (recorded), then the
 * present one. */
static struct mesh *two_associations(uint64_t seed)
{
	struct onrp_phy *phy;
	const struct onrp_mac *pt;
	struct mesh *m;

	world_init(&w, seed, 0);
	memset(&tape, 0, sizeof(tape));
	m = mesh_init(&w);
	m->router_idle_s = 65535;
	(void)mesh_gw(m, 0, 0, TEST_CHANNEL(0));
	(void)mesh_capable(m, 30, 0, 0, 0);
	answer_forge_init(&w, 31, 0);
	mesh_start(m);
	pt = m->node[R].dev.pt;
	r_id = m->node[R].long_id;
	until_router(m);
	phy = onrp_sim_phy(&w, m->node[R].ix);
	taps = phy->cb;
	phy->cb = tap;
	zassert_ok(onrp_mac_ft_release(m->node[GW].dev.ft, r_id, ONRP_MAC_RELEASE_TERMINATION));
	for (int s = 0; s < 100 && pt->stats.releases == 0; s++) {
		onrp_sim_run_for(&w, MS(100));
	}
	phy->cb = taps;
	zassert_equal(pt->stats.releases, 1, "the gateway's own release");
	tape_is_a_release();
	/* The router starts again: counters drawn anew, as its parent's
	 * for it. */
	mesh_stop_node(m, R);
	mesh_run(m, 5000, 5000);
	mesh_start_node(m, R);
	until_router(m);
	return m;
}

/* A release in the gateway's name without MAC security. */
static uint16_t plain_release(const struct onrp_mac_child *c, uint8_t *buf, size_t cap)
{
	const struct onrp_mac_hdr h = {
		.sec = ONRP_MAC_SEC_NONE, .type = ONRP_MAC_HDR_UNICAST, .reset = true,
		.sn = c->tx.next_sn, .rx_addr = r_id, .tx_addr = MESH_GW_ID,
	};
	const struct onrp_mac_ie_val v = {
		.type = ONRP_MAC_IE_ASSOC_RELEASE,
		.assoc_rel = {.cause = ONRP_MAC_RELEASE_TERMINATION},
	};
	struct onrp_mac_pdu_builder b;

	zassert_ok(onrp_mac_pdu_begin(&b, buf, cap, &h));
	zassert_ok(onrp_mac_pdu_add(&b, &v));
	return (uint16_t)onrp_mac_pdu_len(&b);
}

ZTEST(mesh_release, test_not_the_parents)
{
	uint8_t pdu[ONRP_MAC_TB_MAX];
	const struct onrp_mac *pt;
	struct onrp_mac_child *c;
	struct onrp_mac *ft, *gw;
	struct onrp_mac_stats s0;
	struct onrp_sec_rx_ctr was;
	struct answer_kept k;
	uint64_t seed = 131, t;
	struct mesh *m;
	int len;

	/* A seed whose recording lies above what the router has from its
	 * parent now: newer by its number, and still not this association's. */
	for (;; seed++) {
		zassert_true(seed < 151, "no seed with the recording above the present counter");
		m = two_associations(seed);
		if (tape.hpc > m->node[R].dev.pt->pt->d.rx.hpc + ONRP_SEC_HPC_STEP) {
			break;
		}
	}
	pt = m->node[R].dev.pt;
	ft = m->node[R].dev.ft;
	gw = m->node[GW].dev.ft;
	c = mac_ft_child_find(gw, r_id);
	zassert_not_null(c);
	zassert_ok(onrp_mac_ft_channel_move(ft, TEST_CHANNEL(8)));
	for (int s = 0; s < 600 && ft->ft->carrier != TEST_CHANNEL(8); s++) {
		onrp_sim_run_for(&w, MS(100));
	}
	k = answer_keep(pt);

	s0 = pt->stats;
	t = answer_forge_window(&w, pt, false, 60000);
	zassert_true(t != 0, "no request");
	answer_forge_send(&w, gw, pt, t, pdu, plain_release(c, pdu, sizeof(pdu)));
	zassert_equal(pt->stats.sec_err - s0.sec_err, 1U, "plain");
	zassert_equal(pt->stats.replay, s0.replay);
	answer_kept(pt, &k, "plain");

	t = answer_forge_window(&w, pt, false, 60000);
	zassert_true(t != 0, "no second request");
	was = pt->pt->d.rx;
	answer_forge_send(&w, gw, pt, t, tape.pdu, tape.len);
	zassert_equal(pt->stats.replay - s0.replay, 1U, "the recording");
	zassert_equal(pt->stats.sec_err - s0.sec_err, 1U);
	zassert_true(pt->pt->d.rx.hpc == was.hpc && pt->pt->d.rx.psn == was.psn &&
			     pt->pt->d.rx.window == was.window,
		     "the receive counter moved");
	answer_kept(pt, &k, "recorded");

	/* The parent's own: sealed by its MAC with the link's next number. */
	t = answer_forge_window(&w, pt, false, 60000);
	zassert_true(t != 0, "no third request");
	len = mac_release_build(gw, &c->tx, r_id, ONRP_MAC_RELEASE_TERMINATION, true, pdu,
				sizeof(pdu));
	zassert_true(len > 0);
	answer_forge_send(&w, gw, pt, t, pdu, (uint16_t)len);
	zassert_equal(pt->stats.releases, k.releases + 1U, "the parent's own release");
	zassert_not_equal(pt->pt->as.state, ONRP_MAC_ASSOC_DONE);
	TC_PRINT("release in the answer window: seed %u\n", (unsigned int)seed);
}

ZTEST_SUITE(mesh_release, NULL, NULL, NULL, NULL, NULL);
