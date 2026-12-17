// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * A member's way back in (rules K2, J1): the gateway, a router,
 * a leaf that hears only the router. The network changes its keys while
 * the leaf is off: back on, its parent drops its secured requests and
 * answers none, and the node says so to its join service (the unanswered
 * hook) once two parents in a row did. Joining closed everywhere, the
 * leaf as a member's pledge (its own network, search.member) takes a join
 * link at the router, which relays its join message up; a pledge new to
 * the network does not ask a closed parent. With the keys the join server
 * gives it, the leaf has its secured link again.
 */

#include <stdio.h>
#include <string.h>

#include <zephyr/ztest.h>

#include <onrp/node_adv.h>
#include <onrp/node_env.h>
#include <onrp/node_net.h>

#include "mesh_net.h"
#include "scenario.h"

#define GW   0
#define R    1
#define LEAF 2

#define TEMP_ID 0x0000c0deU /* the pledge's Long RD ID (a device's: its EUI-64's CRC) */

static const uint8_t next_cipher[16] = {0xc1, 0xc2, 0xc3, 0xc4, 0xc5, 0xc6, 0xc7, 0xc8,
					0xc9, 0xca, 0xcb, 0xcc, 0xcd, 0xce, 0xcf, 0xc0};
static const uint8_t next_integrity[16] = {0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88,
					   0x99, 0xaa, 0xbb, 0xcc, 0xdd, 0xee, 0xff, 0x01};

static struct onrp_sim w;
static unsigned int times_max, join_ups;

static void svc_msg(void *ctx, const struct onrp_node_msg *msg)
{
	ARG_UNUSED(ctx);
	ARG_UNUSED(msg);
}

static void svc_link(void *ctx, enum onrp_node_link st)
{
	ARG_UNUSED(ctx);
	join_ups += st == ONRP_NODE_LINK_UP;
}

static void svc_unanswered(void *ctx, unsigned int times)
{
	ARG_UNUSED(ctx);
	times_max = MAX(times_max, times);
}

static const struct onrp_node_svc svc = {
	.ep = ONRP_CVG_EP_COJP, .msg = svc_msg, .link = svc_link, .unanswered = svc_unanswered};

static void next_keys(struct onrp_node *n)
{
	zassert_ok(onrp_node_keys_set(n, 1, next_cipher, next_integrity));
	zassert_ok(onrp_node_keys_use(n, 1));
	zassert_ok(onrp_node_keys_drop(n, 0));
}

