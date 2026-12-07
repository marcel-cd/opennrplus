// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * What a simulator's user needs beside the scenario (plan 9.1): a watcher
 * of the air that changes nothing, and a node that is moved.
 */

#include <zephyr/ztest.h>

#include "mesh_net.h"
#include "scenario.h"

static struct onrp_sim w;
static unsigned int n_tx, n_rx, n_beacon;
static uint64_t last_end;

static void watch(void *user, const struct onrp_sim_air *a)
{
	ARG_UNUSED(user);
	n_tx += a->kind == ONRP_SIM_AIR_TX;
	n_rx += a->kind == ONRP_SIM_AIR_RX;
	n_beacon += a->kind == ONRP_SIM_AIR_TX && a->plcf_type == ONRP_PHY_PLCF_TYPE_1;
	zassert_true(a->end > a->start && a->carrier != 0 && a->len != 0);
	last_end = a->end;
}

/* A gateway and a leaf for 30 s; the trace's hash and the reports. */
static uint32_t run(bool watched, uint32_t *got)
{
	struct mesh *m;
	int leaf;

	world_init(&w, 77, 0);
	m = mesh_init(&w);
	(void)mesh_gw(m, 0, 0, TEST_CHANNEL(0));
	leaf = mesh_leaf(m, 30, 0, TEST_CHANNEL(0));
	if (watched) {
		onrp_sim_air_watch(&w, watch, NULL);
	}
	mesh_start(m);
	mesh_run(m, 30000, 1000);
	*got = m->node[leaf].got;
	return onrp_sim_trace_hash(&w);
}

ZTEST(sim_watch, test_watcher_changes_nothing)
{
	uint32_t got_a, got_b;
	uint32_t plain = run(false, &got_a);

	n_tx = n_rx = n_beacon = 0;
	zassert_equal(run(true, &got_b), plain, "the same run with a watcher");
	zassert_equal(got_a, got_b);
	TC_PRINT("30 s of a gateway and a leaf: %u transmissions (%u beacons), %u receptions, "
		 "%u reports\n", n_tx, n_beacon, n_rx, (unsigned int)got_b);
	zassert_true(n_beacon >= 10 && n_tx > n_beacon && n_rx >= got_b && got_b > 0);
	zassert_true(last_end <= onrp_sim_now(&w) + MS(100));
}

ZTEST(sim_watch, test_a_moved_node)
{
	int a, b;
	int16_t near;

	world_init(&w, 1, 0);
	a = node_at(&w, 0, 0);
	b = node_at(&w, 10, 0);
	near = onrp_sim_link_loss(&w, a, b);
	zassert_ok(onrp_sim_node_move(&w, b, 100000, 0)); /* ten times as far */
	/* Exponent 3.0: 30 dB more, in 0.5 dB steps. */
	zassert_equal(onrp_sim_link_loss(&w, a, b), near + 60);
	zassert_ok(onrp_sim_node_move(&w, b, 10000, 0));
	zassert_equal(onrp_sim_link_loss(&w, a, b), near);
	zassert_equal(onrp_sim_node_move(&w, 7, 0, 0), -EINVAL, "no such node");
}

/* A node's radio on-time, and a channel jammed for a while. */
ZTEST(sim_watch, test_on_time_and_a_jammed_channel)
{
	const struct onrp_sim_interferer jam = {.carrier = TEST_CHANNEL(0), .power_q1 = -2 * 40};
	struct onrp_sim_radio r;
	struct mesh *m;
	uint32_t before, during;
	int leaf;

	world_init(&w, 78, 0);
	m = mesh_init(&w);
	(void)mesh_gw(m, 0, 0, TEST_CHANNEL(0));
	leaf = mesh_leaf(m, 30, 0, TEST_CHANNEL(0));
	mesh_start(m);
	mesh_run(m, 30000, 1000);
	before = m->node[leaf].got;
	onrp_sim_node_radio(&w, m->node[leaf].ix, &r);
	TC_PRINT("the leaf in 30 s: transmitting %u ms, receiving %u ms, %u wake-ups; %u reports\n",
		 (unsigned int)(r.tx_ticks / ONRP_PHY_TICKS_PER_MS),
		 (unsigned int)(r.rx_ticks / ONRP_PHY_TICKS_PER_MS), (unsigned int)r.wakes,
		 (unsigned int)before);
	zassert_true(before > 0 && r.tx_ticks > 0 && r.rx_ticks > 0 && r.wakes > 0);
	zassert_true(r.tx_ticks + r.rx_ticks <= onrp_sim_now(&w), "never longer than the time passed");
	zassert_true(r.tx_ticks < MS(3000), "a leaf with a slot a second transmits little");

	zassert_true(onrp_sim_interferer_add(&w, &jam) >= 0);
	mesh_run(m, 20000, 1000);
	during = m->node[leaf].got - before;
	onrp_sim_interferers_clear(&w);
	mesh_run(m, 90000, 1000);
	TC_PRINT("jammed for 20 s: %u reports; free again for 90 s: %u\n", (unsigned int)during,
		 (unsigned int)(m->node[leaf].got - before - during));
	zassert_true(during <= 2, "nothing gets through a jammed channel");
	zassert_true(m->node[leaf].got - before - during >= 20, "the link is back after it");
	onrp_sim_node_radio(&w, 63, &r);
	zassert_equal(r.tx_ticks, 0, "no such node: nothing");
}

ZTEST_SUITE(sim_watch, NULL, NULL, NULL, NULL, NULL);
