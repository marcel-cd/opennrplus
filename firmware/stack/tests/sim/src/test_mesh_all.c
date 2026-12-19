// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * A message to all (rule M1, <onrp/node_all.h>): one call on the sink,
 * handed from each parent to each of its children in the child's own
 * link. The gateway, a router R under it with two leaves, one leaf L0 at
 * the gateway. One message: every node gets it once, the leaves under R
 * over two hops, and the gateway's app hears one `sent`. Twelve more, each
 * after the one before: all arrive. What the call refuses. A child that
 * is gone: the others get the message, the gateway hears "not delivered".
 * From a node (rule D2): up to the sink and from there to all, from that
 * node; every other node gets it once, the sender and the gateway's app
 * not, the hops up and down counted.
 */

#include <errno.h>
#include <stdio.h>
#include <string.h>

#include <zephyr/ztest.h>

#include "mesh_net.h"
#include "scenario.h"
#include <onrp/cvg/ep.h>
#include <onrp/sink.h>

#define GW 0
#define R  1
#define L1 2
#define L2 3
#define L0 4

#define LEN 40

static struct onrp_sim w;

static struct mesh *tree(uint32_t seed)
{
	struct mesh *m;

	world_init(&w, seed, 0);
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
	return m;
}

static int all(struct mesh *m, uint8_t first, size_t len)
{
	uint8_t p[ONRP_SINK_BROADCAST_LEN_MAX + 1U] = {first};

	return onrp_sink_broadcast(&m->node[GW].dev, ONRP_NODE_ENDPOINT_APP, p, len);
}

/* Run until the gateway's app heard `reports` (≤ 100 s): ms. */
static uint32_t until_sent(struct mesh *m, uint32_t reports)
{
	const struct mesh_node *g = &m->node[GW];

	for (int s = 0; s < 1000; s++) {
		if (g->sent_ok + g->sent_lost >= reports) {
			return (uint32_t)s * 100U;
		}
		onrp_sim_run_for(&w, MS(100));
	}
	zassert_unreachable("no sent hook: %u of %u", g->sent_ok + g->sent_lost, reports);
	return 0;
}

ZTEST(mesh_all, test_two_hops)
{
	struct mesh *m = tree(181);
	struct mesh_node *g = &m->node[GW];
	uint32_t ok = g->sent_ok, lost = g->sent_lost, ms;

	/* What it refuses. */
	zassert_equal(all(m, 0, 0), -EMSGSIZE);
	zassert_equal(all(m, 0, ONRP_SINK_BROADCAST_LEN_MAX + 1U), -EMSGSIZE);
	zassert_equal(onrp_sink_broadcast(&g->dev, 0x7777, "x", 1), -ENOENT);
	zassert_equal(onrp_sink_broadcast(&m->node[R].dev, ONRP_NODE_ENDPOINT_APP, "x", 1), -EINVAL);

	/* One: everywhere, once, and one sent hook for the gateway's app. */
	zassert_true(all(m, 0, LEN) > 0);
	ms = until_sent(m, ok + lost + 1U);
	onrp_sim_run_for(&w, MS(3000));
	printf("mesh all: the gateway's children had it after %u ms\n", ms);
	for (int i = R; i < m->n; i++) {
		printf("mesh all: node %d got %u, over %u hops\n", i,
		       (unsigned int)m->node[i].all_got, m->node[i].all_hops);
		zassert_equal(m->node[i].all_got, 1, "node %d: %u", i, m->node[i].all_got);
	}
	zassert_equal(m->node[L0].all_hops, 1);
	zassert_equal(m->node[L1].all_hops, 2);
	zassert_equal(g->sent_ok, ok + 1U, "one sent hook, delivered");
	zassert_equal(g->sent_lost, lost);
	zassert_equal(g->all_got, 0, "not to the sink's own app");

	/* Two at once are held, a third is refused until one is done. */
	zassert_true(all(m, 1, LEN) > 0);
	zassert_true(all(m, 2, ONRP_SINK_BROADCAST_LEN_MAX) > 0);
	zassert_equal(all(m, 3, LEN), -ENOBUFS);
	(void)until_sent(m, ok + lost + 3U);

	/* Ten more, each after the one before. */
	for (uint8_t k = 3; k < 13; k++) {
		zassert_true(all(m, k, LEN) > 0, "message %u", k);
		(void)until_sent(m, ok + lost + 1U + k);
	}
	onrp_sim_run_for(&w, MS(5000));
	for (int i = R; i < m->n; i++) {
		zassert_equal(m->node[i].all_got, 13, "node %d: %u", i, m->node[i].all_got);
		zassert_equal(m->node[i].all_seen, (1ULL << 13) - 1U, "node %d", i);
	}
	zassert_equal(g->sent_ok, ok + 13U);
	zassert_equal(g->dev.all.dup + m->node[R].dev.all.dup, 0);
	mesh_check(m);
	zassert_equal(onrp_sim_overflows(&w), 0);
}

