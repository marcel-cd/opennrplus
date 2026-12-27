// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * Rule F1: a cell changes its channel without a break. The
 * gateway; a router R near it with its own cell; a leaf N with the
 * gateway; a leaf L out of the gateway's reach, with R.
 *  - On command: the gateway's cell changes — R (its PT) and N follow at
 *    the same frame, nobody loses its parent, the reports go on, R's cell
 *    stays where it is. Then R's cell changes: L follows, and R tells the
 *    gateway its cell's new channel.
 *  - Loaded: an interferer fills the gateway's channel; its next re-scan
 *    (scanStatusValid, 300 s) finds 80 % of the subslots busy
 *    (CHANNEL_LOADED, -4 5.1.2) and the cell changes by itself.
 *  - Missed: a leaf that hears nothing of the announcement loses its
 *    parent, searches and is back on the new channel; the others notice
 *    nothing.
 */

#include <stdio.h>

#include <zephyr/ztest.h>

#include "mesh_net.h"
#include "scenario.h"

#define R 1
#define N 2
#define L 3

static struct onrp_sim w;

static void loss(struct mesh *m, int a, int b, int16_t how)
{
	onrp_sim_link_loss_set(&w, m->node[a].ix, m->node[b].ix, how);
}

/* near: R and N a few metres from the gateway (links far above an
 * interferer that only fills the channel). */
static struct mesh *setup(uint64_t seed, uint16_t gw_cell, bool near)
{
	struct mesh *m;

	world_init(&w, seed, 0);
	m = mesh_init(&w);
	m->router_idle_s = 65535;
	(void)mesh_gw(m, 0, 0, gw_cell);
	(void)mesh_capable(m, near ? 5 : 30, 0, 0, 0);
	(void)mesh_leaf(m, near ? 3 : 10, near ? 3 : 10, 0);
	(void)mesh_leaf(m, near ? 35 : 60, 0, 0);
	loss(m, 0, L, ONRP_SIM_LOSS_BLOCKED);
	for (int i = 0; i < m->n; i++) {
		zassert_ok(onrp_sim_node_clock_set(&w, m->node[i].ix, 777U * (uint64_t)i,
						   ONRP_SIM_PPM((i * 9) % 21 - 10)));
	}
	mesh_start(m);
	for (int s = 0; s < 400 && mesh_parent(m, L) != R; s += 10) {
		mesh_run(m, 10000, 5000);
	}
	zassert_equal(mesh_parent(m, L), R, "L under R");
	zassert_equal(mesh_parent(m, N), 0, "N under the gateway");
	mesh_run(m, 20000, 5000);
	return m;
}

static uint32_t lost(const struct mesh *m)
{
	uint32_t k = 0;

	for (int i = 1; i < m->n; i++) {
		k += m->node[i].dev.pt->stats.lost;
	}
	return k;
}

static uint32_t got(const struct mesh *m)
{
	uint32_t k = 0;

	for (int i = 1; i < m->n; i++) {
		k += m->node[i].got;
	}
	return k;
}

/* Run until node i's cell is on another channel than `was`, at most s seconds. */
static void until_moved(struct mesh *m, int i, uint16_t was, int s)
{
	for (int t = 0; t < s && m->node[i].dev.ft->ft->carrier == was; t += 5) {
		mesh_run(m, 5000, 2000);
	}
}

