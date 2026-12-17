// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * A full parent (assoc.max_children; doc/stack/mesh.org section 1). The
 * sink and three nodes in one room: two may route, one may not.
 *  - Room for two: the node the sink refuses gets a router as its parent.
 *  - Room for three, then for two: the node the sink releases does too.
 *    (Before: such a node stayed tuned to the sink and asked there again
 *    after every rejectTime; it never looked for another parent.)
 *  - Room for two, a router there: a node that comes later reads in the
 *    sink's beacons that it is full (Load Info IE, rule A1) — on the
 *    network's beacon channel in its Network Beacon — and takes the
 *    router without asking the sink. (Before: it asked, was refused and
 *    searched a second time.)
 *  - Room for two, no router any more (both gave the role back): a node
 *    that comes then is refused once, asks for a router at once and
 *    waits for it on the beacon channel and the sink's; it has it within
 *    a minute and does not ask the sink again. (Before: a pass over every
 *    channel first, the ask from the second one on, a pause after it,
 *    and a request to the full sink after every rejectTime: 79 s.)
 *  - With the stack's airtime profiles (cfg_airtime_std.c): a router gives
 *    its child the link the sink would give it. (Before: only the gateway
 *    had the profiles; a router gave every child the default.)
 */

#include <zephyr/ztest.h>

#include <onrp/mac/airtime.h>
#include <onrp/sim/node_env.h>
#include <onrp/node_net.h>

#include "scenario.h"

#define SINK_ID 0x00000100U
#define NODES   3

static struct onrp_sim w;
static struct onrp_node sink, node[NODES], late;

static void add(struct onrp_node *n, uint32_t id, int dev, bool may_route, uint8_t room)
{
	static const uint16_t eps[] = {ONRP_NODE_ENDPOINT_APP};
	static const struct onrp_node_hooks none;
	struct onrp_mac_cfg cfg = cfg_firmware();
	const struct onrp_node_cfg nc = {
		.role = id == SINK_ID ? ONRP_NODE_ROLE_SINK : ONRP_NODE_ROLE_NODE,
		.may_route = may_route,
		.power_constrained = id != SINK_ID && !may_route,
		.long_id = id,
		.channel = id == SINK_ID ? TEST_CHANNEL(2) : 0, /* not the beacon channel */
		.settings = &cfg,
		.endpoints = eps,
		.endpoint_count = 1,
		.hooks = &none,
	};
	const struct onrp_sim_node_env_cfg ec = {.fixed = test_fixed, .phy = test_phy_cfg()};

	cfg.radio.channel = 0;
	cfg.assoc.max_children = room;
	cfg.mesh.routers_per_parent = 2;
	zassert_ok(onrp_sim_node_env(&w, dev, n, &nc, &ec));
	zassert_ok(onrp_node_keys_set(n, 0, test_cipher_key, test_integrity_key));
	zassert_ok(onrp_node_start(n));
}

static void room_of(uint8_t room)
{
	world_init(&w, 71, 0);
	/* Not the tests' profiles: the stack's, as a firmware has them. */
	onrp_airtime_profiles_reset();
	onrp_airtime_selector_set(NULL);
	add(&sink, SINK_ID, node_at(&w, 0, 0), false, room);
	add(&node[0], 0x201, node_at(&w, 20, 0), true, room);
	add(&node[1], 0x202, node_at(&w, 0, 20), true, room);
	add(&node[2], 0x203, node_at(&w, 15, 15), false, room);
}

/* How many of the nodes have a parent; *below: how many a router as theirs. */
static unsigned int linked(unsigned int *below)
{
	unsigned int n = 0;

	*below = 0;
	for (int i = 0; i < NODES; i++) {
		struct onrp_node_status st;

		zassert_ok(onrp_node_status(&node[i], &st));
		n += st.linked;
		*below += st.linked && st.parent != SINK_ID;
	}
	return n;
}

/* The node below a router has the link of its kind: one that may route
 * listens always, the other one — with power constraints — sleeps. */
static void link_below(void)
{
	for (int i = 0; i < NODES; i++) {
		struct onrp_node_status ns;
		struct onrp_mac_status st;

		zassert_ok(onrp_node_status(&node[i], &ns));
		if (ns.parent == SINK_ID) {
			continue;
		}
		zassert_ok(onrp_mac_status_get(node[i].pt, &st));
		TC_PRINT("below a router: node %d, every %u frames, listens every %u%s\n", i,
			 st.link.repetition, st.link.listen_every,
			 st.link.always_listen ? ", always" : "");
		if (i == 2) {
			zassert_equal(st.link.repetition, 250, "not the battery profile");
			zassert_equal(st.link.listen_every, 4);
		} else {
			zassert_true(st.link.always_listen || ns.routing,
				     "one that may route listens always");
		}
	}
}

/* Until every node has a parent, at most `secs`; the seconds it took. */
static unsigned int all_linked(unsigned int secs, unsigned int *below)
{
	unsigned int t = 0;

	while (linked(below) < NODES && t < secs) {
		onrp_sim_run_for(&w, MS(1000));
		t++;
	}
	return t;
}

