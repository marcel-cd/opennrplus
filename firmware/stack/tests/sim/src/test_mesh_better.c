// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * Plan 4.5c-2: a better parent (doc/stack/mesh.org section 7; TS 103 636-4
 * 5.7). Routers look around; they move only for a clearly cheaper path,
 * or for one cheaper on every look for mesh.move_after_s; two equal
 * parents never trade.
 *  - A better parent appears: the gateway; router A; router B under A,
 *    its way to the gateway blocked; leaf L that hears only B. The
 *    gateway-B link opens: B's cost through the gateway (the link not
 *    measured yet: 16) is a little lower than through A (A's 9 and the
 *    link's), so it moves after move_after_s — once; L notices nothing,
 *    no report lost.
 *  - Two equal parents, a noisy signal: routers A1 and A2 at the same
 *    distance from the gateway and from router B (leaf L below it),
 *    fading ±6 dB on every packet: B stays where it is for 30 min.
 *  - Its own uplink back (rule L1, 4 — the last line): a loop cannot
 *    come from looking around — an FT below a router shows the router's
 *    cost plus at least 8 a hop, and the link to it counts 16 unmeasured
 *    — so the router is handed its own uplink as if a child had passed
 *    it on (a cost forced wrong): it leaves its parent and is back.
 * Every run: no overlap, nothing late, no window refused; no loop.
 */

#include <stdio.h>

#include <zephyr/ztest.h>

#include "mesh_net.h"
#include "scenario.h"

#define GW 0

static struct onrp_sim w;

static void block(struct mesh *m, int a, int b)
{
	onrp_sim_link_loss_set(&w, m->node[a].ix, m->node[b].ix, ONRP_SIM_LOSS_BLOCKED);
}

static void clocks(struct mesh *m)
{
	for (int i = 0; i < m->n; i++) {
		zassert_ok(onrp_sim_node_clock_set(&w, m->node[i].ix, 777U * (uint64_t)i,
						   ONRP_SIM_PPM((i * 7) % 21 - 10)));
	}
}

/* Until leaf l is under router p (made a router on l's ask). */
static void until_under(struct mesh *m, int l, int p)
{
	for (int s = 0; s < 400 && mesh_parent(m, l) != p; s += 10) {
		mesh_run(m, 10000, 5000);
	}
	zassert_equal(mesh_parent(m, l), p, "%d under %d", l, p);
}

/* The gateway's table says node i registered via `via`. */
static bool gw_has(const struct mesh *m, int i, uint32_t via)
{
	for (unsigned int k = 0; k < ONRP_NET_REG_MAX; k++) {
		if (m->node[GW].dev.net.reg[k].node == m->node[i].long_id &&
		    m->node[GW].dev.net.reg[k].via == via) {
			return true;
		}
	}
	return false;
}

static void sane(struct mesh *m)
{
	zassert_equal(mesh_loops(m), 0);
	mesh_check(m);
	zassert_equal(onrp_sim_overflows(&w), 0);
}

ZTEST(mesh_better, test_appears)
{
	struct mesh *m;
	int a, b, l;
	int16_t gb;
	uint64_t t0;
	uint8_t was;

	world_init(&w, 121, 0);
	m = mesh_init(&w);
	m->router_idle_s = 65535;
	(void)mesh_gw(m, 0, 0, TEST_CHANNEL(0));
	a = mesh_capable(m, 40, 0, 0, 0);
	b = mesh_capable(m, 70, 0, 0, 0);
	l = mesh_leaf(m, 110, 0, 0);
	gb = onrp_sim_link_loss(&w, m->node[GW].ix, m->node[b].ix);
	block(m, GW, b);
	block(m, GW, l);
	block(m, a, l);
	clocks(m);
	mesh_start(m);
	until_under(m, l, b);
	zassert_equal(mesh_parent(m, b), a, "B under A");
	mesh_run(m, 30000, 5000);
	m->node[l].got = 0;
	m->node[l].max_gap = 0;
	was = m->node[b].dev.ft->ft.route_cost;
	t0 = onrp_sim_now(&w);
	onrp_sim_link_loss_set(&w, m->node[GW].ix, m->node[b].ix, gb);
	for (int s = 0; s < 1800 && mesh_parent(m, b) != GW; s += 10) {
		mesh_run(m, 10000, 5000);
	}
	printf("mesh better: B to the gateway after %llu s (its cost %u, was %u through A); "
	       "%u looks; L: %u reports, longest gap %llu ms, %u lost, link lost %u\n",
	       (unsigned long long)((onrp_sim_now(&w) - t0) / ONRP_PHY_MS_TO_TICKS(1000)),
	       m->node[b].dev.ft->ft.route_cost, was, (unsigned int)m->node[b].dev.pt->stats.looks,
	       m->node[l].got, (unsigned long long)(m->node[l].max_gap / ONRP_PHY_TICKS_PER_MS),
	       (unsigned int)m->node[l].sent_lost, (unsigned int)m->node[l].dev.pt->stats.lost);
	zassert_equal(mesh_parent(m, b), GW, "B moved");
	zassert_equal(m->node[b].dev.pt->stats.moves, 1);
	/* 4.5d: the downlink follows the move once B's Route Register is in
	 * (one sent before takes the old path: lost there — end to end only
	 * QoS 1 repeats it, 4.5f). */
	for (int s = 0; s < 10 && !gw_has(m, b, m->node[GW].long_id); s++) {
		mesh_run(m, 1000, 5000);
	}
	zassert_true(gw_has(m, b, m->node[GW].long_id), "B registered under the gateway");

	uint32_t was_dl = m->node[l].dl_got;

	zassert_true(onrp_net_send(&m->node[GW].dev.net, m->node[GW].dev.ft, m->node[l].long_id,
				   ONRP_CVG_EP_APP, (const uint8_t *)"moved", 5) > 0);
	for (int s = 0; s < 20 && m->node[l].dl_got == was_dl; s++) {
		mesh_run(m, 1000, 5000);
	}
	printf("mesh better: a downlink to L after the move: %s, Hop-count %u\n",
	       m->node[l].dl_got != was_dl ? "delivered" : "lost", m->node[l].dl_hops);
	zassert_equal(m->node[l].dl_got, was_dl + 1U);
	zassert_equal(m->node[l].dl_hops, 2, "G → B → L");
	mesh_run(m, 1200000, 5000);
	zassert_equal(m->node[b].dev.pt->stats.moves, 1, "no move back in 20 min");
	zassert_equal(mesh_parent(m, l), b, "L stayed with B");
	zassert_equal(m->node[l].dev.pt->stats.lost, 0, "L noticed nothing");
	zassert_equal(m->node[l].sent_lost, 0, "no report lost");
	sane(m);
}

ZTEST(mesh_better, test_equal_noisy)
{
	struct mesh *m;
	int a1, a2, b, l, p;

	world_init(&w, 122, 6);
	m = mesh_init(&w);
	m->router_idle_s = 65535;
	(void)mesh_gw(m, 0, 0, TEST_CHANNEL(0));
	a1 = mesh_capable(m, 40, 20, 0, 0);
	a2 = mesh_capable(m, 40, -20, 0, 0);
	b = mesh_capable(m, 80, 0, 0, 0);
	l = mesh_leaf(m, 120, 0, 0);
	block(m, GW, b);
	block(m, GW, l);
	block(m, a1, l);
	block(m, a2, l);
	clocks(m);
	mesh_start(m);
	for (int s = 0; s < 400 && mesh_parent(m, l) != b; s += 10) {
		mesh_run(m, 10000, 5000);
	}
	zassert_equal(mesh_parent(m, l), b, "L under B");
	for (int s = 0; s < 600 && !(m->node[a1].dev.ft->running && m->node[a2].dev.ft->running); s += 10) {
		mesh_run(m, 10000, 5000);
	}
	zassert_true(m->node[a1].dev.ft->running && m->node[a2].dev.ft->running, "A1 and A2 route");
	p = mesh_parent(m, b);
	mesh_run(m, 1800000, 5000);
	printf("mesh better, two equal parents: B under %d, then %d; %u looks, %u moves; "
	       "L lost %u\n",
	       p, mesh_parent(m, b), (unsigned int)m->node[b].dev.pt->stats.looks,
	       (unsigned int)m->node[b].dev.pt->stats.moves, (unsigned int)m->node[l].dev.pt->stats.lost);
	zassert_equal(m->node[b].dev.pt->stats.moves, 0, "no swinging");
	zassert_equal(mesh_parent(m, b), p);
	sane(m);
}

#define BACKEND 0xFFFFFFFEU

ZTEST(mesh_better, test_own_uplink_back)
{
	struct mesh *m;
	struct onrp_net_rx out;
	uint8_t pdu[ONRP_MAC_SDU_MAX];
	size_t taken;
	uint64_t t0;
	int a, l, k;

	world_init(&w, 123, 0);
	m = mesh_init(&w);
	m->router_idle_s = 65535;
	(void)mesh_gw(m, 0, 0, TEST_CHANNEL(0));
	a = mesh_capable(m, 40, 0, 0, 0);
	l = mesh_leaf(m, 80, 0, 0);
	block(m, GW, l);
	clocks(m);
	mesh_start(m);
	until_under(m, l, a);
	mesh_run(m, 30000, 5000);
	k = onrp_net_pdu_build(&m->node[a].dev.net, BACKEND, ONRP_CVG_EP_APP, 0, 0, 0,
			       (const uint8_t *)"mine", 4, 0, sizeof(pdu), pdu, sizeof(pdu), &taken);
	zassert_true(k > 0);

	const struct onrp_mac_data_rx d = {.peer_long_id = m->node[l].long_id,
					   .flow = ONRP_MAC_IE_UP_FLOW1,
					   .sdu = pdu,
					   .len = (uint16_t)k};

	t0 = onrp_sim_now(&w);
	zassert_equal(onrp_net_on_mac_data(&m->node[a].dev.net, m->node[a].dev.ft, &d, &out), -ELOOP);
	zassert_equal(m->node[a].dev.pt->stats.loops, 1, "A left its parent");
	for (int s = 0; s < 120 && mesh_parent(m, a) != GW; s += 5) {
		mesh_run(m, 5000, 5000);
	}
	printf("mesh better, own uplink back: A left the gateway (rule L1, 4), back after %llu ms; "
	       "L lost %u, %u reports lost\n",
	       (unsigned long long)((m->node[a].assoc_at - t0) / ONRP_PHY_TICKS_PER_MS),
	       (unsigned int)m->node[l].dev.pt->stats.lost, (unsigned int)m->node[l].sent_lost);
	zassert_equal(mesh_parent(m, a), GW, "A back with the gateway");
	zassert_equal(m->node[l].dev.pt->stats.lost, 0, "L held");
	mesh_run(m, 20000, 5000);
	sane(m);
}

ZTEST_SUITE(mesh_better, NULL, NULL, NULL, NULL, NULL);
