// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The parent's Cluster Beacon period (rule S1): R1 opens its windows as
 * its parent's sealed answers say, a beacon alone changes nothing.
 *  - The gateway gets another period, alone or before or after R1: R1's
 *    windows are on the new beacons, none is missed; also when the first
 *    answers that say it are lost.
 *  - One forged beacon with the period R1 has in its own settings, and one
 *    before the gateway's first sealed answer.
 *  - Parts of 2 subslots at MCS1: the answers have no room for it, the
 *    beacons say it.
 */

#include <stdio.h>

#include <zephyr/ztest.h>

#include <onrp/node_net.h>

#include "forge.h"
#include "scenario.h"

#define GW 0
#define R1 1

#define LOOK_MS 120000U

static struct onrp_sim w;

/* A router's links with parts of 2 subslots. */
static const struct onrp_airtime_profile small = {
	.id = 5,
	.name = "small_router",
	.label = "Routers, small parts",
	.link = {.repetition = 10, .length = ONRP_MAC_PART_MIN, .listen_every = 1},
};

static const struct onrp_airtime_profile *small_sel(const struct onrp_airtime_who *who)
{
	return who->ft_mode ? &small : test_airtime_select(who);
}

static void period_set(struct mesh *m, int i, uint16_t ms)
{
	struct onrp_mac_cfg c = m->node[i].dev.ft->cfg;
	const char *why = NULL;

	c.beacon.cluster_period_ms = ms;
	zassert_ok(onrp_node_settings_set(&m->node[i].dev, &c, &why), "%s", why ? why : "");
}

/* The gateway with a period of gw_ms, R1 below it, not started. */
static struct mesh *pair(uint64_t seed, uint16_t gw_ms, bool small_parts)
{
	struct mesh *m;

	world_init(&w, seed, 0);
	if (small_parts) {
		zassert_ok(onrp_airtime_profile_register(&small));
		onrp_airtime_selector_set(small_sel);
	}
	m = mesh_init(&w);
	m->mcs = small_parts ? 1U : 0U;
	m->router_idle_s = 65535;
	(void)mesh_gw(m, 0, 0, TEST_CHANNEL(0));
	(void)mesh_router(m, 30, 0, TEST_CHANNEL(0), TEST_CHANNEL(2));
	forge_init(m, 31, 0);
	mesh_start_node(m, GW);
	period_set(m, GW, gw_ms);
	return m;
}

static struct mesh *linked(uint64_t seed, uint16_t gw_ms, bool small_parts)
{
	struct mesh *m = pair(seed, gw_ms, small_parts);

	mesh_start_node(m, R1);
	mesh_run(m, 90000, 5000);
	zassert_equal(mesh_parent(m, R1), GW);
	zassert_equal(m->node[R1].dev.pt->pt->period, gw_ms / 10U);
	return m;
}

/* R1's windows for two minutes: on the gateway's beacons, a period of ms
 * apart, and no uplink besides its keep-alives. */
static void follows(struct mesh *m, uint16_t ms, const char *what)
{
	const struct onrp_mac *pt = m->node[R1].dev.pt;
	uint32_t heard = pt->stats.beacons, missed = pt->stats.missed, ul = pt->stats.data.tbs;

	onrp_sim_run_for(&w, MS(LOOK_MS));
	heard = pt->stats.beacons - heard;
	missed = pt->stats.missed - missed;
	ul = pt->stats.data.tbs - ul;
	printf("word: %s: R1's period %u frames; in 2 minutes %u beacons heard, %u missed, %u "
	       "uplinks\n", what, pt->pt->period, heard, missed, ul);
	zassert_equal(pt->pt->period, ms / 10U, "the gateway's period");
	zassert_true(heard + 2U >= LOOK_MS / ms, "it hears them: %u", heard);
	zassert_equal(missed, 0, "its windows are on them");
	zassert_true(ul <= LOOK_MS / 10000U + 1U, "nothing to ask: %u uplinks", ul);
	zassert_equal(pt->stats.lost, 0);
}

static void gateway_alone(uint16_t from, uint16_t to, bool small_parts)
{
	struct mesh *m = linked(2, from, small_parts);
	char what[64];

	period_set(m, GW, to);
	/* The beacon announced before the change, one with the new period,
	 * and R1's question. */
	onrp_sim_run_for(&w, MS(from + 2U * to + 1000U));
	snprintf(what, sizeof(what), "the gateway alone %u -> %u ms%s", from, to,
		 small_parts ? ", small parts" : "");
	follows(m, to, what);
}

ZTEST(mesh_word_period, test_gateway_alone)
{
	static const uint16_t ms[][2] = {{2000, 8000}, {8000, 1000}, {8000, 4000},
					 {4000, 8000}, {2000, 1000}, {2000, 1500}};

	for (size_t i = 0; i < ARRAY_SIZE(ms); i++) {
		gateway_alone(ms[i][0], ms[i][1], false);
	}
}

/* The gateway's answers that say the new period are all lost: R1 goes on
 * asking, and is told again. */