ZTEST(mesh_chmove, test_cell_changes_on_command)
{
	struct mesh *m = setup(301, TEST_CHANNEL(0), false);
	struct onrp_mac *gw = m->node[0].dev.ft, *r_ft = m->node[R].dev.ft;
	uint16_t r_cell = r_ft->ft->carrier, to = TEST_CHANNEL(5);
	uint32_t lost0 = lost(m), got0 = got(m);
	const struct onrp_mac_child *c = NULL;

	zassert_true(r_cell != to && r_cell != TEST_CHANNEL(0), "R's cell on its own channel");
	zassert_ok(onrp_mac_ft_channel_move(gw, to));
	zassert_equal(onrp_mac_ft_channel_move(gw, TEST_CHANNEL(6)), -EALREADY);
	until_moved(m, 0, TEST_CHANNEL(0), 60);
	mesh_run(m, 10000, 2000);
	printf("chmove: the gateway's cell on %u; R with it on %u, N on %u; lost %u, reports %u\n",
	       gw->ft->carrier, m->node[R].dev.pt->pt->ft.carrier, m->node[N].dev.pt->pt->ft.carrier,
	       lost(m) - lost0, got(m) - got0);
	zassert_equal(gw->ft->carrier, to, "the gateway's cell changed");
	zassert_equal(m->node[R].dev.pt->pt->ft.carrier, to, "R followed");
	zassert_equal(m->node[N].dev.pt->pt->ft.carrier, to, "N followed");
	zassert_equal(lost(m), lost0, "nobody lost its parent");
	zassert_true(got(m) - got0 >= 30, "the reports went on: %u", got(m) - got0);
	zassert_equal(r_ft->ft->carrier, r_cell, "R's cell stays");
	zassert_equal(mesh_parent(m, L), R);

	/* R's own cell: L follows, the gateway hears of the new channel. */
	to = TEST_CHANNEL(8);
	lost0 = lost(m);
	got0 = got(m);
	zassert_ok(onrp_mac_ft_channel_move(r_ft, to));
	until_moved(m, R, r_cell, 60);
	mesh_run(m, 30000, 2000);
	for (unsigned int i = 0; i < ONRP_MAC_CHILD_MAX; i++) {
		if (gw->ft->child[i].used && gw->ft->child[i].long_id == m->node[R].long_id) {
			c = &gw->ft->child[i];
		}
	}
	printf("chmove: R's cell on %u; L with it on %u; the gateway knows %u; lost %u, "
	       "reports %u\n",
	       r_ft->ft->carrier, m->node[L].dev.pt->pt->ft.carrier, c != NULL ? c->cell : 0,
	       lost(m) - lost0, got(m) - got0);
	zassert_equal(r_ft->ft->carrier, to, "R's cell changed");
	zassert_equal(m->node[L].dev.pt->pt->ft.carrier, to, "L followed");
	zassert_equal(lost(m), lost0, "nobody lost its parent");
	zassert_true(c != NULL && c->cell == to, "R told the gateway its cell's channel");
	zassert_true(got(m) - got0 >= 40, "the reports went on: %u", got(m) - got0);
	mesh_check(m);
	zassert_equal(mesh_loops(m), 0);
}

ZTEST(mesh_chmove, test_cell_leaves_a_loaded_channel)
{
	struct mesh *m = setup(302, 0, true); /* the gateway's channel by scan */
	struct onrp_mac *gw = m->node[0].dev.ft;
	uint16_t was = gw->ft->carrier;
	uint32_t lost0 = lost(m);
	uint64_t t0 = onrp_sim_now(&w);

	zassert_true(gw->ft->scanned, "the gateway's channel came from its scan");
	/* Busy at the gateway (above -73 dBm), far below its children's
	 * signals: the links hold, the channel counts as loaded. */
	printf("chmove: N at the gateway %d dBm, R %d dBm; the interferer -68 dBm\n",
	       onrp_sim_rx_power_q1(&w, m->node[N].ix, m->node[0].ix, 10) / 2,
	       onrp_sim_rx_power_q1(&w, m->node[R].ix, m->node[0].ix, 10) / 2);
	interferer(&w, was, -68);
	until_moved(m, 0, was, 420);
	mesh_run(m, 10000, 2000);
	printf("chmove: loaded channel %u left for %u after %llu s; lost %u (R %u, N %u, L %u)\n",
	       was, gw->ft->carrier,
	       (unsigned long long)((onrp_sim_now(&w) - t0) / ONRP_PHY_TICKS_PER_MS / 1000U),
	       lost(m) - lost0, m->node[R].dev.pt->stats.lost, m->node[N].dev.pt->stats.lost,
	       m->node[L].dev.pt->stats.lost);
	zassert_true(gw->ft->carrier != was, "the cell left the loaded channel");
	zassert_equal(m->node[N].dev.pt->pt->ft.carrier, gw->ft->carrier, "N followed");
	zassert_equal(m->node[R].dev.pt->pt->ft.carrier, gw->ft->carrier, "R followed");
	zassert_true(m->node[R].dev.ft->ft->carrier != gw->ft->carrier, "not onto R's cell");
	zassert_equal(lost(m), lost0, "nobody lost its parent");
}

