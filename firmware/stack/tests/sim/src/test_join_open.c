// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * Joining announced (plan 4.9, rule J1): the FT's beacons carry the
 * Joining Information IE (TS 103 636-4 6.4.3.17) with the CoJP endpoint
 * only while joining is open, and only then does a plain request become
 * a pledge; a pledge takes only FTs that announce joining (TS 103 874-2
 * 7.2.1.4); the window ends by itself; pledges already there keep their
 * join link when it closes; secured nodes never notice; a refused pledge
 * searches again.
 */

#include <string.h>

#include <zephyr/ztest.h>

#include <onrp/cvg/ep.h>
#include <onrp/mac.h>

#include "scenario.h"

#define FT_ID      0x00000101U
#define SEC_ID     0x00000201U
#define PLEDGE_ID  0x00000301U
#define PLEDGE2_ID 0x00000401U

static struct onrp_sim w;
static struct onrp_mac ft, sec, pl, pl2;
static struct ind_log ft_log, sec_log, pl_log, pl2_log;
static struct onrp_mac_cfg cfg;

static void world(uint64_t seed, uint8_t max_pledges)
{
	struct onrp_mac_cfg def;

	cfg = cfg_on_carrier();
	onrp_mac_cfg_defaults(&def);
	cfg.radio.mcs = def.radio.mcs;
	cfg.join.max_pledges = max_pledges;
	cfg.assoc.reject_time_s = 5; /* default 60: a refused pledge waits that long */
	world_init(&w, seed, 0);
	memset(&ft_log, 0, sizeof(ft_log));
	mac_node_keyed(&w, node_at(&w, 0, 0), &ft, ONRP_MAC_ROLE_FT, FT_ID, &cfg, &ft_log);
	onrp_sim_run_for(&w, MS(10));
}

static void pledge(struct onrp_mac *m, struct ind_log *log, int32_t x, uint32_t id)
{
	memset(log, 0, sizeof(*log));
	mac_attach(&w, node_at(&w, x, 0), m, ONRP_MAC_ROLE_PT, id, &cfg, log);
	zassert_ok(onrp_mac_pledge_set(m, true));
	zassert_ok(onrp_mac_start(m));
}

static bool child(uint32_t id)
{
	struct onrp_mac_child_info ci;

	for (unsigned int i = 0; onrp_mac_child_get(&ft, i, &ci) == 0; i++) {
		if (ci.long_id == id) {
			return true;
		}
	}
	return false;
}

/* The FT's last beacon: does it carry the IE, with the CoJP endpoint? */
static bool beacon_announces(void)
{
	struct onrp_mac_hdr h;
	struct onrp_mac_ie_iter it;
	struct onrp_mac_ie ie;
	struct onrp_mac_ie_val v;

	zassert_true(onrp_mac_pdu_parse(ft.ft.buf, sizeof(ft.ft.buf), &h, &it) >= 0);
	zassert_equal(h.type, ONRP_MAC_HDR_BEACON);
	while (onrp_mac_ie_next(&it, &ie) > 0) {
		if (ie.type == ONRP_MAC_IE_JOINING_INFO) {
			zassert_ok(onrp_mac_ie_parse(&ie, &v));
			zassert_equal(v.joining_info.n_ep, 1);
			zassert_equal(v.joining_info.ep[0], ONRP_CVG_EP_COJP);
			return true;
		}
	}
	return false;
}

ZTEST(join_open, test_pledge_only_while_open)
{
	world(81, 2);
	zassert_equal(onrp_mac_join_left_s(&ft), 0, "closed after init");
	pledge(&pl, &pl_log, 10, PLEDGE_ID);
	onrp_sim_run_for(&w, MS(5000));
	zassert_false(beacon_announces());
	zassert_equal(pl.state, ONRP_MAC_STATE_SEARCH, "no FT announces joining");
	zassert_equal(pl_log.assoc[ONRP_MAC_ASSOC_REJECTED], 0, "it did not even ask");
	zassert_false(child(PLEDGE_ID));

	zassert_ok(onrp_mac_join_open(&ft, 60));
	zassert_equal(onrp_mac_join_left_s(&ft), 60);
	onrp_sim_run_for(&w, MS(5000));
	zassert_true(beacon_announces());
	zassert_equal(pl_log.assoc[ONRP_MAC_ASSOC_ACCEPTED], 1);
	zassert_true(pl_log.assoc_last[ONRP_MAC_ASSOC_ACCEPTED].pledge);
	zassert_true(child(PLEDGE_ID));
	zassert_equal(onrp_mac_join_left_s(&ft), 55);
	zassert_equal(onrp_sim_overflows(&w), 0);
}

