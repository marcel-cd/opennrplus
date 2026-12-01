// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * The pledge's search over every network (plan 5.2c, J1, TS 103 636-4
 * 5.1.4): two gateways with their own Network IDs on one carrier. A
 * pledge built for one network takes the other when only that one
 * announces joining (the PHY without the Short Network ID filter while
 * searching, the chosen FT's Network ID taken); of two that announce it
 * takes the stronger, and skips the ones it excludes. Without "any" it
 * stays with its own Network ID.
 */

#include <string.h>

#include <zephyr/ztest.h>

#include <onrp/mac.h>

#include "scenario.h"

#define NET_A     TEST_NETWORK_ID
#define NET_B     0x00B0B002U
#define FT_A      0x00000101U
#define FT_B      0x00000102U
#define PLEDGE_ID 0x00000301U

static struct onrp_sim w;
static struct onrp_mac fa, fb, pl;
static struct ind_log fa_log, fb_log, pl_log;
static struct onrp_mac_cfg cfg;

static void ft(struct onrp_mac *m, struct ind_log *log, int32_t x, uint32_t net, uint32_t id)
{
	mac_attach(&w, node_at(&w, x, 0), m, ONRP_MAC_ROLE_FT, id, &cfg, log);
	zassert_ok(onrp_phy_network_id_set(m->env->phy, net));
	zassert_ok(onrp_mac_keys_set(m, test_cipher_key, test_integrity_key));
	zassert_ok(onrp_mac_start(m));
}

/* FT A at 10 m, FT B at 40 m from the pledge (A is the stronger). */
static void world(uint64_t seed, bool a_open, bool b_open)
{
	struct onrp_mac_cfg def;

	cfg = cfg_on_carrier();
	onrp_mac_cfg_defaults(&def);
	cfg.radio.mcs = def.radio.mcs;
	world_init(&w, seed, 0);
	ft(&fa, &fa_log, 10, NET_A, FT_A);
	onrp_sim_run_for(&w, MS(333)); /* beacons apart */
	ft(&fb, &fb_log, -40, NET_B, FT_B);
	zassert_ok(onrp_mac_join_open(&fa, a_open ? ONRP_MAC_JOIN_UNTIL_CLOSED : 0));
	zassert_ok(onrp_mac_join_open(&fb, b_open ? ONRP_MAC_JOIN_UNTIL_CLOSED : 0));
	onrp_sim_run_for(&w, MS(10));
}

/* The pledge, built for network A. */
static void pledge(const struct onrp_mac_pledge_search *s)
{
	mac_attach(&w, node_at(&w, 0, 0), &pl, ONRP_MAC_ROLE_PT, PLEDGE_ID, &cfg, &pl_log);
	zassert_ok(onrp_mac_pledge_set(&pl, true));
	if (s != NULL) {
		zassert_ok(onrp_mac_pledge_search_set(&pl, s));
	}
	zassert_ok(onrp_mac_start(&pl));
}

static bool child_of(const struct onrp_mac *f, uint32_t id)
{
	struct onrp_mac_child_info ci;

	for (unsigned int i = 0; onrp_mac_child_get(f, i, &ci) == 0; i++) {
		if (ci.long_id == id) {
			return true;
		}
	}
	return false;
}

ZTEST(join_search, test_takes_the_network_that_announces_joining)
{
	const struct onrp_mac_pledge_search any = {.any = true};

	world(91, false, true);
	pledge(&any);
	onrp_sim_run_for(&w, MS(8000));
	zassert_true(child_of(&fb, PLEDGE_ID), "joined B, which announces joining");
	zassert_false(child_of(&fa, PLEDGE_ID));
	zassert_equal(onrp_phy_network_id(pl.env->phy), NET_B, "B's Network ID taken");
	zassert_true(pl_log.assoc_last[ONRP_MAC_ASSOC_ACCEPTED].pledge);
	zassert_equal(onrp_mac_stats(&fa)->assoc_req, 0, "A was not even asked");
}

ZTEST(join_search, test_stronger_first_and_excluded_skipped)
{
	const struct onrp_mac_pledge_search any = {.any = true};
	const struct onrp_mac_pledge_search not_a = {.any = true, .n_exclude = 1, .exclude = {NET_A}};

	world(92, true, true);
	pledge(&any);
	onrp_sim_run_for(&w, MS(8000));
	zassert_true(child_of(&fa, PLEDGE_ID), "A is the stronger");
	zassert_equal(onrp_phy_network_id(pl.env->phy), NET_A);

	/* A refused it, say: the next search excludes A. */
	zassert_ok(onrp_mac_stop(&pl));
	zassert_ok(onrp_mac_ft_release(&fa, PLEDGE_ID, ONRP_MAC_RELEASE_TERMINATION));
	onrp_sim_run_for(&w, MS(3000));
	zassert_ok(onrp_mac_pledge_search_set(&pl, &not_a));
	zassert_ok(onrp_mac_start(&pl));
	onrp_sim_run_for(&w, MS(8000));
	zassert_true(child_of(&fb, PLEDGE_ID), "B, A excluded");
	zassert_equal(onrp_phy_network_id(pl.env->phy), NET_B);
	/* Only a PT, and not while it runs. */
	zassert_equal(onrp_mac_pledge_search_set(&pl, &any), -EINVAL);
	zassert_equal(onrp_mac_pledge_search_set(&fa, &any), -EINVAL);
}

ZTEST(join_search, test_own_network_only_without_any)
{
	world(93, false, true);
	pledge(NULL);
	onrp_sim_run_for(&w, MS(8000));
	zassert_false(child_of(&fb, PLEDGE_ID), "B is another network");
	zassert_false(child_of(&fa, PLEDGE_ID), "A does not announce joining");
	zassert_equal(onrp_phy_network_id(pl.env->phy), NET_A);
	zassert_equal(pl.state, ONRP_MAC_STATE_SEARCH);
}

ZTEST_SUITE(join_search, NULL, NULL, NULL, NULL, NULL);
