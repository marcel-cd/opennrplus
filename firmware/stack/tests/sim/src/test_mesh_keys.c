// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * Keys and settings with a router in the tree (rules K2, C1):
 * a sink, a router, a leaf that hears only the router. The key change in
 * three phases — every node holds the next pair first, then they switch
 * (the sink first, or the leaf first), then the old pair goes — and data
 * goes up and down at every step. A node late with the pair is still
 * answered with its own while its router keeps the old one. New settings
 * reach the router: its cell runs them and the leaf keeps its link.
 * (The join server's messages that carry them: the join library's tests;
 * here the node's calls they end in.)
 */

#include <string.h>

#include <zephyr/ztest.h>

#include <onrp/sim/node_env.h>
#include <onrp/node_adv.h>
#include <onrp/node_net.h>

#include "scenario.h"

#define SINK_ID   0x00000100U
#define ROUTER_ID 0x00000201U
#define LEAF_ID   0x00000301U

static const uint8_t next_cipher[16] = {0xc1, 0xc2, 0xc3, 0xc4, 0xc5, 0xc6, 0xc7, 0xc8,
					0xc9, 0xca, 0xcb, 0xcc, 0xcd, 0xce, 0xcf, 0xc0};
static const uint8_t next_integrity[16] = {0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88,
					   0x99, 0xaa, 0xbb, 0xcc, 0xdd, 0xee, 0xff, 0x01};

static struct onrp_sim w;
static struct onrp_node sink, router, leaf;
static unsigned int at_sink, at_leaf;
static bool leaf_up;

static void on_data(void *u, const struct onrp_node_msg *m)
{
	ARG_UNUSED(m);
	(*(unsigned int *)u)++;
}

static void on_link(void *u, enum onrp_node_link st)
{
	ARG_UNUSED(u);
	leaf_up = st == ONRP_NODE_LINK_UP;
}

static void add(struct onrp_node *n, enum onrp_node_role role, uint32_t id, int dev,
		uint16_t up, uint16_t cell, unsigned int *count)
{
	static const uint16_t eps[] = {ONRP_NODE_ENDPOINT_APP};
	static const struct onrp_node_hooks h_sink = {.received = on_data};
	static const struct onrp_node_hooks h_leaf = {.received = on_data, .link = on_link};
	struct onrp_mac_cfg cfg = cfg_firmware();
	const struct onrp_node_cfg nc = {
		.role = role,
		.may_route = id == ROUTER_ID,
		.long_id = id,
		.channel = role == ONRP_NODE_ROLE_SINK ? cell : up,
		.settings = &cfg,
		.endpoints = eps,
		.endpoint_count = 1,
		.hooks = id == LEAF_ID ? &h_leaf : &h_sink,
		.user = count,
	};
	const struct onrp_sim_node_env_cfg ec = {
		.fixed = test_fixed,
		.phy = test_phy_cfg(),
		.channels = up != 0 && cell != 0,
		.channel = {up, cell},
	};

	cfg.radio.channel = 0;
	zassert_ok(onrp_sim_node_env(&w, dev, n, &nc, &ec));
	zassert_ok(onrp_node_keys_set(n, 0, test_cipher_key, test_integrity_key));
}

static void tree(uint64_t seed)
{
	int sd, rd, ld;

	world_init(&w, seed, 0);
	at_sink = at_leaf = 0;
	leaf_up = false;
	sd = node_at(&w, 0, 0);
	rd = node_at(&w, 40, 0);
	ld = node_at(&w, 80, 0);
	onrp_sim_link_loss_set(&w, sd, ld, ONRP_SIM_LOSS_BLOCKED);
	add(&sink, ONRP_NODE_ROLE_SINK, SINK_ID, sd, 0, TEST_CHANNEL(0), &at_sink);
	add(&router, ONRP_NODE_ROLE_NODE, ROUTER_ID, rd, TEST_CHANNEL(0), TEST_CHANNEL(1), NULL);
	add(&leaf, ONRP_NODE_ROLE_NODE, LEAF_ID, ld, TEST_CHANNEL(1), 0, &at_leaf);
	zassert_ok(onrp_node_start(&sink));
	zassert_ok(onrp_mac_start(onrp_node_ft(&router))); /* by hand */
	zassert_ok(onrp_node_start(&router));
	onrp_sim_run_for(&w, MS(30000));
	zassert_ok(onrp_node_start(&leaf));
	for (int t = 0; t < 600 && !leaf_up; t++) {
		onrp_sim_run_for(&w, MS(100));
	}
	zassert_true(router.linked && leaf_up, "the tree: sink, router, leaf");
}

/* One message up from the leaf, one down to it, over the router. */
static bool both_ways(const char *step)
{
	static const uint8_t up[] = "up", down[] = "down";
	unsigned int s = at_sink, l = at_leaf;

	zassert_true(onrp_node_send(&leaf, ONRP_NODE_BACKEND, ONRP_NODE_ENDPOINT_APP,
			ONRP_NODE_QOS_0, up, 2) > 0);
	zassert_true(onrp_node_send(&sink, LEAF_ID, ONRP_NODE_ENDPOINT_APP, ONRP_NODE_QOS_0, down, 4) > 0);
	onrp_sim_run_for(&w, MS(12000));
	TC_PRINT("%s: up %s, down %s\n", step, at_sink > s ? "yes" : "NO",
		 at_leaf > l ? "yes" : "NO");
	return at_sink > s && at_leaf > l;
}

static void hold_next(void)
{
	struct onrp_node *all[] = {&sink, &router, &leaf};

	for (unsigned int i = 0; i < ARRAY_SIZE(all); i++) {
		zassert_ok(onrp_node_keys_set(all[i], 1, next_cipher, next_integrity));
	}
	zassert_true(both_ways("all hold the next pair, all seal with the old"));
}

static void switch_in(struct onrp_node *const order[3])
{
	static const char *const name[] = {"first", "second", "third"};
	char step[48];

	for (unsigned int i = 0; i < 3U; i++) {
		zassert_ok(onrp_node_keys_use(order[i], 1));
		snprintk(step, sizeof(step), "the %s switched", name[i]);
		zassert_true(both_ways(step));
	}
}

static void drop_old(void)
{
	struct onrp_node *all[] = {&sink, &router, &leaf};

	for (unsigned int i = 0; i < ARRAY_SIZE(all); i++) {
		zassert_ok(onrp_node_keys_drop(all[i], 0));
	}
	zassert_true(both_ways("the old pair dropped"));
	zassert_true(leaf_up, "no link lost");
}

ZTEST(mesh_keys, test_switch_from_the_sink)
{
	struct onrp_node *const order[3] = {&sink, &router, &leaf};

	tree(51);
	hold_next();
	switch_in(order);
	drop_old();
}

ZTEST(mesh_keys, test_switch_from_the_leaf)
{
	struct onrp_node *const order[3] = {&leaf, &router, &sink};

	tree(52);
	hold_next();
	switch_in(order);
	drop_old();
}

/* The leaf missed the pair: sink and router seal with the new one, the
 * router answers the leaf with the leaf's own while it holds it (the
 * grace, K2). */
ZTEST(mesh_keys, test_late_leaf_in_the_grace)
{
	tree(53);
	zassert_ok(onrp_node_keys_set(&sink, 1, next_cipher, next_integrity));
	zassert_ok(onrp_node_keys_set(&router, 1, next_cipher, next_integrity));
	zassert_ok(onrp_node_keys_use(&sink, 1));
	zassert_ok(onrp_node_keys_use(&router, 1));
	zassert_true(both_ways("sink and router switched, the leaf has only the old pair"));
}

/* New settings to the router (what the join server's update ends in): its
 * cell runs them — Cluster Beacons twice as often — and keeps its leaf. */
ZTEST(mesh_keys, test_settings_reach_the_router)
{
	struct onrp_mac_cfg c;
	struct onrp_mac_status a, b;
	const char *why = NULL;
	uint32_t before, after;

	tree(54);
	c = router.settings;
	c.version = 31;
	c.beacon.cluster_period_ms /= 2U;
	zassert_ok(onrp_mac_status_get(onrp_node_ft(&router), &a));
	onrp_sim_run_for(&w, MS(20000));
	zassert_ok(onrp_mac_status_get(onrp_node_ft(&router), &b));
	before = b.stats.tx - a.stats.tx;
	zassert_ok(onrp_node_settings_set(&router, &c, &why), "%s", why ? why : "");
	zassert_equal(onrp_node_ft(&router)->cfg.version, 31, "the cell runs them");
	onrp_sim_run_for(&w, MS(4000)); /* the periods it announced run out */
	zassert_ok(onrp_mac_status_get(onrp_node_ft(&router), &a));
	onrp_sim_run_for(&w, MS(20000));
	zassert_ok(onrp_mac_status_get(onrp_node_ft(&router), &b));
	after = b.stats.tx - a.stats.tx;
	TC_PRINT("router's beacons in 20 s: %u, then %u\n", before, after);
	/* Not twice as many: the router leaves its parent's beacon times free
	 * (T3 a) and its Network Beacons keep their period. */
	zassert_true(after > before, "more Cluster Beacons");
	zassert_true(both_ways("after the settings changed") && leaf_up);
}

ZTEST_SUITE(mesh_keys, NULL, NULL, NULL, NULL, NULL);
