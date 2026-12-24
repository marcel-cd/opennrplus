// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * What a parent says for real reaches its children (rules S1, L1, J2): a
 * beacon that says something new makes a router ask, the sealed answer
 * tells it. A gateway and two routers in a row.
 *  - Joining opened and closed at the gateway reaches the edge within
 *    about a beacon period a level; a gateway that goes silent closes it
 *    there too.
 *  - The gateway's "no route", a route again and its sink; another cost
 *    comes with the next uplink's answer, the router does not ask for it.
 *  - The same with parents that never give their route or joining sealed
 *    (another make's): from the beacons alone.
 *  - A question stays until a control answer came.
 * Its beacon period: test_mesh_word_period.c; in an update's transfer:
 * test_mesh_word_xfer.c; "no route" down a line: test_mesh_noroute.c.
 */

#include <stdio.h>

#include <zephyr/ztest.h>

#include <onrp/node_net.h>

#include "mesh_net.h"
#include "scenario.h"

#define GW 0
#define R1 1
#define R2 2

#define LEVEL_MS 2600U /* a beacon period (2 s), the ask, the clocks' spread */
#define KEEPALIVE_MS 10000U /* keepalive.ul_period_s */

static struct onrp_sim w;
static bool mute; /* no parent says anything sealed but data and T2 */

/* 10 ms. A mute parent's sealed word: forgotten before the next beacon. */
static void step(struct mesh *m)
{
	for (int t = 0; t < 5; t++) {
		onrp_sim_run_for(&w, MS(2));
		for (int i = R1; mute && i < m->n; i++) {
			struct onrp_mac_pt_data *d = &m->node[i].dev.pt->pt->d;

			d->vouched = d->join_said = d->cb_said = false;
			d->hint = 0;
		}
	}
}

static struct mesh *chain(uint64_t seed)
{
	struct mesh *m;

	world_init(&w, seed, 0);
	m = mesh_init(&w);
	m->router_idle_s = 65535;
	(void)mesh_gw(m, 0, 0, TEST_CHANNEL(0));
	(void)mesh_router(m, 30, 0, TEST_CHANNEL(0), TEST_CHANNEL(2));
	(void)mesh_router(m, 60, 0, TEST_CHANNEL(2), TEST_CHANNEL(4));
	mesh_start(m);
	mesh_run(m, 60000, 5000);
	zassert_equal(mesh_parent(m, R1), GW);
	zassert_equal(mesh_parent(m, R2), R1);
	return m;
}

static bool joining(const struct mesh *m, int i)
{
	return onrp_mac_join_left_s(m->node[i].dev.ft) != 0U;
}

/* The time until joining is `open` at R1 and R2, ms (at most 20 s). */
static void follow(struct mesh *m, bool open, uint32_t ms[2])
{
	uint64_t t0 = onrp_sim_now(&w);

	ms[0] = ms[1] = UINT32_MAX;
	for (int t = 0; t < 2000 && (ms[0] == UINT32_MAX || ms[1] == UINT32_MAX); t++) {
		step(m);
		for (int i = 0; i < 2; i++) {
			if (ms[i] == UINT32_MAX && joining(m, R1 + i) == open) {
				ms[i] = (uint32_t)((onrp_sim_now(&w) - t0) / ONRP_PHY_TICKS_PER_MS);
			}
		}
	}
}

ZTEST(mesh_word, test_joining_two_levels)
{
	uint32_t worst[2][2] = {0};

	for (uint64_t seed = 1; seed <= 5; seed++) {
		struct mesh *m = chain(seed);

		for (int k = 0; k < 4; k++) {
			bool open = k % 2 == 0;
			uint32_t ms[2];

			onrp_sim_run_for(&w, MS(10300 + 370 * k));
			zassert_ok(onrp_mac_join_open(m->node[GW].dev.ft,
						      open ? ONRP_MAC_JOIN_UNTIL_CLOSED : 0U));
			follow(m, open, ms);
			for (int i = 0; i < 2; i++) {
				worst[open][i] = MAX(worst[open][i], ms[i]);
			}
			/* It stays so. */
			for (int s = 0; s < 20; s++) {
				onrp_sim_run_for(&w, MS(1000));
				zassert_equal(joining(m, R1), open);
				zassert_equal(joining(m, R2), open);
			}
		}
		mesh_check(m);
	}
	printf("word: joining opened at the gateway: at R1 within %u ms, R2 %u ms; closed: %u, "
	       "%u ms\n", worst[1][0], worst[1][1], worst[0][0], worst[0][1]);
	zassert_true(worst[1][0] <= LEVEL_MS && worst[0][0] <= LEVEL_MS, "a period at R1");
	zassert_true(worst[1][1] <= 2U * LEVEL_MS && worst[0][1] <= 2U * LEVEL_MS, "two at R2");
}

/* The gateway dies with joining open: nothing holds it open below. */
ZTEST(mesh_word, test_joining_ends_with_the_parent)
{
	struct mesh *m = chain(6);
	uint32_t ms[2];

	zassert_ok(onrp_mac_join_open(m->node[GW].dev.ft, ONRP_MAC_JOIN_UNTIL_CLOSED));
	onrp_sim_run_for(&w, MS(20000));
	zassert_true(joining(m, R1) && joining(m, R2));
	mesh_stop_node(m, GW);
	follow(m, false, ms);
	printf("word: the gateway gone: joining closed at R1 after %u ms, at R2 %u ms\n", ms[0],
	       ms[1]);
	zassert_true(ms[0] <= 5000U, "two periods at R1");
	zassert_true(ms[1] <= 5000U + 2U * LEVEL_MS, "and on at R2");
}

static uint32_t asked; /* steps of until_cost() with a question open */

/* The time until R1's cell shows the gateway's cost and its link's, ms. */
static uint32_t until_cost(struct mesh *m, uint8_t gw_cost, bool route)
{
	const struct onrp_mac_ft_state *r = m->node[R1].dev.ft->ft;
	uint32_t t;

	asked = 0;

	zassert_ok(onrp_mac_ft_route_set(m->node[GW].dev.ft, MESH_GW_ID, gw_cost));
	for (t = 0; t < 20000U; t += 10U) {
		if (route ? r->route_cost >= gw_cost + 8U && r->route_cost <= gw_cost + 24U
			  : r->route_cost == 255U) {
			break;
		}
		step(m);
		asked += m->node[R1].dev.pt->pt->d.hint != 0U;
	}
	return t;
}

/* cost_ms: the time another cost may take. */
static void route(struct mesh *m, uint32_t cost_ms)
{
	const struct onrp_mac_pt_state *pt = m->node[R1].dev.pt->pt;
	uint32_t up, none, back;

	up = until_cost(m, 40, true);
	zassert_equal(asked, 0, "another cost is no question");
	none = until_cost(m, 255, false);
	onrp_sim_run_for(&w, MS(3000));
	back = until_cost(m, 0, true);
	printf("word: the gateway's cost 40 at R1 after %u ms, no route %u ms, a route again "
	       "%u ms\n", up, none, back);
	zassert_true(up <= cost_ms && none <= LEVEL_MS && back <= LEVEL_MS);

	zassert_ok(onrp_mac_ft_route_set(m->node[GW].dev.ft, 0x00000777U, 0));
	for (uint32_t t = 0; t < LEVEL_MS; t += 10U) {
		step(m);
	}
	zassert_equal(pt->ft.route_sink, 0x00000777U, "its other sink");
	zassert_equal(m->node[R1].dev.pt->stats.lost, 0);
	zassert_equal(m->node[R2].dev.pt->stats.lost, 0);
	mesh_check(m);
}

ZTEST(mesh_word, test_route)
{
	route(chain(7), KEEPALIVE_MS + LEVEL_MS);
}

ZTEST(mesh_word, test_parent_without_a_sealed_word)
{
	struct mesh *m = chain(9);
	uint32_t open[2], closed[2];

	mute = true;
	step(m);
	zassert_ok(onrp_mac_join_open(m->node[GW].dev.ft, ONRP_MAC_JOIN_UNTIL_CLOSED));
	follow(m, true, open);
	zassert_ok(onrp_mac_join_open(m->node[GW].dev.ft, 0));
	follow(m, false, closed);
	printf("word: none sealed: joining open after %u and %u ms, closed %u and %u ms\n", open[0],
	       open[1], closed[0], closed[1]);
	zassert_true(open[0] <= LEVEL_MS && closed[0] <= LEVEL_MS);
	zassert_true(open[1] <= 2U * LEVEL_MS && closed[1] <= 2U * LEVEL_MS);
	route(m, LEVEL_MS);
}

/* R1 asks and is answered by a downlink, which says nothing of the cell:
 * it asks again. */
ZTEST(mesh_word, test_a_downlink_answers_no_question)
{
	static const uint8_t p[8] = {1};
	uint32_t first = 0;

	for (uint64_t seed = 1; seed <= 4; seed++) {
		struct mesh *m = chain(seed + 30);
		struct mesh_node *r = &m->node[R1];
		const struct onrp_mac_pt_state *pt = r->dev.pt->pt;
		uint32_t dl = r->dl_got;
		int t;

		zassert_ok(onrp_mac_ft_route_set(m->node[GW].dev.ft, MESH_GW_ID, 255));
		for (t = 0; t < 3000 && pt->d.hint == 0U; t++) {
			onrp_sim_run_for(&w, MS(1));
		}
		zassert_true(pt->d.hint != 0U, "a beacon says no route");
		zassert_true(onrp_node_send(&m->node[GW].dev, r->long_id, ONRP_NODE_ENDPOINT_APP,
					    ONRP_NODE_QOS_0, p, sizeof(p)) > 0);
		for (t = 0; t < 1000 && pt->d.hint != 0U; t++) {
			onrp_sim_run_for(&w, MS(1));
			first += r->dl_got != dl && pt->ft.route_cost != 255U;
		}
		zassert_equal(pt->ft.route_cost, 255, "asked until it was told");
		zassert_equal(r->dl_got, dl + 1U);
	}
	printf("word: a downlink came first, the answer %u ms after it on average\n", first / 4U);
	zassert_true(first != 0U, "it came first");
}

static void before(void *f)
{
	ARG_UNUSED(f);
	mute = false;
}

ZTEST_SUITE(mesh_word, NULL, NULL, before, NULL, NULL);