ZTEST(mesh_chmove, test_child_that_missed_it_searches)
{
	struct mesh *m = setup(303, TEST_CHANNEL(0), false);
	struct onrp_mac *gw = m->node[0].dev.ft;
	uint32_t n_lost = m->node[N].dev.pt->stats.lost;
	uint32_t others = lost(m) - n_lost;
	uint32_t got0;
	uint64_t t0;
	int s;

	/* N hears nothing from now until the cell has changed. */
	loss(m, 0, N, ONRP_SIM_LOSS_BLOCKED);
	zassert_ok(onrp_mac_ft_channel_move(gw, TEST_CHANNEL(4)));
	until_moved(m, 0, TEST_CHANNEL(0), 60);
	loss(m, 0, N, 0);
	t0 = onrp_sim_now(&w);
	/* Back in the network: under the gateway on its new channel, or
	 * under R, which it hears too. */
	for (s = 0; s < 300 && !(m->node[N].assoc && m->node[N].dev.pt->stats.lost > n_lost);
	     s += 5) {
		mesh_run(m, 5000, 2000);
	}
	got0 = m->node[N].got;
	mesh_run(m, 20000, 2000);
	printf("chmove: N missed it, lost its parent %u time(s), back under node %d on %u after "
	       "%llu s\n",
	       m->node[N].dev.pt->stats.lost - n_lost, mesh_parent(m, N),
	       m->node[N].dev.pt->pt->ft.carrier,
	       (unsigned long long)((onrp_sim_now(&w) - t0) / ONRP_PHY_TICKS_PER_MS / 1000U - 20U));
	zassert_true(mesh_parent(m, N) >= 0, "N back in the network");
	zassert_true(mesh_parent(m, N) != 0 ||
			     m->node[N].dev.pt->pt->ft.carrier == TEST_CHANNEL(4),
		     "under the gateway: on its new channel");
	zassert_true(m->node[N].dev.pt->stats.lost > n_lost, "N had to search");
	zassert_true(m->node[N].got > got0, "its reports arrive again");
	zassert_equal(lost(m) - m->node[N].dev.pt->stats.lost, others, "the others noticed nothing");
	zassert_equal(m->node[R].dev.pt->pt->ft.carrier, TEST_CHANNEL(4), "R followed");
}

/* A cell told to change to a channel no radio has (a wrong setting, a
 * parent gone wrong): what a node asks of its radio there is not run. S
 * may route, but the gateway has its one router: S stays a spare and
 * listens all the time. It asks again a frame later, not at once and
 * without an end; it gives that parent up and searches. */
ZTEST(mesh_chmove, test_channel_no_radio_has)
{
	const struct onrp_mac *s;
	uint32_t err0, lost0;
	struct mesh *m;
	uint64_t t0;

	world_init(&w, 304, 0);
	m = mesh_init(&w);
	m->routers_per_parent = 1;
	(void)mesh_gw(m, 0, 0, TEST_CHANNEL(0));
	(void)mesh_router(m, 20, 0, TEST_CHANNEL(0), TEST_CHANNEL(1));
	(void)mesh_capable(m, 10, 10, TEST_CHANNEL(0), TEST_CHANNEL(2));
	mesh_start(m);
	mesh_run(m, 30000, 5000);
	s = m->node[2].dev.pt;
	zassert_equal(mesh_parent(m, 2), 0, "S under the gateway");
	zassert_true(s->pt->lk.always_listen, "S listens all the time");
	err0 = s->stats.data.win_err;
	lost0 = s->stats.lost;
	t0 = onrp_sim_now(&w);

	/* Band 1 as the sim radio has it ends at carrier 1677. */
	zassert_ok(onrp_mac_ft_channel_move(m->node[0].dev.ft, 2051));
	mesh_run(m, 60000, 5000);
	printf("chmove: a channel no radio has: S's listening not run %u times in 60 s, it lost "
	       "its parent %u time(s)\n",
	       s->stats.data.win_err - err0, s->stats.lost - lost0);
	zassert_equal(onrp_sim_now(&w), t0 + MS(60000), "the 60 s ran");
	zassert_true(s->stats.data.win_err > err0, "S went to that channel");
	zassert_true(s->stats.data.win_err - err0 <= 6000U, "at most once a frame");
	zassert_true(s->stats.lost > lost0, "S gave that parent up");
}

ZTEST_SUITE(mesh_chmove, NULL, NULL, NULL, NULL, NULL);
