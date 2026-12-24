// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * Forged beacons (rule S1): a gateway, a router R with a leaf L behind
 * it, all joined; a stranger next to R sends Cluster Beacons in the
 * gateway's name (forge.h) with one field changed — once, then in place
 * of every one of the gateway's for a minute. R believes its parent's
 * sealed answers only: no link lost, its route, its joining, its cell, its
 * channel and its parent's times as before, the reports go on, and it asks
 * its parent at most once a beacon.
 */

#include <stdio.h>

#include <zephyr/ztest.h>

#include "forge.h"
#include "scenario.h"

#define R 1
#define L 2

#define MINUTE 30 /* beacons: one every 2 s */

static struct onrp_sim w;

/* What R shows, looked at after every beacon and each second after. */
struct result {
	uint32_t lost;           /* links lost, R and L */
	uint32_t cost_lo, cost_hi;
	uint32_t other_sink;     /* times it took another sink */
	uint32_t join, looks;    /* times joining was open at R, of how many */
	uint32_t moved;          /* times its parent's channel, Short RD ID, HARQ
				  * delay or period was another one */
	uint32_t stopped;        /* times its cell did not run */
	uint32_t got_r, got_l;   /* reports at the gateway ... */
	uint32_t sent;           /* ... of as many each */
	uint32_t ul;             /* R's uplinks (transport blocks) */
};

static struct mesh *setup(uint64_t seed, bool join)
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
	if (join) {
		zassert_ok(onrp_mac_join_open(m->node[0].dev.ft, ONRP_MAC_JOIN_UNTIL_CLOSED));
	}
	for (int s = 0; s < 400 && mesh_parent(m, L) != R; s += 10) {
		mesh_run(m, 10000, 5000);
	}
	zassert_equal(mesh_parent(m, L), R, "L under R");
	mesh_run(m, 30000, 5000);
	onrp_sim_run_for(&w, MS(3000)); /* the last reports arrive */
	return m;
}

static void look(const struct mesh *m, const struct onrp_mac_pt_state *was, struct result *r)
{
	const struct onrp_mac *ft = m->node[R].dev.ft;
	const struct onrp_mac_pt_state *pt = m->node[R].dev.pt->pt;

	r->looks++;
	r->cost_lo = MIN(r->cost_lo, ft->ft->route_cost);
	r->cost_hi = MAX(r->cost_hi, ft->ft->route_cost);
	r->other_sink += ft->ft->route_sink != MESH_GW_ID || pt->ft.route_sink != MESH_GW_ID;
	r->join += onrp_mac_join_left_s(ft) != 0U;
	r->stopped += !ft->running;
	r->moved += pt->ft.carrier != was->ft.carrier || pt->ft.short_id != was->ft.short_id ||
		    pt->ra.ft_delay != was->ra.ft_delay || pt->period != was->period;
}

static uint32_t lost(const struct mesh *m)
{
	return m->node[R].dev.pt->stats.lost + m->node[L].dev.pt->stats.lost;
}

/* `times` beacons in a row, a report of each node after every one, then
 * 30 s without. */
static struct result run(enum forge_what what, const char *name, int times)
{
	struct mesh *m = setup(1, what == FORGE_JOIN_CLOSED);
	const struct onrp_mac *pt = m->node[R].dev.pt;
	const struct onrp_mac_pt_state was = *pt->pt;
	struct result r = {.cost_lo = 255};
	uint32_t lost0 = lost(m), ul0 = pt->stats.data.tbs;
	uint32_t r0 = m->node[R].got, l0 = m->node[L].got;

	for (int i = 0; i < times; i++) {
		forge_beacon(m, R, what);
		look(m, &was, &r);
		mesh_run(m, 1000, 1000);
		look(m, &was, &r);
	}
	for (int s = 0; s < 30; s++) {
		mesh_run(m, 1000, 1000);
		look(m, &was, &r);
	}
	onrp_sim_run_for(&w, MS(3000));
	r.lost = lost(m) - lost0;
	r.got_r = m->node[R].got - r0;
	r.got_l = m->node[L].got - l0;
	r.sent = (uint32_t)times + 30U;
	r.ul = pt->stats.data.tbs - ul0;
	printf("forged %-12s x%-2d: links lost %u, R's cost %u..%u, other sink %u, joining open %u "
	       "of %u, parent's times/ID other %u, cell stopped %u, reports R %u L %u of %u, R's "
	       "uplinks %u\n",
	       name, times, r.lost, r.cost_lo, r.cost_hi, r.other_sink, r.join, r.looks, r.moved,
	       r.stopped, r.got_r, r.got_l, r.sent, r.ul);
	return r;
}

/* As without the stranger; plain: that run. */
static void same(const struct result *r, const struct result *plain, int times, bool join)
{
	zassert_equal(r->lost, 0, "no link lost");
	zassert_equal(r->cost_lo, plain->cost_lo, "its route cost stays");
	zassert_equal(r->cost_hi, plain->cost_hi, "its route cost stays");
	zassert_equal(r->other_sink, 0, "its sink stays");
	zassert_equal(r->join, join ? r->looks : 0U, "its joining stays");
	zassert_equal(r->moved, 0, "its parent's channel, Short RD ID, delay, period stay");
	zassert_equal(r->stopped, 0, "its cell runs");
	zassert_equal(r->got_r, r->sent, "R's reports go on");
	zassert_equal(r->got_l, r->sent, "L's reports go on");
	zassert_true(r->ul <= plain->ul + (uint32_t)times + 1U, "it asks once a beacon at most: "
		     "%u uplinks, %u without", r->ul, plain->ul);
}

