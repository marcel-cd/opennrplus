// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * A router's reports to its parent (rules E1, F1: an Association Request
 * with the parent's Beacon Nonce, through its door) while a stranger's
 * beacons (forge.h) take the place of the parent's: with a nonce it never
 * sent — the parent refuses, "security error" — or with a door where it
 * does not listen — nobody answers.
 *  - A router with a child has a new channel to report: its cell runs on,
 *    its child stays; the report arrives once the stranger is gone.
 *  - A node made a router reports it: with the stranger gone it routes.
 *  - Tries in a row are bounded, then it pauses. While it does, beacons
 *    without a Random Access Resource IE end nothing: no random access
 *    runs that could fail (5.3.3).
 */

#include <stdio.h>

#include <zephyr/ztest.h>

#include "forge.h"
#include "scenario.h"

#define R 1
#define L 2

static struct onrp_sim w;

static struct mesh *setup(uint64_t seed)
{
	struct mesh *m;

	world_init(&w, seed, 0);
	m = mesh_init(&w);
	m->router_idle_s = 65535;
	(void)mesh_gw(m, 0, 0, TEST_CHANNEL(0));
	(void)mesh_capable(m, 30, 0, 0, 0);
	(void)mesh_leaf(m, 60, 0, 0);
	onrp_sim_link_loss_set(&w, m->node[0].ix, m->node[L].ix, ONRP_SIM_LOSS_BLOCKED);
	forge_init(m, 31, 0);
	mesh_start(m);
	return m;
}

static void until_leaf(struct mesh *m)
{
	for (int s = 0; s < 600 && mesh_parent(m, L) != R; s += 5) {
		mesh_run(m, 5000, 5000);
	}
	zassert_equal(mesh_parent(m, L), R, "L under R");
}

/* The channel of R's cell as the gateway knows it, 0: no router child. */
static uint16_t told(const struct mesh *m)
{
	const struct onrp_mac_ft_state *gw = m->node[0].dev.ft->ft;

	for (unsigned int i = 0; i < ONRP_MAC_CHILD_MAX; i++) {
		if (gw->child[i].used && gw->child[i].long_id == m->node[R].long_id) {
			return gw->child[i].ft_mode ? gw->child[i].cell : 0U;
		}
	}
	return 0;
}

/* R with its child L, a while later. */
static struct mesh *with_leaf(uint64_t seed)
{
	struct mesh *m = setup(seed);

	until_leaf(m);
	mesh_run(m, 30000, 5000);
	onrp_sim_run_for(&w, MS(3000));
	return m;
}

/* R's cell changes to channel 8: one more thing to report. */
static void move(struct mesh *m)
{
	struct onrp_mac *ft = m->node[R].dev.ft;
	uint16_t was = ft->ft->carrier;

	zassert_ok(onrp_mac_ft_channel_move(ft, TEST_CHANNEL(8)));
	for (int s = 0; s < 60 && ft->ft->carrier == was; s++) {
		mesh_run(m, 1000, 1000);
	}
	zassert_equal(ft->ft->carrier, TEST_CHANNEL(8), "R's cell moved");
}

/* R's cell has moved to another channel; the stranger for a minute from
 * then on. */
static void new_channel(enum forge_what what, const char *name)
{
	struct mesh *m = with_leaf(11);
	const struct onrp_mac *pt = m->node[R].dev.pt, *gw = m->node[0].dev.ft;
	const struct onrp_mac *ft = m->node[R].dev.ft;
	uint32_t stopped = 0, lost0, req0, tx0, l0, seq0;
	int s;

	lost0 = pt->stats.lost + m->node[L].dev.pt->stats.lost;
	l0 = m->node[L].got;
	seq0 = m->node[L].seq;
	move(m);
	req0 = gw->stats.assoc_req;
	tx0 = pt->stats.ra_tx;
	for (int i = 0; i < 30; i++) {
		forge_beacon(m, R, what);
		mesh_run(m, 1000, 1000);
		stopped += !ft->running;
	}
	uint32_t asked = pt->stats.ra_tx - tx0;
	uint16_t during = told(m);

	for (s = 0; s < 90 && told(m) != TEST_CHANNEL(8); s++) {
		mesh_run(m, 1000, 1000);
		stopped += !ft->running;
	}
	onrp_sim_run_for(&w, MS(3000));
	printf("forged %s, a new channel to report: cell stopped %u s, links lost %u, the gateway "
	       "heard %u requests, knew channel %u after it, %u %d s later; L's reports %u of %u; "
	       "%u requests under it\n",
	       name, stopped, pt->stats.lost + m->node[L].dev.pt->stats.lost - lost0,
	       gw->stats.assoc_req - req0, during, told(m), s, m->node[L].got - l0,
	       m->node[L].seq - seq0, asked);
	zassert_equal(stopped, 0, "its cell runs on");
	zassert_equal(pt->stats.lost + m->node[L].dev.pt->stats.lost, lost0, "no link lost");
	zassert_equal(mesh_parent(m, L), R, "its child stays");
	zassert_equal(m->node[L].got - l0, m->node[L].seq - seq0, "and is heard");
	zassert_equal(told(m), TEST_CHANNEL(8), "the report arrives");
	zassert_true(s <= 75, "soon after the stranger is gone: %d s", s);
	mesh_check(m);
}

