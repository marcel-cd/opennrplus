// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * Random access and association (TS 103 636-4 5.3, 5.8; doc/stack/
 * mac.md): one PT associates over the door with MAC security mode 1
 * (S1) and gets an allocation (R1) both sides agree on; two PTs collide
 * in the door, back off and both get in; a full FT rejects with cause
 * and rejectTime, which the PT honours; a release frees the place.
 */

#include <zephyr/ztest.h>

#include <onrp/mac.h>

#include "scenario.h"

#define FT_ID  0x00000101U
#define PT1_ID 0x00000201U
#define PT2_ID 0x00000202U

static struct onrp_sim w;
static struct onrp_mac ft, pt1, pt2;
static struct ind_log ft_log, pt1_log, pt2_log;

/* FT at 0, n PTs at 10 m (the same distance: no capture between them). */
static void world(uint64_t seed, const struct onrp_mac_cfg *cfg, int n_pt)
{
	world_init(&w, seed, 0);
	world_log(&w);
	int a = node_at(&w, 0, 0);

	mac_node_keyed(&w, a, &ft, ONRP_MAC_ROLE_FT, FT_ID, cfg, &ft_log);
	onrp_sim_run_for(&w, MS(10));
	if (n_pt > 0) {
		mac_node_keyed(&w, node_at(&w, 10, 0), &pt1, ONRP_MAC_ROLE_PT, PT1_ID, cfg, &pt1_log);
	}
	if (n_pt > 1) {
		mac_node_keyed(&w, node_at(&w, 0, 10), &pt2, ONRP_MAC_ROLE_PT, PT2_ID, cfg, &pt2_log);
	}
}

static void child(int i, struct onrp_mac_child_info *c)
{
	zassert_ok(onrp_mac_child_get(&ft, (unsigned int)i, c), "child %d", i);
}

ZTEST(mac_assoc, test_one_pt)
{
	struct onrp_mac_cfg cfg = cfg_on_carrier();
	struct onrp_mac_status fs, ps;
	struct onrp_mac_child_info c;
	char line[400];

	world(11, &cfg, 1);
	zassert_ok(onrp_mac_power_constrained_set(&pt1, true));
	onrp_sim_run_for(&w, MS(5000));

	zassert_equal(onrp_sim_overflows(&w), 0);
	zassert_equal(pt1_log.assoc[ONRP_MAC_ASSOC_ACCEPTED], 1, "PT accepted %d",
		      pt1_log.assoc[ONRP_MAC_ASSOC_ACCEPTED]);
	zassert_equal(ft_log.assoc[ONRP_MAC_ASSOC_ACCEPTED], 1);
	zassert_ok(onrp_mac_status_get(&pt1, &ps));
	zassert_ok(onrp_mac_status_get(&ft, &fs));
	(void)onrp_mac_status_format(&ps, line, sizeof(line));
	TC_PRINT("%s\n", line);
	(void)onrp_mac_status_format(&fs, line, sizeof(line));
	TC_PRINT("%s\n", line);
	zassert_equal(ps.assoc, ONRP_MAC_ASSOC_DONE);
	zassert_equal(fs.children, 1);
	child(0, &c);
	(void)onrp_mac_child_format(&c, line, sizeof(line));
	TC_PRINT("child %s\n", line);
	zassert_equal(c.long_id, PT1_ID);
	zassert_equal(c.short_id, ps.short_id);
	zassert_true(c.power_const, "its Power Const");
	zassert_str_equal(c.profile, "battery", "the tests' app: Power Const -> battery");
	/* (S1) Its first uplink after the association sets up the
	 * link HPC (once the grid has a rate: the second beacon). */
	zassert_true(c.sec == ONRP_MAC_LINK_MODE1 || c.sec == ONRP_MAC_LINK_HPC);
	/* R1: both sides see the same block, repeat and first occurrence. */
	zassert_equal(c.alloc.repeat, 250);
	zassert_equal(c.alloc.listen_every, 4);
	zassert_equal(ps.alloc.repeat, 250);
	zassert_equal(ps.alloc.ul_start, c.alloc.ul_start);
	zassert_equal(ps.alloc.dl_start, c.alloc.dl_start);
	zassert_equal(ps.alloc.first_sfn, c.alloc.first_sfn);
	zassert_equal(ps.alloc.next_sfn, c.alloc.next_sfn);
	/* The PT uses LBT for random access (5.3.1): standby with LBT. */
	zassert_equal(onrp_phy_profile(onrp_sim_phy(&w, 1)), ONRP_PHY_PROFILE_STANDBY_LBT);
	zassert_true(onrp_mac_stats(&pt1)->ra_tx >= 1);
	zassert_equal(onrp_mac_stats(&ft)->sec_err, 0);
}