ZTEST(join_open, test_window_ends_by_itself)
{
	world(82, 2);
	zassert_ok(onrp_mac_join_open(&ft, 3));
	onrp_sim_run_for(&w, MS(2000));
	zassert_true(beacon_announces());
	onrp_sim_run_for(&w, MS(4000)); /* a Cluster Beacon every 2 s */
	zassert_equal(onrp_mac_join_left_s(&ft), 0);
	zassert_false(beacon_announces(), "the beacon after the end has no IE");
	pledge(&pl, &pl_log, 10, PLEDGE_ID);
	onrp_sim_run_for(&w, MS(5000));
	zassert_false(child(PLEDGE_ID));
	zassert_equal(pl_log.assoc[ONRP_MAC_ASSOC_ACCEPTED], 0);
	/* "Until closed" stays open, and 0 closes it. */
	zassert_ok(onrp_mac_join_open(&ft, ONRP_MAC_JOIN_UNTIL_CLOSED));
	onrp_sim_run_for(&w, MS(5000));
	zassert_equal(onrp_mac_join_left_s(&ft), ONRP_MAC_JOIN_UNTIL_CLOSED);
	zassert_true(child(PLEDGE_ID));
	zassert_ok(onrp_mac_join_open(&ft, 0));
	zassert_equal(onrp_mac_join_left_s(&ft), 0);
	/* Only an FT opens joining. */
	zassert_equal(onrp_mac_join_open(&pl, 10), -EINVAL);
}

ZTEST(join_open, test_closing_keeps_pledges_and_secured_nodes)
{
	world(83, 2);
	zassert_ok(onrp_mac_join_open(&ft, ONRP_MAC_JOIN_UNTIL_CLOSED));
	pledge(&pl, &pl_log, 10, PLEDGE_ID);
	onrp_sim_run_for(&w, MS(5000));
	zassert_true(child(PLEDGE_ID));
	zassert_ok(onrp_mac_join_open(&ft, 0));

	/* A secured node associates while closed: J1 is about pledges. */
	memset(&sec_log, 0, sizeof(sec_log));
	mac_node_keyed(&w, node_at(&w, 0, 10), &sec, ONRP_MAC_ROLE_PT, SEC_ID, &cfg, &sec_log);
	until_link(&w, &sec, 8000);
	zassert_false(beacon_announces());
	zassert_true(child(PLEDGE_ID), "the pledge keeps its join link");
	zassert_true(onrp_mac_link_pledge(&ft, PLEDGE_ID));

	/* A second pledge never finds the FT. */
	pledge(&pl2, &pl2_log, -10, PLEDGE2_ID);
	onrp_sim_run_for(&w, MS(5000));
	zassert_false(child(PLEDGE2_ID));
	zassert_equal(pl2_log.assoc[ONRP_MAC_ASSOC_ACCEPTED], 0);
	zassert_equal(pl2.state, ONRP_MAC_STATE_SEARCH);
}

ZTEST(join_open, test_refused_pledge_searches_again)
{
	world(84, 1);
	zassert_ok(onrp_mac_join_open(&ft, ONRP_MAC_JOIN_UNTIL_CLOSED));
	pledge(&pl, &pl_log, 10, PLEDGE_ID);
	onrp_sim_run_for(&w, MS(5000));
	zassert_true(child(PLEDGE_ID));

	/* join.max_pledges 1: the second is refused and searches again. */
	pledge(&pl2, &pl2_log, -10, PLEDGE2_ID);
	onrp_sim_run_for(&w, MS(5000));
	zassert_true(pl2_log.assoc[ONRP_MAC_ASSOC_REJECTED] >= 1);
	zassert_equal(pl2_log.assoc_last[ONRP_MAC_ASSOC_REJECTED].cause,
		      ONRP_MAC_REJECT_NON_SECURED);
	/* The first one leaves; the second gets in after its rejectTime. */
	zassert_ok(onrp_mac_pt_assoc_set(&pl, false));
	onrp_sim_run_for(&w, MS(15000));
	zassert_false(child(PLEDGE_ID));
	zassert_true(child(PLEDGE2_ID));
	zassert_true(pl2_log.locked >= 2, "it locked again after a new search");
}

ZTEST_SUITE(join_open, NULL, NULL, NULL, NULL, NULL);
