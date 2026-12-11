// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * Rule E1, a child that does not take up routing (ft_route.c). The sink
 * has two children that may route; the one at the edge of its cell — the
 * one it asks first — refuses (its app's before_route hook).
 *  - The ask lapses and the sink asks the other child, which routes.
 *    (Before: the sink asked the one that refuses again and again; the
 *    cell never grew.)
 */

#include <zephyr/ztest.h>

#include <onrp/sim/node_env.h>
#include <onrp/node_net.h>

#include "scenario.h"

#define SINK_ID 0x00000100U

static struct onrp_sim w;
static struct onrp_node sink, edge, inner;
static unsigned int edge_routes, inner_routes;

static int refuse(void *u)
{
	ARG_UNUSED(u);
	return ONRP_NODE_REFUSE;
}

static void role_edge(void *u, bool routing)
{
	ARG_UNUSED(u);
	edge_routes += routing;
}

static void role_inner(void *u, bool routing)
{
	ARG_UNUSED(u);
	inner_routes += routing;
}

static void add(struct onrp_node *n, uint32_t id, int dev, const struct onrp_node_hooks *h)
{
	static const struct onrp_node_ep eps[] = {{ONRP_CVG_EP_APP}};
	struct onrp_mac_cfg cfg = cfg_firmware();
	const struct onrp_node_cfg nc = {
		.role = id == SINK_ID ? ONRP_NODE_ROLE_SINK : ONRP_NODE_ROLE_NODE,
		.may_route = id != SINK_ID,
		.long_id = id,
		.channel = id == SINK_ID ? TEST_CHANNEL(0) : 0,
		.settings = &cfg,
		.endpoints = eps,
		.n_endpoints = 1,
		.hooks = h,
	};
	const struct onrp_sim_node_env_cfg ec = {.fixed = test_fixed, .phy = test_phy_cfg()};

	cfg.radio.channel = 0;
	zassert_ok(onrp_sim_node_env(&w, dev, n, &nc, &ec));
	zassert_ok(onrp_node_keys_set(n, 0, test_cipher_key, test_integrity_key));
	zassert_ok(onrp_node_start(n));
}

ZTEST(mesh_refuse, test_the_next_child_is_asked)
{
	static const struct onrp_node_hooks h_none;
	static const struct onrp_node_hooks h_edge = {.before_route = refuse, .role = role_edge};
	static const struct onrp_node_hooks h_inner = {.role = role_inner};
	struct onrp_mac_status st;

	world_init(&w, 61, 0);
	edge_routes = inner_routes = 0;
	add(&sink, SINK_ID, node_at(&w, 0, 0), &h_none);
	add(&edge, 0x201, node_at(&w, 40, 0), &h_edge); /* the weaker one: asked first */
	add(&inner, 0x202, node_at(&w, 20, 10), &h_inner);
	for (int t = 0; t < 300 && inner_routes == 0; t++) {
		onrp_sim_run_for(&w, MS(1000));
	}
	zassert_ok(onrp_mac_status_get(sink.ft, &st));
	TC_PRINT("the other child routes after %u s; asks lapsed at the sink: %u\n",
		 (unsigned int)(onrp_sim_now(&w) / ONRP_PHY_TICKS_PER_MS / 1000U),
		 (unsigned int)st.stats.appoint_lapsed);
	zassert_true(st.stats.appoint_lapsed >= 1, "the first ask lapsed");
	zassert_equal(edge_routes, 0, "the one that refuses does not route");
	zassert_true(inner_routes >= 1, "the next child was asked and routes");
}

ZTEST_SUITE(mesh_refuse, NULL, NULL, NULL, NULL, NULL);