ZTEST(mesh_full, test_refused_goes_to_a_router)
{
	struct onrp_node_status st;
	unsigned int below, t;

	room_of(2);
	t = all_linked(600, &below);
	zassert_ok(onrp_node_status(&sink, &st));
	TC_PRINT("all three have a parent after %u s; the sink has %u, a router %u\n", t,
		 st.children, below);
	zassert_equal(linked(&below), NODES, "the refused node found no parent");
	zassert_equal(st.children, 2, "the sink's room is two");
	zassert_equal(below, 1, "the third one has a router as its parent");
	link_below();
}

ZTEST(mesh_full, test_released_goes_to_a_router)
{
	struct onrp_mac_cfg cfg = cfg_firmware();
	struct onrp_node_status st;
	unsigned int below, t;

	room_of(3);
	t = all_linked(120, &below);
	zassert_equal(linked(&below), NODES);
	zassert_equal(below, 0, "room for all three at the sink");
	onrp_sim_run_for(&w, MS(30000));

	cfg.radio.channel = 0;
	cfg.assoc.max_children = 2;
	cfg.mesh.routers_per_parent = 2;
	cfg.version++;
	zassert_ok(onrp_node_settings_set(&sink, &cfg, NULL));
	onrp_sim_run_for(&w, MS(3000));
	zassert_ok(onrp_node_status(&sink, &st));
	zassert_equal(st.children, 2, "one too many: released at once");

	t = all_linked(600, &below);
	zassert_ok(onrp_node_status(&sink, &st));
	TC_PRINT("the released node has a parent again after %u s; the sink has %u\n", t,
		 st.children);
	zassert_equal(linked(&below), NODES, "the released node found no parent");
	zassert_equal(st.children, 2);
	zassert_equal(below, 1, "it has a router as its parent");
	link_below();
}

ZTEST(mesh_full, test_a_later_node_does_not_ask_a_full_parent)
{
	struct onrp_node_status st;
	unsigned int below, t = 0;
	uint32_t rejected;

	room_of(2);
	(void)all_linked(600, &below);
	zassert_equal(below, 1, "a router is there");
	onrp_sim_run_for(&w, MS(30000));
	rejected = onrp_mac_stats(sink.ft)->assoc_rej;

	add(&late, 0x204, node_at(&w, 10, 10), false, 2);
	for (st.linked = false; !st.linked && t < 600; t++) {
		onrp_sim_run_for(&w, MS(1000));
		zassert_ok(onrp_node_status(&late, &st));
	}
	TC_PRINT("the later node has a parent after %u s; the sink refused %u request(s)\n", t,
		 (unsigned int)(onrp_mac_stats(sink.ft)->assoc_rej - rejected));
	zassert_true(st.linked, "the later node found no parent");
	zassert_not_equal(st.parent, SINK_ID, "it has a router as its parent");
	zassert_equal(onrp_mac_stats(sink.ft)->assoc_rej, rejected, "it did not ask the full sink");
}

ZTEST(mesh_full, test_a_router_on_request)
{
	struct onrp_node_status st;
	unsigned int t = 0;
	uint32_t rejected;

	world_init(&w, 71, 0);
	onrp_airtime_profiles_reset();
	onrp_airtime_selector_set(NULL);
	add(&sink, SINK_ID, node_at(&w, 0, 0), false, 2);
	add(&node[0], 0x201, node_at(&w, 20, 0), true, 2);
	add(&node[1], 0x202, node_at(&w, 0, 20), true, 2);
	/* Until the routers made in advance gave the role back. */
	onrp_sim_run_for(&w, MS(1000U * (2U * sink.ft->cfg.mesh.router_idle_s + 60U)));
	for (int i = 0; i < 2; i++) {
		zassert_ok(onrp_node_status(&node[i], &st));
		zassert_true(st.linked && st.parent == SINK_ID && !st.routing, "node %d", i);
	}
	rejected = onrp_mac_stats(sink.ft)->assoc_rej;

	add(&late, 0x204, node_at(&w, 15, 15), false, 2);
	for (st.linked = false; !st.linked && t < 600; t++) {
		onrp_sim_run_for(&w, MS(1000));
		zassert_ok(onrp_node_status(&late, &st));
	}
	TC_PRINT("no router there: the later node has a parent after %u s; the sink refused %u "
		 "request(s)\n", t, (unsigned int)(onrp_mac_stats(sink.ft)->assoc_rej - rejected));
	zassert_true(st.linked && st.parent != SINK_ID, "it has a router as its parent");
	zassert_true(t <= 60, "%u s", t);
	zassert_equal(onrp_mac_stats(sink.ft)->assoc_rej, rejected + 1U,
		      "asked the full sink once, not again");
}

ZTEST_SUITE(mesh_full, NULL, NULL, NULL, NULL, NULL);