ZTEST(mac_assoc, test_two_collide_then_both)
{
	struct onrp_mac_cfg cfg = cfg_on_carrier();
	struct onrp_mac_child_info a, b;

	/* CW_MIN 0: both send at start position 0 of the same door — a
	 * collision (same distance: no capture); then CW doubles (5.3.4). */
	cfg.rach.cw_min_sig = 0;
	world(12, &cfg, 2);
	onrp_sim_run_for(&w, MS(8000));

	zassert_equal(onrp_sim_overflows(&w), 0);
	zassert_true(onrp_mac_stats(&pt1)->ra_noresp >= 1, "PT1 no collision");
	zassert_true(onrp_mac_stats(&pt2)->ra_noresp >= 1, "PT2 no collision");
	zassert_equal(pt1_log.assoc[ONRP_MAC_ASSOC_ACCEPTED], 1);
	zassert_equal(pt2_log.assoc[ONRP_MAC_ASSOC_ACCEPTED], 1);
	zassert_equal(ft_log.assoc[ONRP_MAC_ASSOC_ACCEPTED], 2);
	child(0, &a);
	child(1, &b);
	zassert_not_equal(a.long_id, b.long_id);
	zassert_false(a.power_const);
	zassert_str_equal(a.profile, "default");
	zassert_equal(a.alloc.repeat, 100);
	zassert_true(a.alloc.block != b.alloc.block || a.alloc.first_frame % 100 !=
						     b.alloc.first_frame % 100,
		     "same block in the same frames");
	TC_PRINT("collisions: PT1 %u, PT2 %u; LBT busy PT1 %u PT2 %u\n",
		 onrp_mac_stats(&pt1)->ra_noresp, onrp_mac_stats(&pt2)->ra_noresp,
		 onrp_mac_stats(&pt1)->ra_busy, onrp_mac_stats(&pt2)->ra_busy);
}

ZTEST(mac_assoc, test_full_reject_then_release)
{
	struct onrp_mac_cfg cfg = cfg_on_carrier();
	struct onrp_mac_status st;

	/* One child only — and so at most one router (E1: routers are
	 * children too); rejectTime 5 s (Table 6.4.2.5-2 code 1). */
	cfg.assoc.max_children = 1;
	cfg.mesh.routers_per_parent = 1;
	cfg.assoc.reject_time_s = 5;
	world(13, &cfg, 1);
	onrp_sim_run_for(&w, MS(5000));
	zassert_equal(pt1_log.assoc[ONRP_MAC_ASSOC_ACCEPTED], 1);

	mac_node_keyed(&w, node_at(&w, 0, 10), &pt2, ONRP_MAC_ROLE_PT, PT2_ID, &cfg, &pt2_log);
	onrp_sim_run_for(&w, MS(5000));

	const struct onrp_mac_assoc_ind *r = &pt2_log.assoc_last[ONRP_MAC_ASSOC_REJECTED];

	zassert_equal(pt2_log.assoc[ONRP_MAC_ASSOC_REJECTED], 1);
	zassert_equal(r->cause, ONRP_MAC_REJECT_NO_HW_CAPACITY);
	zassert_equal(r->reject_time_s, 5);
	zassert_equal(ft_log.assoc_last[ONRP_MAC_ASSOC_REJECTED].cause,
		      ONRP_MAC_REJECT_NO_HW_CAPACITY);
	/* Full: it searches for another parent and passes this one over. */
	zassert_ok(onrp_mac_status_get(&pt2, &st));
	zassert_equal(st.state, ONRP_MAC_STATE_SEARCH);

	/* 5.8.5: no new request before rejectTime is over — and none after
	 * it while that parent's beacons say it is full (Load Info IE, rule
	 * A1). (Before: one after every rejectTime, each refused.) */
	uint64_t rejected_at = pt2_log.assoc_at[ONRP_MAC_ASSOC_REJECTED];
	uint32_t sent = onrp_mac_stats(&pt2)->ra_tx;

	onrp_sim_run_until(&w, rejected_at + MS(4900));
	zassert_equal(onrp_mac_stats(&pt2)->ra_tx, sent, "request during rejectTime");
	onrp_sim_run_until(&w, rejected_at + MS(15000));
	zassert_equal(onrp_mac_stats(&pt2)->ra_tx, sent, "request to a parent that says it is full");
	zassert_equal(pt2_log.assoc[ONRP_MAC_ASSOC_REJECTED], 1);

	/* PT1 leaves (5.8.6, over random access): its place is free. */
	zassert_ok(onrp_mac_pt_assoc_set(&pt1, false));
	onrp_sim_run_for(&w, MS(1000));
	zassert_equal(pt1_log.assoc[ONRP_MAC_ASSOC_RELEASED], 1);
	zassert_false(pt1_log.assoc_last[ONRP_MAC_ASSOC_RELEASED].by_peer);
	zassert_equal(ft_log.assoc[ONRP_MAC_ASSOC_RELEASED], 1);
	zassert_true(ft_log.assoc_last[ONRP_MAC_ASSOC_RELEASED].by_peer);
	zassert_ok(onrp_mac_status_get(&ft, &st));
	zassert_equal(st.children, 0);
	onrp_sim_run_for(&w, MS(15000));
	zassert_equal(pt2_log.assoc[ONRP_MAC_ASSOC_ACCEPTED], 1, "PT2 got the freed place");
	zassert_ok(onrp_mac_status_get(&pt1, &st));
	zassert_equal(st.assoc, ONRP_MAC_ASSOC_NONE, "PT1 stays out (assoc off)");
}

