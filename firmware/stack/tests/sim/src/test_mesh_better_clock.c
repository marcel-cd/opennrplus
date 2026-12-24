// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The clock of a router's cell after its move (doc/stack/mesh.org
 * section 7; rule T3 b), in the chain of mesh_chain.h: the cell followed
 * R1's clock, then the gateway's, ppm apart. Its leaves measure it at
 * every beacon (T2) and count subslots on it between them: it may not
 * step nor change its rate by much while R2 gets to know the gateway's.
 * With reports each second, each 10 s, and one more right after the move:
 * no leaf loses its link, and the correction at a beacon stays as small
 * as before the move.
 */

#include <stdio.h>
#include <stdlib.h>

#include <zephyr/ztest.h>

#include "mesh_chain.h"
#include "scenario.h"

#define LEAVES 3
/* The largest correction, ticks: 5 us, a tenth of the PHY's GI. */
#define CORR_MAX 345

static struct onrp_sim w;

static int32_t correction(const struct mesh_chain *c, int32_t was)
{
	for (int i = 0; i < LEAVES; i++) {
		was = MAX(was, abs(c->m->node[c->leaf[i]].dev.pt->pt->d.t2_corr));
	}
	return was;
}

static void moves(int before, uint32_t every_ms, bool burst)
{
	struct mesh_chain c;
	const struct onrp_mac *pt;
	int32_t was = 0, then = 0;
	uint32_t lost, n = every_ms / 100U;

	mesh_chain_init(&c, &w, 1000U + 37U * (uint64_t)before, before, LEAVES);
	mesh_chain_up(&c);
	pt = c.m->node[c.r2].dev.pt;
	mesh_chain_reach(&c);
	for (uint32_t t = 0; t < 3600000U && pt->stats.moves == 0U; t += every_ms) {
		was = correction(&c, was);
		mesh_run(c.m, every_ms, every_ms);
	}
	zassert_equal(pt->stats.moves, 1);
	lost = mesh_chain_lost(&c);
	/* Two minutes in parts of 100 ms, the reports at their pace. */
	for (uint32_t i = 0; i < 1200U; i++) {
		if (i % n == n - 1U || (burst && i == 0U)) {
			mesh_run(c.m, 100, 100);
		} else {
			onrp_sim_run_for(&w, MS(100));
		}
		then = correction(&c, then);
	}
	lost = mesh_chain_lost(&c) - lost;
	printf("mesh better, R2 0x%08x, reports every %u s: the largest T2 correction of its leaves "
	       "%d ticks before the move, %d after; links lost %u\n",
	       c.m->node[c.r2].long_id, every_ms / 1000U, was, then, lost);
	zassert_equal(lost, 0);
	zassert_true(then <= CORR_MAX);
	mesh_check(c.m);
}

ZTEST(mesh_better_clock, test_reports_each_second)
{
	for (int before = 0; before < 6; before++) {
		moves(before, 1000, false);
	}
}

ZTEST(mesh_better_clock, test_one_more_after_the_move)
{
	for (int before = 0; before < 6; before++) {
		moves(before, 1000, true);
	}
}

ZTEST(mesh_better_clock, test_reports_seldom)
{
	moves(0, 10000, false);
	moves(1, 10000, false);
}

ZTEST_SUITE(mesh_better_clock, NULL, NULL, NULL, NULL, NULL);
