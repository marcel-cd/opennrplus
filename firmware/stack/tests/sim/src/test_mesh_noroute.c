// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * "No route" goes down a line of three routers A, B, C (rules L1, S1): the
 * gateway loses its backend; each router hears its parent say it, asks and
 * is told. A level takes a Cluster Beacon period and at most two of the
 * router's slots more.
 *  - A takes no parent with a higher route cost before the last of the
 *    possible levels knows it, however rarely the routers' slots come.
 *  - The same with parents that seal their answers once, an uplink ahead,
 *    and say neither joining nor their beacon period in them (firmware
 *    before these were there).
 */

#include <stdio.h>

#include <zephyr/ztest.h>

#include "../../../src/mac/core/assoc_priv.h"
#include "mesh_net.h"
#include "scenario.h"

#define GW 0
#define A  1
#define C  3

#define PERIOD_MS 2000U
#define LEVELS    8U /* mesh.router_max_cost / 8 */

static struct onrp_sim w;

static struct onrp_airtime_profile routers = {
	.id = 5,
	.name = "slow_router",
	.label = "Routers, fewer slots",
	.link = {.length = ONRP_AIRTIME_LENGTH_NETWORK, .listen_every = 1},
};

static const struct onrp_airtime_profile *sel(const struct onrp_airtime_who *who)
{
	return who->ft_mode ? &routers : test_airtime_select(who);
}

/* The gateway and three routers, a slot each every rep frames. */
static struct mesh *line(uint64_t seed, uint8_t rep)
{
	struct mesh *m;

	world_init(&w, seed, 0);
	routers.link.repetition = rep;
	zassert_ok(onrp_airtime_profile_register(&routers));
	onrp_airtime_selector_set(sel);
	m = mesh_init(&w);
	m->router_idle_s = 65535;
	(void)mesh_gw(m, 0, 0, TEST_CHANNEL(0));
	for (int i = 0; i < 3; i++) {
		(void)mesh_router(m, 30 * (i + 1), 0, TEST_CHANNEL(2 * i), TEST_CHANNEL(2 * i + 2));
	}
	mesh_start(m);
	mesh_run(m, 120000, 5000);
	for (int i = A; i <= C; i++) {
		zassert_equal(mesh_parent(m, i), i - 1);
	}
	onrp_sim_run_for(&w, MS(1000 + 370 * seed));
	return m;
}

/* Parents that never build an answer again before its uplink, as if it
 * said what is so already; their children know nothing sealed but the
 * route. */
static void old_parents(struct mesh *m)
{
	for (int i = GW; i < C; i++) {
		struct onrp_mac_ft_state *ft = m->node[i].dev.ft->ft;
		struct onrp_mac_pt_data *d = &m->node[i + 1].dev.pt->pt->d;

		for (unsigned int k = 0; k < ONRP_MAC_CHILD_MAX; k++) {
			ft->child[k].d.word.route.route_cost = ft->route_cost;
			ft->child[k].d.cb_tell = 0;
		}
		d->join_said = d->cb_said = false;
	}
}

/* May A take a parent it hears with a route cost higher than its own was? */
static bool takes_higher(const struct mesh *m)
{
	const struct onrp_mac *pt = m->node[A].dev.pt;
	const struct onrp_mac_ft_seen higher = {
		.long_id = 0x00000999U,
		.route_cost = (uint8_t)(m->node[A].dev.ft->ft->last_cost + 8U),
	};

	return mac_pt_allowed(pt, &higher);
}

static void down(uint8_t rep, bool old)
{
	uint32_t worst[C + 1] = {0}, all = 0, wait = 0;

	for (uint64_t seed = 1; seed <= 8; seed++) {
		struct mesh *m = line(seed + 20, rep);
		uint32_t at[C + 1] = {0}, t;

		zassert_ok(onrp_mac_ft_route_set(m->node[GW].dev.ft, MESH_GW_ID, 255));
		for (t = 1; t < 60000U && at[C] == 0; t++) {
			if (old) {
				old_parents(m);
			}
			onrp_sim_run_for(&w, MS(1));
			for (int i = A; i <= C; i++) {
				if (at[i] == 0 && m->node[i].dev.ft->ft->route_cost == 255U) {
					at[i] = t;
				}
			}
			zassert_true(at[A] == 0 || !takes_higher(m), "C knows nothing yet");
		}
		for (int i = A; i <= C; i++) {
			worst[i] = MAX(worst[i], at[i] - at[i - 1]);
		}
		all = MAX(all, at[C] - at[A]);
		for (; t < 120000U && !takes_higher(m); t += 100U) {
			onrp_sim_run_for(&w, MS(100));
		}
		wait = MAX(wait, t - at[A]);
	}
	printf("word: no route, a slot every %u frames%s: A after %u ms, B +%u, C +%u; A to C %u "
	       "ms, A takes a higher cost after %u ms\n", rep, old ? ", old parents" : "", worst[A],
	       worst[A + 1], worst[C], all, wait);
	for (int i = A; i <= C; i++) {
		zassert_true(worst[i] <= PERIOD_MS + 2U * 10U * rep, "level %d: %u ms", i, worst[i]);
		zassert_true(wait >= LEVELS * worst[i], "A waits for as many as there may be");
	}
	zassert_true(wait <= LEVELS * (PERIOD_MS + 3U * 10U * rep) + 200U, "but not for ever");
}

ZTEST(mesh_noroute, test_every_level)
{
	down(10, false);
}

ZTEST(mesh_noroute, test_few_slots)
{
	down(100, false);
	down(250, false);
}

ZTEST(mesh_noroute, test_old_parents)
{
	down(10, true);
}

ZTEST_SUITE(mesh_noroute, NULL, NULL, NULL, NULL, NULL);
