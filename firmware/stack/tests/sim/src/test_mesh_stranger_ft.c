// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * A stranger's radio as the parent of a node that joins (rule J1): it
 * announces joining, and a device without a network, or a member that
 * lost its parent and comes back that way, associates with it on a join
 * link. Nobody sealed what comes over that link, so whatever the parent
 * tries — a message to the app, a broadcast window with one to all in it,
 * configuration data, a role — the node takes the join's messages only.
 */

#include <string.h>

#include <zephyr/ztest.h>

#include <onrp/node_adv.h>
#include <onrp/node_net.h>
#include <onrp/sim/node_env.h>
#include <onrp/sink.h>

#include "scenario.h"

#define SINK_ID     0x00000100U
#define V_ID        0x00000301U
#define STRANGER_ID 0x00000666U

static struct onrp_sim w;
static struct onrp_node sink, v, x;
static bool v_up;
static unsigned int v_got, v_cfg;
static int d_sink, d_v;

static void on_link(void *u, enum onrp_node_link st)
{
	ARG_UNUSED(u);
	v_up = st == ONRP_NODE_LINK_UP;
}

static void on_data(void *u, const struct onrp_node_msg *m)
{
	ARG_UNUSED(m);
	v_got += u == &v;
}

static void on_cdd(void *u, uint16_t endpoint, const uint8_t *data, size_t len)
{
	ARG_UNUSED(endpoint);
	ARG_UNUSED(data);
	ARG_UNUSED(len);
	v_cfg += u == &v;
}

static const struct onrp_node_hooks v_hooks = {
	.link = on_link, .received = on_data, .config_data = on_cdd,
};
static const struct onrp_node_hooks no_hooks;

static void add(struct onrp_node *n, uint32_t id, int dev, uint16_t cell)
{
	static const uint16_t eps[] = {ONRP_NODE_ENDPOINT_APP, ONRP_CVG_EP_COJP};
	struct onrp_mac_cfg cfg = cfg_firmware();
	const struct onrp_node_cfg nc = {
		.role = n == &v ? ONRP_NODE_ROLE_NODE : ONRP_NODE_ROLE_SINK,
		.may_route = n == &v,
		.long_id = id,
		.channel = cell,
		.settings = &cfg,
		.endpoints = eps,
		.endpoint_count = ARRAY_SIZE(eps),
		.hooks = n == &v ? &v_hooks : &no_hooks,
		.user = n,
	};
	struct onrp_sim_node_env_cfg ec = {.fixed = test_fixed, .phy = test_phy_cfg()};

	cfg.radio.channel = 0;
	ec.fixed.security = n == &x ? 0U : 1U;
	zassert_ok(onrp_sim_node_env(&w, dev, n, &nc, &ec));
	if (n != &x) {
		zassert_ok(onrp_node_keys_set(n, 0, test_cipher_key, test_integrity_key));
	}
}

static void wait_up(bool up, int s)
{
	for (int i = 0; i < s && v_up != up; i++) {
		onrp_sim_run_for(&w, MS(1000));
	}
	zassert_equal(v_up, up);
}

static void run(bool member)
{
	static const uint8_t item[] = {'e', 'v', 'i', 'l'};
	const struct onrp_mac_pledge_search back = {.member = true};
	int d_x;

	world_init(&w, 47, 0);
	v_up = false;
	v_got = v_cfg = 0;
	d_sink = node_at(&w, 0, 0);
	d_v = node_at(&w, 20, 0);
	d_x = node_at(&w, 40, 0);
	onrp_sim_link_loss_set(&w, d_sink, d_x, ONRP_SIM_LOSS_BLOCKED);
	add(&sink, SINK_ID, d_sink, TEST_CHANNEL(0));
	add(&v, V_ID, d_v, 0);
	add(&x, STRANGER_ID, d_x, TEST_CHANNEL(3));
	zassert_ok(onrp_node_start(&sink));
	if (member) {
		/* It was in its network and lost it. */
		zassert_ok(onrp_node_start(&v));
		wait_up(true, 90);
		zassert_ok(onrp_node_stop(&v));
	}
	onrp_sim_link_loss_set(&w, d_sink, d_v, ONRP_SIM_LOSS_BLOCKED);
	v_up = false;
	zassert_ok(onrp_node_start(&x));
	zassert_ok(onrp_sink_join_open(&x, ONRP_SINK_JOIN_UNTIL_CLOSED));
	onrp_sim_run_for(&w, MS(2000));
	zassert_ok(onrp_node_start_pledge(&v, member ? &back : NULL));
	for (int i = 0; i < 120 && !v.linked; i++) {
		onrp_sim_run_for(&w, MS(1000));
	}
	zassert_true(v.linked && v.pledge, "on a join link with the stranger");
	zassert_equal(v.parent_id, STRANGER_ID);

	/* To its app alone. */
	(void)onrp_node_send(&x, V_ID, ONRP_NODE_ENDPOINT_APP, ONRP_NODE_QOS_0, "open", 4);
	(void)onrp_node_send(&x, V_ID, ONRP_NODE_ENDPOINT_APP, ONRP_NODE_QOS_1, "open", 4);
	onrp_sim_run_for(&w, MS(6000));
	/* To all, in a broadcast window it announces. */
	zassert_ok(onrp_node_win_open(&x, NULL, 0));
	onrp_sim_run_for(&w, MS(15000));
	zassert_false(v.pt->pt->win.on, "it does not listen to the window");
	for (int i = 0; i < 3; i++) {
		(void)onrp_node_win_send(&x, ONRP_NODE_ENDPOINT_APP, "open all", 8);
		onrp_sim_run_for(&w, MS(4000));
	}
	/* Configuration data, and the role a parent gives its children. */
	zassert_ok(onrp_sink_config_data_set(&x, ONRP_NODE_ENDPOINT_APP, item, sizeof(item)));
	onrp_sim_run_for(&w, MS(30000));
	zassert_true(x.ft->stats.appointed == 0 || !v.ft->running, "no router for a stranger");
	zassert_false(v.ft->running);
	zassert_equal(v_got, 0, "its app got %u messages from a stranger", v_got);
	zassert_equal(v_cfg, 0, "configuration data from a stranger");

	/* Back home, all of it works. */
	zassert_ok(onrp_node_stop(&v));
	zassert_ok(onrp_node_stop(&x));
	onrp_sim_link_loss_set(&w, d_sink, d_v, 140); /* 70 dB */
	v_up = false;
	zassert_ok(onrp_node_start(&v));
	wait_up(true, 90);
	zassert_true(onrp_node_send(&sink, V_ID, ONRP_NODE_ENDPOINT_APP, ONRP_NODE_QOS_1, "hi", 2) > 0);
	onrp_sim_run_for(&w, MS(8000));
	zassert_equal(v_got, 1);
}

ZTEST(mesh_stranger_ft, test_a_new_device)
{
	run(false);
}

ZTEST(mesh_stranger_ft, test_a_member_coming_back)
{
	run(true);
}

ZTEST_SUITE(mesh_stranger_ft, NULL, NULL, NULL, NULL, NULL);