ZTEST(mesh_word_period, test_answers_lost)
{
	struct mesh *m = linked(4, 2000, false);
	const struct onrp_mac_pt_state *pt = m->node[R1].dev.pt->pt;
	const int gw = m->node[GW].ix, r1 = m->node[R1].ix;

	period_set(m, GW, 8000);
	for (int t = 0; t < 10000 && pt->d.hint == 0U && pt->period == 200U; t++) {
		onrp_sim_run_for(&w, MS(1));
	}
	zassert_true(pt->d.hint != 0U, "it has heard of it");
	onrp_sim_unicast_block(&w, gw, r1, true);
	onrp_sim_run_for(&w, MS(900));
	zassert_equal(pt->period, 200U, "not told");
	onrp_sim_unicast_block(&w, gw, r1, false);
	onrp_sim_run_for(&w, MS(3000)); /* a window at the old period later */
	follows(m, 8000, "2000 -> 8000 ms, the answers lost for 900 ms");
}

/* New settings for both, first at the gateway or first at R1. */
ZTEST(mesh_word_period, test_both)
{
	static const uint16_t ms[] = {1000, 1500}; /* 1.5 s: every third on R1's old times */

	for (size_t i = 0; i < 2U * ARRAY_SIZE(ms); i++) {
		struct mesh *m = linked(8, 2000, false);
		bool gw_first = i % 2U == 0U;

		period_set(m, gw_first ? GW : R1, ms[i / 2U]);
		mesh_run(m, 20000, 5000);
		period_set(m, gw_first ? R1 : GW, ms[i / 2U]);
		mesh_run(m, 10000, 5000);
		follows(m, ms[i / 2U], gw_first ? "both, the gateway first" : "both, R1 first");
	}
}

/* A period of 8 s at the gateway, 2 s in R1's settings: a beacon that says
 * 2 s is no more right than any other. */
ZTEST(mesh_word_period, test_forged_own_setting)
{
	struct mesh *m = linked(1, 8000, false);

	forge_beacon(m, R1, FORGE_PERIOD_2S);
	zassert_equal(m->node[R1].dev.pt->pt->period, 800, "not from a beacon");
	onrp_sim_run_for(&w, MS(10000));
	follows(m, 8000, "forged 2 s");
}

/* The stranger is there before the gateway's first sealed answer: that one
 * says the right period. */
ZTEST(mesh_word_period, test_forged_before_the_first_answer)
{
	static const enum forge_what what[] = {FORGE_PERIOD_LONG, FORGE_PERIOD_SHORT};

	for (size_t i = 0; i < ARRAY_SIZE(what); i++) {
		struct mesh *m = pair(3, 2000, false);
		const struct onrp_mac *pt = m->node[R1].dev.pt;
		int t;

		mesh_start_node(m, R1);
		for (t = 0; t < 60000 && pt->pt->as.state != ONRP_MAC_ASSOC_DONE; t++) {
			onrp_sim_run_for(&w, MS(1));
		}
		zassert_equal(pt->pt->as.state, ONRP_MAC_ASSOC_DONE);
		forge_beacon(m, R1, what[i]);
		for (t = 0; t < 40 && pt->pt->period != 200U; t++) {
			onrp_sim_run_for(&w, MS(1000));
		}
		printf("word: a forged period before the first answer: right again after %d s\n", t);
		zassert_true(t <= 11, "with the first answer, an ULPeriod later at most: %d s", t);
		mesh_run(m, 10000, 5000);
		follows(m, 2000, "after it");
	}
}

/* The longest period of Table 6.4.2.2-1 (32 s) at the gateway, and joining
 * opened there: R1's cell follows for two of these periods from the
 * gateway's word on (J2), not for a part of one. */
ZTEST(mesh_word_period, test_joining_at_the_longest_period)
{
	struct mesh *m = linked(5, 2000, false);
	const struct onrp_mac *pt = m->node[R1].dev.pt, *ft = m->node[R1].dev.ft;
	int t;

	period_set(m, GW, 32000);
	for (t = 0; t < 200 && pt->pt->period != 3200U; t++) {
		onrp_sim_run_for(&w, MS(1000));
	}
	zassert_equal(pt->pt->period, 3200U, "the gateway's period");
	zassert_ok(onrp_mac_join_open(m->node[GW].dev.ft, ONRP_MAC_JOIN_UNTIL_CLOSED));
	for (t = 0; t < 100 && onrp_mac_join_left_s(ft) == 0U; t++) {
		onrp_sim_run_for(&w, MS(500));
	}
	printf("word: joining at a period of 32 s: open at R1 after %d ms, for %u s\n", 500 * t,
	       onrp_mac_join_left_s(ft));
	zassert_true(onrp_mac_join_left_s(ft) > 32U, "two periods: %u s", onrp_mac_join_left_s(ft));
}

ZTEST(mesh_word_period, test_no_room_in_the_answer)
{
	gateway_alone(2000, 1000, true);
	gateway_alone(2000, 4000, true);
}

ZTEST_SUITE(mesh_word_period, NULL, NULL, NULL, NULL, NULL);
