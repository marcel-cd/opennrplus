// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The broadcast window and blocks down the tree (rules R2, M1,
 * T3). The gateway, a router R under it with two leaves, one leaf L0 at
 * the gateway. The gateway opens its window, R its own; each child is
 * told by unicast Resource Allocation. The gateway sends 40 messages to
 * all: every node gets all 40, the gateway sends each once, R passes each
 * on once. Closed: every child is told the end and stops listening. And:
 * a leaf whose end never comes stops by itself after a minute without a
 * broadcast. Every run: no overlap, nothing late, no window refused.
 */

#include <stdio.h>
#include <string.h>

#include <zephyr/ztest.h>

#include "mesh_net.h"
#include "scenario.h"
#include <onrp/node_adv.h>

#define GW 0
#define R  1
#define L1 2
#define L2 3
#define L0 4

#define MSGS 40
#define LEN  40

static struct onrp_sim w;

static void status(struct mesh *m, int i, struct onrp_mac_win_status *st)
{
	zassert_ok(onrp_node_win_status(&m->node[i].dev, st));
}

/* Run until node i's window is known to all its children (≤ 30 s): ms. */
static uint32_t until_told(struct mesh *m, int i, uint8_t children)
{
	struct onrp_mac_win_status st;

	for (int s = 0; s < 300; s++) {
		status(m, i, &st);
		if (st.total == children && st.told == children) {
			return (uint32_t)s * 100U;
		}
		onrp_sim_run_for(&w, MS(100));
	}
	zassert_unreachable("node %d: %u of %u told", i, st.told, st.total);
	return 0;
}

/* Run until node i's children were told the end (≤ 30 s). */
static void until_ended(struct mesh *m, int i)
{
	struct onrp_mac_win_status st;

	for (int s = 0; s < 300; s++) {
		status(m, i, &st);
		if (!st.open && !st.closing) {
			return;
		}
		onrp_sim_run_for(&w, MS(100));
	}
	zassert_unreachable("node %d: the end not told", i);
}

static void sane(struct mesh *m)
{
	mesh_check(m);
	zassert_equal(onrp_sim_overflows(&w), 0);
}

ZTEST(mesh_win, test_two_hops)
{
	struct mesh *m;
	struct onrp_mac_win_status st, rs;
	uint32_t rx[MESH_MAX];
	uint8_t p[LEN];
	uint32_t ms;
	int sent = 0;

	world_init(&w, 171, 0);
	m = mesh_init(&w);
	(void)mesh_gw(m, 0, 0, TEST_CHANNEL(0));
	(void)mesh_router(m, 20, 0, TEST_CHANNEL(0), TEST_CHANNEL(1));
	(void)mesh_leaf(m, 40, 0, TEST_CHANNEL(1));
	(void)mesh_leaf(m, 40, 10, TEST_CHANNEL(1));
	(void)mesh_leaf(m, 0, 20, TEST_CHANNEL(0));
	mesh_start(m);
	mesh_run(m, 60000, 5000);
	zassert_equal(mesh_parent(m, R), GW);
	zassert_equal(mesh_parent(m, L1), R);
	zassert_equal(mesh_parent(m, L2), R);
	zassert_equal(mesh_parent(m, L0), GW);

	/* The gateway's window for R and L0; R's for its leaves follows it,
	 * and is not the router's app's to open. */
	zassert_equal(onrp_node_win_open(&m->node[R].dev, NULL, 0), -EINVAL);
	zassert_ok(onrp_node_win_open(&m->node[GW].dev, NULL, 0));
	ms = until_told(m, GW, 2);
	printf("mesh win: the gateway's children told in %u ms, R's in %u ms\n", ms,
	       until_told(m, R, 2));
	status(m, GW, &st);
	status(m, R, &rs);
	printf("mesh win: gateway's window block %u (subslots %u-%u, MCS%u, %u octets), R's block "
	       "%u (%u-%u, MCS%u, %u octets); to all at most %u octets\n",
	       st.block, st.start, st.start + st.len - 1U, st.mcs, (unsigned int)st.max, rs.block,
	       rs.start, rs.start + rs.len - 1U, rs.mcs, (unsigned int)rs.max,
	       (unsigned int)onrp_node_win_max(&m->node[GW].dev, ONRP_NODE_ENDPOINT_APP));
	zassert_true(rs.listening, "R listens in the gateway's window");
	zassert_true(onrp_node_win_max(&m->node[GW].dev, ONRP_NODE_ENDPOINT_APP) >= LEN);

	/* 40 to all, one at a time every 20 ms at most: as fast as R passes
	 * them on — it misses a frame of its own where its cell has its
	 * door or its PT its slot (T3), and the gateway knows nothing of R's
	 * queue (pacing is the sender's). */
	for (int s = 0; s < 2000 && sent < MSGS; s++) {
		status(m, GW, &st);
		if (st.queued == 0U && s % 2 == 0) {
			memset(p, 0, sizeof(p));
			p[0] = (uint8_t)sent;
			int h = onrp_node_win_send(&m->node[GW].dev, ONRP_NODE_ENDPOINT_APP, p,
						   sizeof(p));

			zassert_true(h > 0, "send to all: %d", h);
			sent++;
		}
		onrp_sim_run_for(&w, MS(10));
	}
	onrp_sim_run_for(&w, MS(2000));
	status(m, GW, &st);
	status(m, R, &rs);
	printf("mesh win: the gateway sent %u (%u frames skipped), R passed on %u and sent %u (%u "
	       "skipped)\n",
	       (unsigned int)st.sent, (unsigned int)st.skipped,
	       (unsigned int)m->node[R].dev.net.stats.all_fwd, (unsigned int)rs.sent,
	       (unsigned int)rs.skipped);
	for (int i = R; i < m->n; i++) {
		printf("mesh win: node %d got %u to all, the last over %u hops\n", i,
		       (unsigned int)m->node[i].all_got, m->node[i].all_hops);
		zassert_equal(m->node[i].all_got, MSGS, "node %d: %u", i, m->node[i].all_got);
		zassert_equal(m->node[i].all_seen, (1ULL << MSGS) - 1U, "node %d", i);
	}
	zassert_equal(m->node[L1].all_hops, 2);
	zassert_equal(st.sent, MSGS, "the gateway: each once");
	zassert_equal(rs.sent, MSGS, "R: each once");
	zassert_equal(m->node[R].dev.net.stats.all_fwd, MSGS);

	/* Closed: told the end, nobody listens any more. */
	zassert_ok(onrp_node_win_close(&m->node[GW].dev));
	until_ended(m, GW);
	until_ended(m, R); /* told the end, it ends its own */
	for (int i = R; i < m->n; i++) {
		status(m, i, &st);
		zassert_false(st.listening, "node %d still listens", i);
		rx[i] = st.rx;
	}
	mesh_run(m, 10000, 5000);
	for (int i = R; i < m->n; i++) {
		status(m, i, &st);
		zassert_equal(st.rx, rx[i], "node %d: windows opened after the end", i);
	}
	sane(m);
}

