// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * A parent at the edge of reach (doc/stack/mesh.org section 5; pt_harq.c).
 * The gateway; router A, whose link to it is weak and fades by ±6 dB on
 * every packet — about every third answer is missing; leaf L below A,
 * out of the gateway's reach.
 *  - A's parent is there: A keeps it for half an hour, with every seed.
 *    Three answers missing in a row come within one fade; A asks on in
 *    every occurrence, and counts its parent as gone only when none came
 *    for loss.max_missed Cluster Beacon periods. No report is lost.
 *    (Before: three missing answers ended the link — with a router's slot
 *    every 100 ms within 300 ms; A lost its parent every few minutes.)
 *  - The gateway is switched off: A counts it as gone those periods after
 *    its first missing beacon, 6 to 8 s after the switch with the defaults.
 */

#include <stdio.h>

#include <zephyr/ztest.h>

#include "mesh_net.h"
#include "scenario.h"

#define GW 0
/* Path loss gateway <-> A, 0.5 dB: A hears the gateway at -101 dBm. */
#define EDGE_LOSS_Q1 (2 * 111)

static struct onrp_sim w;

static struct mesh *edge(uint64_t seed, int *a, int *l)
{
	struct mesh *m;

	world_init(&w, seed, 6);
	m = mesh_init(&w);
	m->router_idle_s = 65535;
	(void)mesh_gw(m, 0, 0, TEST_CHANNEL(0));
	*a = mesh_capable(m, 20, 0, 0, 0);
	*l = mesh_leaf(m, 40, 0, 0);
	onrp_sim_link_loss_set(&w, m->node[GW].ix, m->node[*a].ix, EDGE_LOSS_Q1);
	onrp_sim_link_loss_set(&w, m->node[GW].ix, m->node[*l].ix, ONRP_SIM_LOSS_BLOCKED);
	for (int i = 0; i < m->n; i++) {
		zassert_ok(onrp_sim_node_clock_set(&w, m->node[i].ix, 777U * (uint64_t)i,
						   ONRP_SIM_PPM((i * 7) % 21 - 10)));
	}
	mesh_start(m);
	for (int s = 0; s < 600 && mesh_parent(m, *l) != *a; s += 10) {
		mesh_run(m, 10000, 5000);
	}
	zassert_equal(mesh_parent(m, *l), *a, "L under A");
	return m;
}

static void kept(uint64_t seed)
{
	int a, l;
	struct mesh *m = edge(seed, &a, &l);
	const struct onrp_mac_stats *s = &m->node[a].dev.pt->stats;
	uint32_t lost0 = s->lost, miss0 = s->data.miss, resp0 = s->data.resp;
	uint32_t late0 = m->node[l].sent_lost + m->node[a].sent_lost;
	struct onrp_mac_status st;

	mesh_run(m, 1800000, 5000);
	zassert_ok(onrp_mac_status_get(m->node[a].dev.pt, &st));
	printf("mesh fade, seed %u: A hears its parent at %d dBm; %u answers, %u missing; "
	       "lost it %u times; reports lost %u\n",
	       (unsigned int)seed, st.rssi_2 / 2, (unsigned int)(s->data.resp - resp0),
	       (unsigned int)(s->data.miss - miss0), (unsigned int)(s->lost - lost0),
	       (unsigned int)(m->node[l].sent_lost + m->node[a].sent_lost - late0));
	zassert_true(s->data.miss - miss0 > 100, "the link is a lossy one");
	zassert_equal(s->lost, lost0, "A kept its parent");
	zassert_equal(m->node[l].dev.pt->stats.lost, 0, "L noticed nothing");
	zassert_equal(m->node[l].sent_lost + m->node[a].sent_lost, late0, "no report lost");
	zassert_equal(mesh_loops(m), 0);
	mesh_check(m);
	zassert_equal(onrp_sim_overflows(&w), 0);
}

ZTEST(mesh_fade, test_a_lossy_parent_is_kept)
{
	for (uint64_t seed = 131; seed < 136; seed++) {
		kept(seed);
	}
}

ZTEST(mesh_fade, test_a_dead_parent_is_noticed)
{
	int a, l;
	struct mesh *m = edge(131, &a, &l);
	const struct onrp_mac_stats *s = &m->node[a].dev.pt->stats;
	uint32_t lost0 = s->lost;
	uint64_t t0 = onrp_sim_now(&w);
	unsigned int ms = 0;

	mesh_stop_node(m, GW);
	while (s->lost == lost0 && ms < 30000) {
		onrp_sim_run_for(&w, MS(100));
		ms += 100;
	}
	printf("mesh fade: the gateway off, A counts it as gone after %u ms\n",
	       (unsigned int)((onrp_sim_now(&w) - t0) / ONRP_PHY_TICKS_PER_MS));
	zassert_true(s->lost > lost0, "A noticed");
	zassert_true(ms >= 5900 && ms <= 8200, "after loss.max_missed Cluster Beacon periods");
}

ZTEST_SUITE(mesh_fade, NULL, NULL, NULL, NULL, NULL);
