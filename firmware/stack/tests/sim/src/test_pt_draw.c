// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The choice among FTs the node knows nothing of (pt_trust.c,
 * pt_select.c): drawn, but only among those with room (rule A1) that meet
 * the quality level (TS 103 636-4 5.1.4) — after two FTs in a row without
 * a valid answer, and on a member's way back in (rule K2).
 */

#include <stdio.h>

#include <zephyr/ztest.h>

#include "scenario.h"

int mac_pt_choose(const struct onrp_mac *mac); /* core_priv.h */

static struct onrp_sim w;
static struct onrp_mac pt;
static struct ind_log log_;

/* Heard: two good ones, one below the level, one without room. */
enum { GOOD, WEAK, FULL, GOOD_TOO, HEARD };

static void setup(void)
{
	static const int8_t dbm[HEARD] = {-60, -105, -60, -65};
	struct onrp_mac_cfg cfg = cfg_firmware();

	world_init(&w, 77, 0);
	mac_attach(&w, node_at(&w, 0, 0), &pt, ONRP_MAC_ROLE_PT, 0x201, &cfg, &log_);
	zassert_ok(onrp_mac_keys_set(&pt, test_cipher_key, test_integrity_key));
	for (int i = 0; i < HEARD; i++) {
		pt.pt->cand[i] = (struct onrp_mac_ft_seen){
			.network_id = TEST_NETWORK_ID, .long_id = 0x301U + (uint32_t)i,
			.has_cb = true, .rssi_2 = (int16_t)(2 * dbm[i]),
			.min_quality = pt.par.min_quality_code, .route_cost = i == FULL ? 0 : 8,
			.full = i == FULL, .carrier = TEST_CHANNEL(1)};
	}
	pt.pt->n_cand = HEARD;
}

static void drawn(const char *when)
{
	int n[HEARD] = {0};

	for (int k = 0; k < 300; k++) {
		int i = mac_pt_choose(&pt);

		zassert_between_inclusive(i, 0, HEARD - 1);
		n[i]++;
	}
	printf("pt draw, %s: the good ones %d and %d, the weak one %d, the full one %d\n", when,
	       n[GOOD], n[GOOD_TOO], n[WEAK], n[FULL]);
	zassert_true(n[GOOD] > 75 && n[GOOD_TOO] > 75, "one of them each time, by chance");
	zassert_equal(n[WEAK] + n[FULL], 0);
}

ZTEST(pt_draw, test_after_two_failures)
{
	setup();
	pt.pt->unproven = 2;
	drawn("after two FTs without an answer");
}

ZTEST(pt_draw, test_way_back_in)
{
	setup();
	pt.pledge = true;
	pt.pledge_search.member = true;
	drawn("a member's way back in");
}

ZTEST_SUITE(pt_draw, NULL, NULL, NULL, NULL, NULL);
