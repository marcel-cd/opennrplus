// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * A stranger sends sealed packets again that it recorded in an earlier
 * association of the same two (rule S1; TS 103 636-4 5.9.1): the child's
 * and the parent's, each in the slot where it belongs. Every association
 * begins at a random HPC (5.9.1.1), so about every second recording is
 * "newer" than the present counters: those are the ones tried. Nothing of
 * them is taken; the link and its data go on.
 */

#include <string.h>

#include <zephyr/ztest.h>

#include <onrp/mac.h>
#include <onrp/mac/codes.h>

#include "scenario.h"

#define FT_ID 0x101U
#define PT_ID 0x201U
#define KEEP  12

static struct onrp_sim w;
static struct onrp_mac ft, pt;
static struct ind_log ft_log, pt_log;
static struct onrp_phy *bad;
static int ftn, ptn;

/* What it recorded: sealed PDUs with their own HPC. */
static struct {
	uint8_t pdu[ONRP_PHY_RX_MAX_LEN];
	uint16_t len;
	uint32_t hpc;
} got[KEEP];
static int n_got;

static onrp_phy_evt_cb_t taps;

static void keep(const struct onrp_phy_rx_info *rx)
{
	static uint8_t x[ONRP_PHY_RX_MAX_LEN];
	struct onrp_sec_pdu sp;
	struct onrp_mac_hdr h;

	if (rx->len == 0 || n_got == KEEP || onrp_mac_hdr_decode(rx->data, rx->len, &h) < 0 ||
	    h.type != ONRP_MAC_HDR_UNICAST) {
		return;
	}
	memcpy(x, rx->data, rx->len);
	if (onrp_sec_pdu_inspect(x, rx->len, &sp) != 0 || !sp.sec_ie_hpc) {
		return;
	}
	memcpy(got[n_got].pdu, rx->data, rx->len);
	got[n_got].len = rx->len;
	got[n_got++].hpc = sp.info.hpc;
}

/* It stands beside the one that receives. */
static void tap(struct onrp_phy *phy, const struct onrp_phy_evt *e, void *user)
{
	if (e->type == ONRP_PHY_EVT_RX) {
		keep(&e->rx);
	}
	taps(phy, e, user);
}

static void quiet(struct onrp_phy *phy, const struct onrp_phy_evt *e, void *user)
{
	ARG_UNUSED(phy);
	ARG_UNUSED(e);
	ARG_UNUSED(user);
}

static uint16_t short_of(int node)
{
	return onrp_phy_short_id(onrp_sim_phy(&w, node));
}

/* A first association with the stranger recording what `victim` gets, ended by the parent's release; then the present one. */
static void two_associations(uint64_t seed, int *victim)
{
	const struct onrp_phy_cfg pc = test_phy_cfg();
	struct onrp_mac_cfg cfg = cfg_on_carrier();
	struct onrp_phy *phy;

	world_init(&w, seed, 0);
	n_got = 0;
	memset(&ft_log, 0, sizeof(ft_log));
	memset(&pt_log, 0, sizeof(pt_log));
	ftn = node_at(&w, 0, 0);
	mac_node_keyed(&w, ftn, &ft, ONRP_MAC_ROLE_FT, FT_ID, &cfg, &ft_log);
	onrp_sim_run_for(&w, MS(10));
	ptn = node_at(&w, 10, 0);
	mac_node_keyed(&w, ptn, &pt, ONRP_MAC_ROLE_PT, PT_ID, &cfg, &pt_log);
	bad = onrp_sim_phy(&w, node_at(&w, 5, 5));
	zassert_ok(onrp_phy_init(bad, &pc, quiet, NULL));
	phy = onrp_sim_phy(&w, *victim);
	taps = phy->cb;
	phy->cb = tap;
	until_link(&w, &pt, 9000);
	onrp_sim_run_for(&w, MS(1000));
	zassert_ok(onrp_mac_ft_release(&ft, PT_ID, ONRP_MAC_RELEASE_TERMINATION));
	onrp_sim_run_for(&w, MS(2500));
	phy->cb = taps;
	zassert_true(n_got >= 2, "%d", n_got);
	zassert_ok(onrp_mac_stop(&pt));
	onrp_sim_run_for(&w, MS(120000));
	zassert_ok(onrp_mac_start(&pt));
	until_link(&w, &pt, 20000);
	onrp_sim_run_for(&w, MS(1500));
}

