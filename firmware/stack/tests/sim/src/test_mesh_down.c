// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * Downlink over hops (rule D1; TS 103 636-5 5.2.8.3, 5.2.9).
 * The gateway; router A; router B that hears only A; leaf L that hears
 * only B. Every node registers its parent (Route Register) by its
 * settings — no Source Routing IE is sent; the gateway writes the path
 * into the downlink (Next Hop Address IEs).
 *  - Three hops: G → A → B → L by the path.
 *  - Unknown (the gateway's table cleared): flooded down the tree.
 *  - L gone from B: B finds no member for the last hop — a Route Error,
 *    the downlink flooded, the gateway forgets L; L back: registered, the
 *    path again.
 *  - Source routing off at the gateway: no path written, flooded.
 * Every run: no overlap, nothing late, no window refused; no loop.
 */

#include <stdio.h>
#include <string.h>

#include <zephyr/ztest.h>

#include "mesh_net.h"
#include "scenario.h"

#define GW 0
#define A  1
#define B  2
#define L  3

static struct onrp_sim w;

static struct mesh *setup(uint64_t seed, bool routed)
{
	struct mesh *m;

	world_init(&w, seed, 0);
	m = mesh_init(&w);
	m->router_idle_s = 65535;
	(void)mesh_gw(m, 0, 0, TEST_CHANNEL(0));
	(void)mesh_capable(m, 40, 0, 0, 0);
	(void)mesh_capable(m, 80, 0, 0, 0);
	(void)mesh_leaf(m, 120, 0, 0);
	if (!routed) {
		struct onrp_mac_cfg c = m->node[GW].dev.ft->cfg;

		c.mesh.source_routing = 0;
		zassert_ok(onrp_mac_config_set(m->node[GW].dev.ft, &c));
	}
	onrp_sim_link_loss_set(&w, m->node[GW].ix, m->node[B].ix, ONRP_SIM_LOSS_BLOCKED);
	onrp_sim_link_loss_set(&w, m->node[GW].ix, m->node[L].ix, ONRP_SIM_LOSS_BLOCKED);
	onrp_sim_link_loss_set(&w, m->node[A].ix, m->node[L].ix, ONRP_SIM_LOSS_BLOCKED);
	for (int i = 0; i < m->n; i++) {
		zassert_ok(onrp_sim_node_clock_set(&w, m->node[i].ix, 999U * (uint64_t)i,
						   ONRP_SIM_PPM((i * 7) % 21 - 10)));
	}
	mesh_start(m);
	for (int s = 0; s < 400 && mesh_parent(m, L) != B; s += 10) {
		mesh_run(m, 10000, 5000);
	}
	zassert_equal(mesh_parent(m, L), B, "L under B, B under A");
	mesh_run(m, 20000, 5000);
	return m;
}

/* A downlink to L; ms until it came (0: not within 20 s). */
static uint64_t down(struct mesh *m, const char *text)
{
	uint32_t was = m->node[L].dl_got;
	uint64_t t0 = onrp_sim_now(&w);

	zassert_true(onrp_net_send(&m->node[GW].dev.net, m->node[GW].dev.ft, m->node[L].long_id,
				   ONRP_NODE_ENDPOINT_APP, (const uint8_t *)text, strlen(text)) > 0);
	for (int s = 0; s < 20 && m->node[L].dl_got == was; s++) {
		mesh_run(m, 1000, 5000);
	}
	return m->node[L].dl_got != was ? (m->node[L].dl_at - t0) / ONRP_PHY_TICKS_PER_MS : 0U;
}

static void sane(struct mesh *m)
{
	zassert_equal(mesh_loops(m), 0);
	mesh_check(m);
	zassert_equal(onrp_sim_overflows(&w), 0);
}

ZTEST(mesh_down, test_three_hops)
{
	struct mesh *m = setup(131, true);
	const struct onrp_net_stats *g = &m->node[GW].dev.net.stats;
	uint64_t ms = down(m, "routed");

	printf("mesh down: 3 hops by the path in %llu ms (Hop-count %u); registers at the gateway "
	       "%u; A on %u, B on %u\n",
	       (unsigned long long)ms, m->node[L].dl_hops, (unsigned int)g->reg_in,
	       (unsigned int)m->node[A].dev.net.stats.dl_fwd,
	       (unsigned int)m->node[B].dev.net.stats.dl_fwd);
	zassert_true(ms != 0, "delivered");
	zassert_equal(g->dl_routed, 1);
	zassert_equal(g->dl_flooded, 0);
	zassert_equal(m->node[L].dl_hops, 3);

	/* Unknown at the gateway: flooded down the tree. */
	memset(m->node[GW].dev.net.reg, 0, sizeof(m->node[GW].dev.net.reg));
	ms = down(m, "flooded");
	printf("mesh down: unknown, flooded: in %llu ms\n", (unsigned long long)ms);
	zassert_true(ms != 0, "delivered by flooding");
	zassert_equal(g->dl_flooded, 1);
	sane(m);
}

ZTEST(mesh_down, test_node_gone)
{
	struct mesh *m = setup(132, true);
	const struct onrp_net_stats *g = &m->node[GW].dev.net.stats;
	uint64_t ms;

	mesh_stop_node(m, L);
	for (int s = 0; s < 120 && onrp_mac_child_is(m->node[B].dev.ft, m->node[L].long_id); s += 5) {
		mesh_run(m, 5000, 5000);
	}
	zassert_false(onrp_mac_child_is(m->node[B].dev.ft, m->node[L].long_id), "B forgot L");
	(void)down(m, "gone");
	mesh_run(m, 5000, 5000);
	printf("mesh down, L gone: B sent %u Route Error(s), the gateway took %u\n",
	       (unsigned int)m->node[B].dev.net.stats.route_err, (unsigned int)g->route_err);
	zassert_equal(m->node[B].dev.net.stats.route_err, 1);
	zassert_equal(g->route_err, 1, "the gateway forgot L");
	mesh_start_node(m, L);
	for (int s = 0; s < 120 && mesh_parent(m, L) != B; s += 5) {
		mesh_run(m, 5000, 5000);
	}
	mesh_run(m, 5000, 5000);
	ms = down(m, "back");
	printf("mesh down, L back: by the path again in %llu ms\n", (unsigned long long)ms);
	zassert_true(ms != 0);
	zassert_equal(g->dl_routed, 2, "the second one by the path again");
	sane(m);
}

ZTEST(mesh_down, test_off_at_the_gateway)
{
	struct mesh *m = setup(133, false);
	const struct onrp_net_stats *g = &m->node[GW].dev.net.stats;
	uint64_t ms = down(m, "flooded");

	printf("mesh down, source routing off at the gateway: in %llu ms; flooded %u, by a path %u\n",
	       (unsigned long long)ms, (unsigned int)g->dl_flooded, (unsigned int)g->dl_routed);
	zassert_true(ms != 0, "delivered");
	zassert_equal(g->dl_routed, 0, "no path written");
	zassert_equal(g->dl_flooded, 1);
	sane(m);
}

/* Nobody announces source routing: no Source Routing IE in a beacon or an
 * Association Response, and still every node registered (rule D1). */
ZTEST(mesh_down, test_registered_by_the_settings)
{
	struct mesh *m = setup(134, true);
	const struct onrp_net_stats *g = &m->node[GW].dev.net.stats;

	zassert_true(g->reg_in >= 3, "A, B and L registered: %u", (unsigned int)g->reg_in);
	for (int i = A; i <= L; i++) {
		zassert_true(m->node[i].dev.net.stats.reg_out >= 1, "node %d", i);
	}
	sane(m);
}

ZTEST_SUITE(mesh_down, NULL, NULL, NULL, NULL, NULL);
