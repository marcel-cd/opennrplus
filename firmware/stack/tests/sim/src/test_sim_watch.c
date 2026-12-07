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

ZTEST_SUITE(sim_watch, NULL, NULL, NULL, NULL, NULL);
