// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * Strangers at the join door (rule J1; ft_pledge.c): two that hold both
 * places of a parent and ask again under a new Long RD ID as soon as they
 * lost one, without waiting for the Reject Timer. A device that wants to
 * join gets a place all the same and keeps it for the time a join takes.
 */

#include <string.h>

#include <zephyr/ztest.h>

#include <onrp/mac.h>
#include <onrp/mac/codes.h>

#include "scenario.h"

#define FT_ID   0x00000101U
#define JOIN_ID 0x00000301U
#define BAD     2

static struct onrp_sim w;
static struct onrp_mac_cfg cfg;
static struct onrp_mac ft, pl, bad[BAD];
static struct ind_log ft_log, pl_log, bad_log[BAD];
static uint32_t next_id;

static uint32_t secs(void)
{
	return (uint32_t)(onrp_sim_now(&w) / ONRP_PHY_TICKS_PER_MS / 1000U);
}

static void pledge(int32_t x, int32_t y, struct onrp_mac *mac, uint32_t id, struct ind_log *log)
{
	memset(log, 0, sizeof(*log));
	mac_attach(&w, node_at(&w, x, y), mac, ONRP_MAC_ROLE_PT, id, &cfg, log);
	zassert_ok(onrp_mac_pledge_set(mac, true));
	zassert_ok(onrp_mac_start(mac));
}

/* Each stranger without a place: somebody else now, at once. */
static void strangers_ask(void)
{
	for (int i = 0; i < BAD; i++) {
		const struct onrp_mac_env *env = bad[i].env;
		struct ind_log *l = &bad_log[i];

		if (l->assoc[ONRP_MAC_ASSOC_REJECTED] + l->assoc[ONRP_MAC_ASSOC_RELEASED] +
			    l->assoc[ONRP_MAC_ASSOC_LOST] ==
		    0) {
			continue;
		}
		memset(l->assoc, 0, sizeof(l->assoc));
		zassert_ok(onrp_mac_stop(&bad[i]));
		zassert_ok(onrp_mac_init(&bad[i], env, ONRP_MAC_ROLE_PT, next_id++, &cfg));
		zassert_ok(onrp_mac_pledge_set(&bad[i], true));
		zassert_ok(onrp_mac_start(&bad[i]));
	}
}

static bool has_place(uint32_t id)
{
	struct onrp_mac_child_info ci;

	for (unsigned int i = 0; onrp_mac_child_get(&ft, i, &ci) == 0; i++) {
		if (ci.long_id == id && ci.pledge && !ci.release_pending) {
			return true;
		}
	}
	return false;
}

ZTEST(join_places, test_a_device_among_strangers)
{
	uint32_t worst = 0, sum = 0;

	for (uint64_t seed = 81; seed < 87; seed++) {
		uint32_t t0, took, until;

		cfg = cfg_on_carrier();
		test_fixed.mcs = 3;
		cfg.join.max_pledges = BAD;
		world_init(&w, seed, 0);
		memset(&ft_log, 0, sizeof(ft_log));
		mac_node_keyed(&w, node_at(&w, 0, 0), &ft, ONRP_MAC_ROLE_FT, FT_ID, &cfg, &ft_log);
		zassert_ok(onrp_mac_join_open(&ft, ONRP_MAC_JOIN_UNTIL_CLOSED));
		next_id = 0x5000;
		for (int i = 0; i < BAD; i++) {
			pledge(5, 5 + i, &bad[i], next_id++, &bad_log[i]);
		}
		onrp_sim_run_for(&w, MS(8000));
		zassert_true(has_place(0x5000) && has_place(0x5001), "both places are theirs");
		pledge(10, 0, &pl, JOIN_ID, &pl_log);
		t0 = secs();
		while (!has_place(JOIN_ID) && secs() - t0 < 900U) {
			strangers_ask();
			onrp_sim_run_for(&w, MS(100));
		}
		took = secs() - t0;
		zassert_true(has_place(JOIN_ID), "seed %u: none in %u s", (unsigned int)seed, took);
		worst = MAX(worst, took);
		sum += took;
		/* Its own for as long as a join takes, whoever asks. */
		until = secs() + 28U;
		while (secs() < until) {
			strangers_ask();
			onrp_sim_run_for(&w, MS(100));
			zassert_true(has_place(JOIN_ID), "seed %u: sent away", (unsigned int)seed);
		}
	}
	TC_PRINT("join places: among two strangers a place after %u s, at most %u s\n", sum / 6U, worst);
	zassert_true(worst <= 300U, "%u s", worst);
}

ZTEST_SUITE(join_places, NULL, NULL, NULL, NULL, NULL);