ZTEST(mesh_forged_role, test_channel_report_nonce)
{
	new_channel(FORGE_NONCE, "nonce");
}

ZTEST(mesh_forged_role, test_channel_report_door)
{
	new_channel(FORGE_DOOR, "door");
}

/* Doors where the gateway does not listen until R pauses, then a minute of
 * beacons without any. */
ZTEST(mesh_forged_role, test_pause_without_a_door)
{
	struct mesh *m = with_leaf(11);
	const struct onrp_mac *pt = m->node[R].dev.pt;
	uint32_t lost0, noroute = 0, l0 = m->node[L].got, seq0 = m->node[L].seq;

	move(m);
	for (int i = 0; i < 40 && pt->pt->as.mode_change != MAC_MODE_NONE; i++) {
		forge_beacon(m, R, FORGE_DOOR);
		mesh_run(m, 1000, 1000);
	}
	zassert_equal(pt->pt->as.mode_change, MAC_MODE_NONE, "it pauses");
	zassert_true(m->node[R].dev.ft->running, "a router all the same");
	lost0 = pt->stats.lost + pt->stats.syncs;
	for (int i = 0; i < 25; i++) {
		forge_beacon(m, R, FORGE_NO_RACH);
		mesh_run(m, 1000, 1000);
		noroute += m->node[R].dev.ft->ft->route_cost == 255U;
	}
	onrp_sim_run_for(&w, MS(3000));
	printf("forged beacons without a door in the pause: R's parent lost or found again %u times, "
	       "no route in %u of 25 looks, L's reports %u of %u\n",
	       pt->stats.lost + pt->stats.syncs - lost0, noroute, m->node[L].got - l0,
	       m->node[L].seq - seq0);
	zassert_equal(pt->stats.lost + pt->stats.syncs, lost0, "R keeps its parent");
	zassert_equal(noroute, 0, "and its route");
	zassert_equal(m->node[L].got - l0, m->node[L].seq - seq0, "L is heard");
	mesh_check(m);
}

/* The parent made R a router; the stranger from its request to report it
 * on, for a minute. */
ZTEST(mesh_forged_role, test_new_router)
{
	struct mesh *m = setup(12);
	const struct onrp_mac *pt = m->node[R].dev.pt;
	uint32_t lost0, tx0, made0;
	uint64_t end;
	int s;

	for (s = 0; s < 3000 && pt->pt->as.mode_change == MAC_MODE_NONE; s++) {
		onrp_sim_run_for(&w, MS(100));
	}
	zassert_true(pt->pt->as.mode_change != MAC_MODE_NONE, "it has its role to report");
	lost0 = pt->stats.lost;
	tx0 = pt->stats.ra_tx;
	made0 = pt->stats.appointed;
	end = onrp_sim_now(&w) + MS(60000);
	while (onrp_sim_now(&w) < end) { /* it hears none while it pauses (CB_M 1) */
		forge_beacon(m, R, FORGE_NONCE);
	}
	uint32_t asked = pt->stats.ra_tx - tx0;
	for (s = 0; s < 90 && told(m) == 0U; s++) {
		onrp_sim_run_for(&w, MS(1000));
	}
	uint32_t again = pt->stats.appointed - made0;

	printf("forged nonce, a new router: %u requests, the role given back and taken again %u "
	       "times, a router %d s after the stranger went, links lost %u\n", asked, again, s,
	       pt->stats.lost - lost0);
	zassert_equal(again, 0, "it keeps the role");
	zassert_true(asked >= 2U && asked <= 8U, "bounded tries, then a pause: %u", asked);
	zassert_true(told(m) != 0U, "the gateway knows its cell");
	zassert_equal(pt->stats.lost, lost0, "no link lost");
	until_leaf(m);
	mesh_check(m);
}

ZTEST_SUITE(mesh_forged_role, NULL, NULL, NULL, NULL, NULL);
