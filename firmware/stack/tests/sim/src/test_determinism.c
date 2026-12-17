// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * Determinism: the same scenario with the same seed gives the same
 * trace (every transmission and every radio event), another seed a
 * different one (random Short RD IDs, fading).
 */

#include <zephyr/ztest.h>

#include "scenario.h"

static struct onrp_sim w;
static struct onrp_mac ft, pt1, pt2;
static struct ind_log ft_log, pt1_log, pt2_log;

struct outcome {
	uint32_t hash;
	uint32_t count;
	int rx1;
	int rx2;
};

static struct outcome scenario(uint64_t seed)
{
	struct onrp_mac_cfg cfg = cfg_on_carrier();

	cfg.beacon.cluster_period_ms = 100;

	/* 4 dB fading: PT2 at the edge loses some broadcasts. */
	world_init(&w, seed, 4);
	int n_ft = node_at(&w, 0, 0);
	int n1 = node_at(&w, 30, 0);
	int n2 = node_at(&w, 330, 0);

	mac_node(&w, n1, &pt1, ONRP_MAC_ROLE_PT, 0x201, &cfg, &pt1_log);
	mac_node(&w, n2, &pt2, ONRP_MAC_ROLE_PT, 0x202, &cfg, &pt2_log);
	mac_node(&w, n_ft, &ft, ONRP_MAC_ROLE_FT, 0x101, &cfg, &ft_log);
	/* 12 s: ~120 Cluster Beacons; PT2 misses some, may lose the FT
	 * and search again. */
	onrp_sim_run_for(&w, MS(12000));

	zassert_equal(onrp_sim_overflows(&w), 0);
	return (struct outcome){
		.hash = onrp_sim_trace_hash(&w),
		.count = onrp_sim_trace_count(&w),
		.rx1 = pt1_log.rx,
		.rx2 = pt2_log.rx,
	};
}

ZTEST(sim_determinism, test_same_seed_same_trace)
{
	struct outcome a = scenario(7);
	struct outcome b = scenario(7);

	zassert_true(a.count > 100, "trace has %u entries", a.count);
	zassert_true(a.rx1 >= 115, "PT1 got %d of ~119", a.rx1);
	zassert_true(a.rx2 > 0, "PT2 got nothing");
	zassert_equal(a.hash, b.hash);
	zassert_equal(a.count, b.count);
	zassert_equal(a.rx1, b.rx1);
	zassert_equal(a.rx2, b.rx2);
}

ZTEST(sim_determinism, test_other_seed_other_trace)
{
	struct outcome a = scenario(7);
	struct outcome c = scenario(8);

	zassert_not_equal(a.hash, c.hash);
}

ZTEST_SUITE(sim_determinism, NULL, NULL, NULL, NULL, NULL);