ZTEST(mesh_win, test_end_lost)
{
	struct mesh *m;
	struct onrp_mac_win_status st;
	struct onrp_mac *ft;
	uint8_t p[8] = {0};
	uint32_t rx;

	world_init(&w, 172, 0);
	m = mesh_init(&w);
	(void)mesh_gw(m, 0, 0, TEST_CHANNEL(0));
	(void)mesh_leaf(m, 20, 0, TEST_CHANNEL(0));
	mesh_start(m);
	mesh_run(m, 30000, 5000);
	zassert_equal(mesh_parent(m, 1), GW);
	zassert_ok(onrp_node_win_open(&m->node[GW].dev, NULL, 0));
	until_told(m, GW, 1);
	zassert_true(onrp_node_win_send(&m->node[GW].dev, ONRP_NODE_ENDPOINT_APP, p, sizeof(p)) > 0);
	onrp_sim_run_for(&w, MS(1000));
	zassert_equal(m->node[1].all_got, 1);

	/* The gateway forgets its window without a word (as after a lost
	 * end): the leaf listens on, then stops by itself. */
	ft = m->node[GW].dev.ft;
	ft->ft->win.open = false;
	for (unsigned int i = 0; i < ONRP_MAC_CHILD_MAX; i++) {
		ft->ft->child[i].win = ONRP_MAC_WIN_NONE;
	}
	mesh_run(m, 50000, 5000);
	status(m, 1, &st);
	zassert_true(st.listening, "50 s: still listening");
	rx = st.rx;
	mesh_run(m, 15000, 5000);
	status(m, 1, &st);
	printf("mesh win: a lost end, %u windows opened, listening %d after 65 s\n",
	       (unsigned int)st.rx, st.listening);
	zassert_false(st.listening, "65 s: stopped by itself");
	zassert_true(st.rx > rx, "it listened until then");
	rx = st.rx;
	mesh_run(m, 10000, 5000);
	status(m, 1, &st);
	zassert_equal(st.rx, rx, "no window after that");
	zassert_true(m->node[1].assoc, "its link stays");
	sane(m);
}

ZTEST_SUITE(mesh_win, NULL, NULL, NULL, NULL, NULL);