ZTEST(mesh_join_back, test_member_back_after_a_missed_key_change)
{
	const struct onrp_mac_pledge_search back = {.member = true};
	struct onrp_node *leaf;
	struct mesh *m;
	uint32_t t;

	world_init(&w, 251, 0);
	m = mesh_init(&w);
	(void)mesh_gw(m, 0, 0, TEST_CHANNEL(0));
	(void)mesh_router(m, 0, 20, TEST_CHANNEL(0), TEST_CHANNEL(1));
	(void)mesh_leaf(m, 0, 40, TEST_CHANNEL(1));
	onrp_sim_link_loss_set(&w, m->node[GW].ix, m->node[LEAF].ix, ONRP_SIM_LOSS_BLOCKED);
	leaf = &m->node[LEAF].dev;
	onrp_node_svc_set(leaf, &svc);
	times_max = 0;
	join_ups = 0;
	mesh_start(m);
	mesh_run(m, 60000, 5000);
	zassert_equal(mesh_parent(m, LEAF), R);

	/* The key change while the leaf is off. */
	mesh_stop_node(m, LEAF);
	next_keys(&m->node[GW].dev);
	next_keys(&m->node[R].dev);
	mesh_run(m, 10000, 5000);
	zassert_true(m->node[R].dev.linked, "the router switched with the gateway");

	/* Back on with the old keys: nobody answers it. */
	mesh_start_node(m, LEAF);
	for (t = 0; t < 600000U && times_max < 2U; t += 1000U) {
		mesh_run(m, 1000, 1000);
	}
	printf("mesh join back: two parents answered none %u ms after its start\n",
	       (unsigned int)t);
	zassert_true(times_max >= 2U, "its join service heard of it: %u", times_max);
	zassert_false(leaf->linked);
	zassert_true(onrp_mac_stats(onrp_node_ft(&m->node[R].dev))->sec_err > 0);

	/* Its join (what node_join_back.c starts): closed everywhere. */
	zassert_equal(onrp_mac_join_left_s(onrp_node_ft(&m->node[GW].dev)), 0);
	zassert_equal(onrp_mac_join_left_s(onrp_node_ft(&m->node[R].dev)), 0);
	zassert_ok(onrp_node_stop_plain(leaf));
	/* A pledge's MAC starts anew from the node's settings: the
	 * simulator's channels set by hand held for the first start only. As
	 * a device: every channel searched. */
	leaf->settings.radio.channel = 0;
	zassert_ok(onrp_node_identity_set(leaf, TEMP_ID, 0));
	join_ups = 0; /* its links before were its own */
	zassert_ok(onrp_node_start_pledge(leaf, &back));
	for (t = 0; t < 60000U && join_ups == 0U; t += 1000U) {
		mesh_run(m, 1000, 1000);
	}
	printf("mesh join back: its join link %u ms after the start\n", (unsigned int)t);
	zassert_true(join_ups > 0U, "a join link, joining closed");
	zassert_true(onrp_mac_link_pledge(onrp_node_ft(&m->node[R].dev), TEMP_ID));
	zassert_true(onrp_node_send(leaf, ONRP_NODE_BACKEND, ONRP_CVG_EP_COJP, ONRP_NODE_QOS_0,
				    "edhoc-1", 7) > 0);
	mesh_run(m, 5000, 5000);
	zassert_equal(m->node[R].dev.net.stats.relay_up, 1, "its join message on its way up");

	/* The join server's keys: its own link again. */
	zassert_ok(onrp_node_stop_plain(leaf));
	zassert_ok(onrp_node_keys_set(leaf, 1, next_cipher, next_integrity));
	zassert_ok(onrp_node_keys_use(leaf, 1));
	zassert_ok(onrp_node_keys_drop(leaf, 0));
	zassert_ok(onrp_node_identity_set(leaf, m->node[LEAF].long_id, 0));
	zassert_ok(onrp_node_start_plain(leaf));
	for (t = 0; t < 120000U && !leaf->linked; t += 1000U) {
		mesh_run(m, 1000, 1000);
	}
	printf("mesh join back: its own link %u ms after the keys\n", (unsigned int)t);
	zassert_true(leaf->linked, "secured again");
	zassert_equal(leaf->unanswered, 0);
	zassert_equal(mesh_parent(m, LEAF), R);
}

/* A pledge new to the network does not ask a parent that does not
 * announce joining; a member's pledge does (pt_select.c). */
ZTEST(mesh_join_back, test_only_a_member_asks_a_closed_parent)
{
	const struct onrp_mac_pledge_search fresh = {0};
	struct onrp_node *leaf;
	struct mesh *m;

	world_init(&w, 252, 0);
	m = mesh_init(&w);
	(void)mesh_gw(m, 0, 0, TEST_CHANNEL(0));
	(void)mesh_leaf(m, 20, 0, TEST_CHANNEL(0));
	leaf = &m->node[1].dev;
	onrp_node_svc_set(leaf, &svc);
	join_ups = 0;
	m->node[1].late = true;
	mesh_start(m);
	mesh_run(m, 5000, 5000);
	zassert_ok(onrp_node_identity_set(leaf, TEMP_ID, 0));
	zassert_ok(onrp_node_start_pledge(leaf, &fresh));
	mesh_run(m, 30000, 5000);
	zassert_equal(join_ups, 0, "a new device waits for joining to open");
	zassert_equal(onrp_mac_stats(onrp_node_ft(&m->node[0].dev))->assoc_req, 0);
}

ZTEST_SUITE(mesh_join_back, NULL, NULL, NULL, NULL, NULL);
