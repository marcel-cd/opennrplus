// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * Plan 4.5c-1: the gateway restarts (rules L1, H1, T3 a-c). The gateway;
 * router A near it; leaf L1 that hears only A; leaf L2 next to the
 * gateway. The gateway goes off and comes back — after 10 s, after 60 s,
 * and on another channel. A says "no route" and holds L1 while it
 * searches in the time its cell leaves; it finds the gateway's new grid
 * and associates there with its cell kept. L2 searches on its own. Every
 * run: no overlap, nothing late, no window refused; no loop; in the end
 * every node has a parent again. And "no route" down two routers
 * without traffic (4.5c-2).
 */

#include <stdio.h>

#include <zephyr/ztest.h>

#include "mesh_net.h"
#include "scenario.h"

#define GW 0
#define A  1
#define L1 2
#define L2 3

static struct onrp_sim w;

static struct mesh *setup(uint64_t seed)
{
	struct mesh *m;

	world_init(&w, seed, 0);
	m = mesh_init(&w);
	m->router_idle_s = 65535; /* A stays a router */
	(void)mesh_gw(m, 0, 0, TEST_CHANNEL(0));
	(void)mesh_capable(m, 40, 0, 0, 0);
	(void)mesh_leaf(m, 90, 0, 0);
	(void)mesh_leaf(m, 20, 20, 0);
	onrp_sim_link_loss_set(&w, m->node[GW].ix, m->node[L1].ix, ONRP_SIM_LOSS_BLOCKED);
	for (int i = 0; i < m->n; i++) {
		zassert_ok(onrp_sim_node_clock_set(&w, m->node[i].ix, 333U * (uint64_t)i,
						   ONRP_SIM_PPM((i * 7) % 21 - 10)));
	}
	mesh_start(m);
	for (int s = 0; s < 300 && mesh_parent(m, L1) != A; s += 10) {
		mesh_run(m, 10000, 5000);
	}
	zassert_equal(mesh_parent(m, L1), A, "L1 under A");
	mesh_run(m, 20000, 5000);
	return m;
}

/* Off for `off_ms`, back on `channel` (0: its own); then until all are
 * back. Returns A's time without the gateway, ms. */
static uint64_t restart(struct mesh *m, uint32_t off_ms, uint16_t channel, const char *what)
{
	uint64_t t0 = onrp_sim_now(&w), back = 0;

	mesh_stop_node(m, GW);
	mesh_run(m, off_ms, 5000);
	if (channel != 0) {
		struct onrp_mac_cfg c = m->node[GW].dev.ft->cfg;

		c.radio.channel = channel;
		zassert_ok(onrp_mac_config_set(m->node[GW].dev.ft, &c));
	}
	mesh_start_node(m, GW);
	for (int s = 0; s < 400 && (mesh_parent(m, A) != GW || mesh_parent(m, L2) != GW ||
				    mesh_parent(m, L1) < 0); s += 5) {
		mesh_run(m, 5000, 5000);
	}
	back = m->node[A].assoc_at > t0 ? m->node[A].assoc_at - t0 : 0;
	printf("mesh restart, %s: A back after %llu ms (let go %u), L1 lost %u under %d, "
	       "L2 back after %llu ms\n",
	       what, (unsigned long long)(back / ONRP_PHY_TICKS_PER_MS),
	       (unsigned int)m->node[A].dev.ft->stats.let_go, (unsigned int)m->node[L1].dev.pt->stats.lost,
	       mesh_parent(m, L1),
	       (unsigned long long)((m->node[L2].assoc_at - t0) / ONRP_PHY_TICKS_PER_MS));
	zassert_equal(mesh_parent(m, A), GW, "%s: A back with the gateway", what);
	zassert_equal(mesh_parent(m, L2), GW, "%s: L2 back", what);
	zassert_true(mesh_parent(m, L1) >= 0, "%s: L1 with a parent", what);
	zassert_equal(mesh_loops(m), 0);
	mesh_run(m, 20000, 5000);
	mesh_check(m);
	zassert_equal(onrp_sim_overflows(&w), 0);
	return back;
}

ZTEST(mesh_restart, test_10s)
{
	struct mesh *m = setup(111);

	(void)restart(m, 10000, 0, "10 s");
	zassert_equal(m->node[L1].dev.pt->stats.lost, 0, "L1 held through it");
	zassert_equal(m->node[A].dev.ft->stats.let_go, 0);
}