/* Recording i in the child's next slot: up as the child, else down as
 * the parent. */
static void again(int i, bool up)
{
	struct onrp_mac_child_info c;
	uint64_t t;

	zassert_ok(onrp_mac_child_get(&ft, 0, &c));
	t = c.alloc.next_time;
	if (!up) {
		t += (uint64_t)(c.alloc.dl_start - c.alloc.ul_start) * ONRP_PHY_SUBSLOT_TICKS;
	}
	while (t < onrp_sim_now(&w) + MS(3)) {
		t += (uint64_t)c.alloc.repeat * ONRP_PHY_FRAME_TICKS;
	}
	zassert_ok(onrp_phy_short_id_set(bad, short_of(up ? ptn : ftn)));

	const struct onrp_phy_tx tx = {
		.start_time = t,
		.handle = 77,
		.receiver_id = short_of(up ? ftn : ptn),
		.mcs = 1,
		.tx_power = onrp_phy_tx_power_code(10),
		.hdr = up ? ONRP_PHY_HDR_T2_HARQ : ONRP_PHY_HDR_T2_NO_HARQ,
		.data = got[i].pdu,
		.len = got[i].len,
	};

	zassert_ok(onrp_phy_tx(bad, &tx));
	onrp_sim_run_for(&w, MS(1000));
}

/* 60 s of a report every 2 s: what is told delivered arrives, on the
 * association they have. */
static void goes_on(int seed, int assocs)
{
	int sent = 0, rx0 = ft_log.data_rx, ok0 = pt_log.data_ok;

	for (int i = 0; i < 30; i++) {
		sent += onrp_mac_data_send(&pt, 0, (const uint8_t *)"x1", 2) > 0;
		onrp_sim_run_for(&w, MS(2000));
	}
	zassert_equal(pt_log.assoc[ONRP_MAC_ASSOC_ACCEPTED], assocs, "seed %d: associated again", seed);
	zassert_equal(sent, 30, "seed %d", seed);
	zassert_true(pt_log.data_ok - ok0 >= 29, "seed %d: %d delivered", seed, pt_log.data_ok - ok0);
	zassert_true(ft_log.data_rx - rx0 >= pt_log.data_ok - ok0, "seed %d: %d told, %d arrived", seed,
		     pt_log.data_ok - ok0, ft_log.data_rx - rx0);
}

static void run(bool up)
{
	int tried = 0;

	for (int seed = 71; seed <= 90 && tried < 6; seed++) {
		int before = tried, assocs;

		two_associations((uint64_t)seed, up ? &ftn : &ptn);
		assocs = pt_log.assoc[ONRP_MAC_ASSOC_ACCEPTED];
		for (int i = 0; i < n_got; i++) {
			uint32_t have = up ? ft.ft->child[0].d.rx.hpc : pt.pt->d.rx.hpc;

			if (got[i].hpc > have) {
				again(i, up);
				tried++;
				zassert_equal(pt.pt->as.state, ONRP_MAC_ASSOC_DONE, "seed %d", seed);
			}
		}
		if (tried > before) {
			goes_on(seed, assocs);
		}
	}
	TC_PRINT("replay %s: %d recordings above the present counters\n", up ? "up" : "down", tried);
	zassert_true(tried >= 4, "%d tried", tried);
}

ZTEST(replay, test_the_childs)
{
	run(true);
}

ZTEST(replay, test_the_parents)
{
	run(false);
}

ZTEST_SUITE(replay, NULL, NULL, NULL, NULL, NULL);