/* assoc.max_children lowered below what is there: the child too many is
 * released at once, and does not ask again while the cell says it is
 * full. */
ZTEST(mac_assoc, test_limit_lowered_releases)
{
	struct onrp_mac_cfg cfg = cfg_on_carrier();
	struct onrp_mac_status st;

	cfg.assoc.max_children = 2;
	cfg.mesh.routers_per_parent = 0;
	cfg.assoc.reject_time_s = 5;
	world(15, &cfg, 2);
	onrp_sim_run_for(&w, MS(6000));
	zassert_ok(onrp_mac_status_get(&ft, &st));
	zassert_equal(st.children, 2);

	cfg.assoc.max_children = 1;
	cfg.version++;
	zassert_ok(onrp_mac_config_set(&ft, &cfg));
	onrp_sim_run_for(&w, MS(3000));
	zassert_ok(onrp_mac_status_get(&ft, &st));
	zassert_equal(st.children, 1, "one too many: released");

	unsigned int out = pt1_log.assoc[ONRP_MAC_ASSOC_RELEASED] +
			   pt2_log.assoc[ONRP_MAC_ASSOC_RELEASED];
	const struct ind_log *gone = pt1_log.assoc[ONRP_MAC_ASSOC_RELEASED] ? &pt1_log : &pt2_log;

	zassert_equal(out, 1, "exactly one");
	zassert_true(gone->assoc_last[ONRP_MAC_ASSOC_RELEASED].by_peer);
	zassert_equal(gone->assoc_last[ONRP_MAC_ASSOC_RELEASED].cause,
		      ONRP_MAC_RELEASE_NO_HW_RESOURCES);

	/* rejectTime over: no request, the cell says it is full. */
	onrp_sim_run_for(&w, MS(8000));
	zassert_equal(gone->assoc[ONRP_MAC_ASSOC_REJECTED], 0, "asked a full cell again");
	zassert_equal(gone->assoc[ONRP_MAC_ASSOC_ACCEPTED], 1, "let in again");
	zassert_ok(onrp_mac_status_get(&ft, &st));
	zassert_equal(st.children, 1);
}

ZTEST(mac_assoc, test_same_seed_same_trace)
{
	struct onrp_mac_cfg cfg = cfg_on_carrier();
	uint32_t hash[2];

	/* Backoff, nonces, HPCs, positions: all from the seeded streams. */
	for (int i = 0; i < 2; i++) {
		world(14, &cfg, 2);
		onrp_sim_run_for(&w, MS(4000));
		zassert_equal(ft_log.assoc[ONRP_MAC_ASSOC_ACCEPTED], 2);
		hash[i] = onrp_sim_trace_hash(&w);
	}
	zassert_equal(hash[0], hash[1], "trace differs");
}

/* 4.2.3.3: a Short RD ID another child has — rejected, a new one drawn,
 * accepted. */
ZTEST(mac_assoc, test_short_id_conflict)
{
	struct onrp_mac_cfg cfg = cfg_on_carrier();

	world(25, &cfg, 1);
	onrp_sim_run_for(&w, MS(3000));
	zassert_equal(pt1_log.assoc[ONRP_MAC_ASSOC_ACCEPTED], 1);

	/* PT2 starts with PT1's Short RD ID. */
	int n2 = node_at(&w, 0, 12);
	uint16_t s1 = onrp_phy_short_id(onrp_sim_phy(&w, 1));

	mac_node_keyed(&w, n2, &pt2, ONRP_MAC_ROLE_PT, PT2_ID, &cfg, &pt2_log);
	zassert_ok(onrp_phy_short_id_set(onrp_sim_phy(&w, n2), s1));
	onrp_sim_run_for(&w, MS(4000));
	zassert_equal(pt2_log.assoc[ONRP_MAC_ASSOC_REJECTED], 1);
	zassert_equal(pt2_log.assoc_last[ONRP_MAC_ASSOC_REJECTED].cause,
		      ONRP_MAC_REJECT_SHORT_ID_CONFLICT);
	zassert_equal(pt2_log.assoc_last[ONRP_MAC_ASSOC_REJECTED].reject_time_s, 0);
	zassert_not_equal(onrp_phy_short_id(onrp_sim_phy(&w, n2)), s1, "4.2.3.3: a new one");
	zassert_equal(pt2_log.assoc[ONRP_MAC_ASSOC_ACCEPTED], 1);
}

ZTEST_SUITE(mac_assoc, NULL, NULL, NULL, NULL, NULL);