static void field(enum forge_what what, const char *name)
{
	static const int times[] = {1, MINUTE};
	struct result plain[2], r[2];

	for (int i = 0; i < 2; i++) {
		plain[i] = run(FORGE_NOTHING, "nothing", times[i]);
		r[i] = run(what, name, times[i]);
	}
	for (int i = 0; i < 2; i++) {
		same(&r[i], &plain[i], times[i], what == FORGE_JOIN_CLOSED);
	}
}

ZTEST(mesh_forged, test_joining_open)
{
	field(FORGE_JOIN_OPEN, "join open");
}

ZTEST(mesh_forged, test_joining_closed)
{
	field(FORGE_JOIN_CLOSED, "join closed");
}

ZTEST(mesh_forged, test_no_route)
{
	field(FORGE_NO_ROUTE, "no route");
}

ZTEST(mesh_forged, test_route_cost)
{
	field(FORGE_COST, "cost");
}

ZTEST(mesh_forged, test_sink)
{
	field(FORGE_SINK, "sink");
}

ZTEST(mesh_forged, test_channel)
{
	field(FORGE_CHANNEL, "channel");
}

ZTEST(mesh_forged, test_short_id)
{
	field(FORGE_SHORT_ID, "short id");
}

ZTEST(mesh_forged, test_harq_delay)
{
	field(FORGE_HARQ_DELAY, "harq delay");
}

ZTEST(mesh_forged, test_period_long)
{
	field(FORGE_PERIOD_LONG, "period 32 s");
}

ZTEST(mesh_forged, test_period_short)
{
	field(FORGE_PERIOD_SHORT, "period 0.1s");
}

/* The stranger is there when R associates, for half a minute, then not:
 * what the sealed Association Response said stands from then on; the rest
 * is right with the first sealed answers, whatever a beacon said before
 * them. */
static void from_association(enum forge_what what, const char *name)
{
	uint32_t lost = 0, wrong = 0, other = 0;

	for (uint64_t seed = 1; seed <= 4; seed++) {
		const struct onrp_mac_pt_state *pt;
		const struct onrp_mac_ft_state *ft;
		const struct onrp_mac *gw;
		struct mesh *m;

		world_init(&w, seed + 500, 0);
		m = mesh_init(&w);
		m->router_idle_s = 65535;
		(void)mesh_gw(m, 0, 0, TEST_CHANNEL(0));
		(void)mesh_router(m, 30, 0, TEST_CHANNEL(0), TEST_CHANNEL(2));
		forge_init(m, 31, 0);
		mesh_start(m);
		pt = m->node[R].dev.pt->pt;
		ft = m->node[R].dev.ft->ft;
		gw = m->node[0].dev.ft;
		for (int t = 0; t < 60000 && pt->as.state != ONRP_MAC_ASSOC_DONE; t++) {
			onrp_sim_run_for(&w, MS(1));
		}
		zassert_equal(pt->as.state, ONRP_MAC_ASSOC_DONE);
		for (int i = 0; i < 15; i++) {
			forge_beacon(m, R, what);
			other += pt->ft.short_id != onrp_phy_short_id(gw->env->phy) ||
				 pt->ra.ft_delay != onrp_phy_harq_delay(gw->env->phy);
			mesh_run(m, 1000, 1000);
		}
		wrong += ft->route_cost > 12U || ft->route_sink != MESH_GW_ID ||
			 pt->period != 200U || pt->ft.carrier != TEST_CHANNEL(0) ||
			 onrp_mac_join_left_s(m->node[R].dev.ft) != 0U;
		mesh_run(m, 30000, 1000);
		lost += m->node[R].dev.pt->stats.lost;
		zassert_equal(mesh_parent(m, R), 0);
	}
	printf("forged %s from the association on, 4 runs: links lost %u, Short RD ID or HARQ delay "
	       "other %u times, something else wrong after it %u\n", name, lost, other, wrong);
	zassert_equal(lost, 0);
	zassert_equal(other, 0);
	zassert_equal(wrong, 0);
}

ZTEST(mesh_forged, test_from_the_association)
{
	from_association(FORGE_JOIN_OPEN, "join open");
	from_association(FORGE_NO_ROUTE, "no route");
	from_association(FORGE_COST, "cost");
	from_association(FORGE_SINK, "sink");
	from_association(FORGE_CHANNEL, "channel");
	from_association(FORGE_SHORT_ID, "short id");
	from_association(FORGE_HARQ_DELAY, "harq delay");
	from_association(FORGE_PERIOD_LONG, "period 32 s");
	from_association(FORGE_PERIOD_SHORT, "period 0.1s");
}

ZTEST_SUITE(mesh_forged, NULL, NULL, NULL, NULL, NULL);