ZTEST(mesh_restart, test_60s)
{
	(void)restart(setup(112), 60000, 0, "60 s");
}

ZTEST(mesh_restart, test_other_channel)
{
	struct mesh *m = setup(113);

	(void)restart(m, 10000, TEST_CHANNEL(3), "10 s, another channel");
	zassert_equal(m->node[L1].dev.pt->stats.lost, 0, "L1 held through it");
}

/* Until node i's cost is (or is no longer, `no` false) "no route",
 * without any traffic; 0 if not within `ms`. */
static uint64_t until_cost(struct mesh *m, int i, bool no, uint32_t ms)
{
	for (uint32_t t = 0; t < ms; t += 100) {
		if ((m->node[i].dev.ft->ft.route_cost == ONRP_MAC_ROUTE_COST_NO) == no) {
			return onrp_sim_now(&w);
		}
		onrp_sim_run_for(&w, MS(100));
	}
	return 0;
}

/* 4.5c-2: a router follows its parent's beacons (CB_M 0, -4 6.4.3.18),
 * so the cost — "no route" too (rule L1) — comes down a level within a
 * beacon period, with no traffic at all. The gateway; router A; router
 * B that hears only A; leaf L that hears only B. */
ZTEST(mesh_restart, test_no_route_down)
{
	struct mesh *m;
	uint64_t t0, ta, tb;

	world_init(&w, 114, 0);
	m = mesh_init(&w);
	m->router_idle_s = 65535;
	(void)mesh_gw(m, 0, 0, TEST_CHANNEL(0));
	(void)mesh_capable(m, 40, 0, 0, 0);
	(void)mesh_capable(m, 90, 0, 0, 0);
	(void)mesh_leaf(m, 140, 0, 0);
	onrp_sim_link_loss_set(&w, m->node[GW].ix, m->node[2].ix, ONRP_SIM_LOSS_BLOCKED);
	onrp_sim_link_loss_set(&w, m->node[GW].ix, m->node[3].ix, ONRP_SIM_LOSS_BLOCKED);
	onrp_sim_link_loss_set(&w, m->node[A].ix, m->node[3].ix, ONRP_SIM_LOSS_BLOCKED);
	mesh_start(m);
	for (int s = 0; s < 400 && mesh_parent(m, 3) != 2; s += 10) {
		mesh_run(m, 10000, 5000);
	}
	zassert_equal(mesh_parent(m, 3), 2, "L under B, B a router");
	mesh_run(m, 20000, 5000);

	uint8_t ca = m->node[A].dev.ft->ft.route_cost, cb = m->node[2].dev.ft->ft.route_cost;

	t0 = onrp_sim_now(&w);
	mesh_stop_node(m, GW);
	ta = until_cost(m, A, true, 30000);
	tb = until_cost(m, 2, true, 5000);
	zassert_true(ta != 0 && tb != 0, "no route at A and B");
	printf("mesh no route down: costs A %u, B %u; the gateway off — A no route after %llu ms, "
	       "B %llu ms after A\n",
	       ca, cb, (unsigned long long)((ta - t0) / ONRP_PHY_TICKS_PER_MS),
	       (unsigned long long)((tb - ta) / ONRP_PHY_TICKS_PER_MS));
	zassert_true(tb - ta <= MS(2500), "B within a beacon period");
	mesh_start_node(m, GW);
	ta = until_cost(m, A, false, 120000);
	tb = until_cost(m, 2, false, 5000);
	zassert_true(ta != 0 && tb != 0, "a route again at A and B");
	printf("mesh no route down: the gateway back — A a route again (cost %u), B (cost %u) "
	       "%llu ms after A; L lost %u\n",
	       m->node[A].dev.ft->ft.route_cost, m->node[2].dev.ft->ft.route_cost,
	       (unsigned long long)((tb - ta) / ONRP_PHY_TICKS_PER_MS),
	       (unsigned int)m->node[3].dev.pt->stats.lost);
	zassert_true(tb - ta <= MS(2500), "B within a beacon period");
	zassert_equal(m->node[3].dev.pt->stats.lost, 0, "L held");
	zassert_equal(mesh_loops(m), 0);
	mesh_run(m, 20000, 5000);
	mesh_check(m);
	zassert_equal(onrp_sim_overflows(&w), 0);
}

ZTEST_SUITE(mesh_restart, NULL, NULL, NULL, NULL, NULL);