ZTEST(mesh_all, test_child_gone)
{
	struct mesh *m = tree(182);
	struct mesh_node *g = &m->node[GW];
	uint32_t ok = g->sent_ok, lost = g->sent_lost;

	mesh_stop_node(m, L0); /* it dies: the gateway still has it as a child */
	zassert_true(all(m, 0, LEN) > 0);
	printf("mesh all: a dead child, the gateway heard after %u ms\n",
	       until_sent(m, ok + lost + 1U));
	zassert_equal(g->sent_lost, lost + 1U, "not delivered: a child did not take it");
	zassert_equal(g->sent_ok, ok);
	onrp_sim_run_for(&w, MS(3000));
	zassert_equal(m->node[R].all_got, 1);
	zassert_equal(m->node[L1].all_got, 1);
	zassert_equal(m->node[L2].all_got, 1);
	zassert_equal(m->node[L0].all_got, 0);
}

/* Node i to all, QoS 0: what onrp_node_send() returns. */
static int from(struct mesh *m, int i, uint8_t first, size_t len, enum onrp_node_qos qos)
{
	uint8_t p[ONRP_NODE_ALL_MAX + 1U] = {first};

	return onrp_node_send(&m->node[i].dev, ONRP_NODE_BROADCAST, ONRP_NODE_ENDPOINT_APP, qos,
			      p, len);
}

ZTEST(mesh_all, test_from_a_node)
{
	struct mesh *m = tree(183);
	struct mesh_node *g = &m->node[GW];
	const uint32_t ok = g->sent_ok, lost = g->sent_lost;
	static const uint8_t hops[] = {[R] = 3, [L2] = 4, [L0] = 3};
	uint32_t l1_ok;

	onrp_sim_run_for(&w, MS(10000)); /* the tree's last reports done */
	l1_ok = m->node[L1].sent_ok;
	zassert_equal(from(m, L1, 0, 1, ONRP_NODE_QOS_1), -EINVAL, "to all: QoS 0 only");
	zassert_equal(from(m, L1, 0, ONRP_NODE_ALL_MAX + 1U, ONRP_NODE_QOS_0), -EMSGSIZE);
	zassert_true(from(m, L1, 0, LEN, ONRP_NODE_QOS_0) > 0);
	onrp_sim_run_for(&w, MS(20000));
	for (int i = R; i < m->n; i++) {
		printf("mesh all from a node: node %d got %u from 0x%08x, over %u hops\n", i,
		       (unsigned int)m->node[i].all_got, (unsigned int)m->node[i].all_from,
		       m->node[i].all_hops);
		if (i == L1) {
			continue;
		}
		zassert_equal(m->node[i].all_got, 1, "node %d: %u", i, m->node[i].all_got);
		zassert_equal(m->node[i].all_from, m->node[L1].long_id, "node %d: from L1", i);
		zassert_equal(m->node[i].all_hops, hops[i], "node %d: up and down", i);
	}
	zassert_equal(m->node[L1].all_got, 0, "not back to the sender");
	zassert_equal(m->node[L1].sent_ok, l1_ok + 1U, "QoS 0: done when the way up is");
	zassert_equal(g->all_got, 0, "not to the sink's own app");
	zassert_equal(g->sent_ok + g->sent_lost, ok + lost, "its sent hook hears nothing of it");
	zassert_equal(g->dev.peer.turned, 1);

	/* One from the gateway's own child, then one from the sink: each once more. */
	zassert_true(from(m, L0, 1, LEN, ONRP_NODE_QOS_0) > 0);
	onrp_sim_run_for(&w, MS(20000));
	zassert_true(all(m, 2, LEN) > 0);
	(void)until_sent(m, ok + lost + 1U);
	onrp_sim_run_for(&w, MS(3000));
	for (int i = R; i < m->n; i++) {
		zassert_equal(m->node[i].all_got, i == L1 || i == L0 ? 2 : 3, "node %d: %u", i,
			      m->node[i].all_got);
	}
	zassert_equal(m->node[L1].all_hops, 2, "from the sink: down only");
	zassert_equal(g->dev.all.dup + m->node[R].dev.all.dup, 0);
	mesh_check(m);
}

ZTEST_SUITE(mesh_all, NULL, NULL, NULL, NULL, NULL);
