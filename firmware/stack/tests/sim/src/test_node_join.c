// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * What an app sees of a join (rule J1): the join's link is plain and
 * carries the join only, so it is none of the app's — its link and parent
 * hooks and onrp_node_status() stay without it, a message of its own is
 * refused, and one that waited from before is given up, not sent there.
 * Once the node has joined, the app's link comes as ever.
 */

#include <errno.h>
#include <string.h>
#include <zephyr/ztest.h>
#include <onrp/sim/node_env.h>
#include <onrp/node_adv.h>
#include <onrp/node_net.h>
#include "scenario.h"

#define SINK_ID   0x00000100U
#define MEMBER_ID 0x00000201U

struct seen {
	bool up;
	unsigned int ups, parents, svc_ups, n_sent, n_data;
	int handle;
	bool delivered;
};

static struct onrp_sim w;
static struct onrp_node sink, member;
static struct seen s_sink, s_member;

static void on_link(void *u, enum onrp_node_link st)
{
	struct seen *s = u;

	s->up = st == ONRP_NODE_LINK_UP;
	s->ups += s->up ? 1U : 0U;
}

static void on_parent(void *u, const struct onrp_node_parent *ft)
{
	(void)ft;
	((struct seen *)u)->parents++;
}

static void on_sent(void *u, int handle, bool delivered)
{
	struct seen *s = u;

	s->n_sent++;
	s->handle = handle;
	s->delivered = delivered;
}

static void on_data(void *u, const struct onrp_node_msg *m)
{
	(void)m;
	((struct seen *)u)->n_data++;
}

/* The node's own join, in its place. */
static void svc_msg(void *ctx, const struct onrp_node_msg *m)
{
	(void)ctx;
	(void)m;
}

static void svc_link(void *ctx, enum onrp_node_link st)
{
	((struct seen *)ctx)->svc_ups += st == ONRP_NODE_LINK_UP ? 1U : 0U;
}

static const struct onrp_node_hooks hooks = {
	.link = on_link, .parent = on_parent, .sent = on_sent, .received = on_data};
static const struct onrp_node_svc svc = {
	.ep = ONRP_CVG_EP_COJP, .msg = svc_msg, .link = svc_link, .ctx = &s_member};
static const uint16_t eps[] = {ONRP_NODE_ENDPOINT_APP};

static void node_up(struct onrp_node *n, int ix, enum onrp_node_role role, uint32_t id,
		    struct seen *s)
{
	struct onrp_mac_cfg cfg = cfg_firmware();
	const struct onrp_sim_node_env_cfg ec = {.fixed = test_fixed, .phy = test_phy_cfg()};
	const struct onrp_node_cfg nc = {
		.role = role,
		.long_id = id,
		.channel = TEST_CHANNEL(0),
		.settings = &cfg,
		.endpoints = eps,
		.endpoint_count = 1,
		.hooks = &hooks,
		.user = s,
	};

	memset(s, 0, sizeof(*s));
	zassert_ok(onrp_sim_node_env(&w, ix, n, &nc, &ec));
	zassert_ok(onrp_node_keys_set(n, 0, test_cipher_key, test_integrity_key));
}

static int send(enum onrp_node_qos qos)
{
	return onrp_node_send(&member, ONRP_NODE_BACKEND, ONRP_NODE_ENDPOINT_APP, qos, "hi", 2);
}

ZTEST(node_join, test_apps_see_no_join_link)
{
	struct onrp_node_status st;
	int h;

	world_init(&w, 5, 0);
	node_up(&sink, node_at(&w, 0, 0), ONRP_NODE_ROLE_SINK, SINK_ID, &s_sink);
	node_up(&member, node_at(&w, 20, 0), ONRP_NODE_ROLE_NODE, MEMBER_ID, &s_member);
	onrp_node_svc_set(&member, &svc);
	zassert_ok(onrp_node_start(&sink));
	zassert_ok(onrp_mac_join_open(onrp_node_ft(&sink), 120));

	/* One waits for a link; then the node joins. */
	h = send(ONRP_NODE_QOS_1);
	zassert_true(h > 0, "%d", h);
	zassert_ok(onrp_node_start_pledge(&member, NULL));
	onrp_sim_run_for(&w, MS(30000));
	zassert_true(onrp_mac_link_pledge(onrp_node_ft(&sink), MEMBER_ID), "a join link");
	zassert_equal(s_member.svc_ups, 1, "the join hears its link");
	zassert_equal(sink.net.stats.join_only, 0, "an app's message over the join link");
	zassert_equal(member.net.stats.pdu_out, 0);
	zassert_true(s_member.n_sent == 1 && s_member.handle == h && !s_member.delivered,
		     "given up, and said so: %u", s_member.n_sent);

	/* The app's side: no link, no parent, nothing goes. */
	zassert_equal(s_member.ups, 0);
	zassert_equal(s_member.parents, 0);
	zassert_ok(onrp_node_status(&member, &st));
	zassert_true(st.joining && !st.linked);
	zassert_equal(send(ONRP_NODE_QOS_0), -EAGAIN);
	zassert_equal(send(ONRP_NODE_QOS_1), -EAGAIN);
	/* The join's own endpoint goes, though the app declared only its own. */
	zassert_true(onrp_node_send(&member, ONRP_NODE_BACKEND, ONRP_CVG_EP_COJP,
				    ONRP_NODE_QOS_0, "j", 1) > 0, "the join's message");

	/* Joined (it has the keys): its own link. */
	zassert_ok(onrp_node_stop(&member));
	zassert_ok(onrp_node_start(&member));
	onrp_sim_run_for(&w, MS(15000));
	zassert_ok(onrp_node_status(&member, &st));
	zassert_true(st.linked && !st.joining);
	zassert_true(s_member.up && s_member.ups == 1 && s_member.parents == 1);
	h = send(ONRP_NODE_QOS_1);
	zassert_true(h > 0);
	onrp_sim_run_for(&w, MS(10000));
	zassert_true(s_member.handle == h && s_member.delivered && s_sink.n_data == 1);
}

/* An app that declares no endpoint has its own, for QoS 0 and QoS 1. */
ZTEST(node_join, test_no_endpoint_declared)
{
	struct onrp_mac_cfg cfg = cfg_firmware();
	const struct onrp_sim_node_env_cfg ec = {.fixed = test_fixed, .phy = test_phy_cfg()};
	const struct onrp_node_cfg nc = {
		.role = ONRP_NODE_ROLE_NODE,
		.long_id = MEMBER_ID,
		.channel = TEST_CHANNEL(0),
		.settings = &cfg,
		.hooks = &hooks,
		.user = &s_member,
	};
	int h;

	world_init(&w, 5, 0);
	node_up(&sink, node_at(&w, 0, 0), ONRP_NODE_ROLE_SINK, SINK_ID, &s_sink);
	memset(&s_member, 0, sizeof(s_member));
	zassert_ok(onrp_sim_node_env(&w, node_at(&w, 20, 0), &member, &nc, &ec));
	zassert_ok(onrp_node_keys_set(&member, 0, test_cipher_key, test_integrity_key));
	zassert_ok(onrp_node_start(&sink));
	zassert_ok(onrp_node_start(&member));
	onrp_sim_run_for(&w, MS(15000));
	zassert_true(send(ONRP_NODE_QOS_0) > 0);
	h = send(ONRP_NODE_QOS_1);
	zassert_true(h > 0, "%d", h);
	onrp_sim_run_for(&w, MS(10000));
	zassert_true(s_member.handle == h && s_member.delivered, "confirmed by the sink");
	zassert_equal(s_sink.n_data, 2, "both arrived: %u", s_sink.n_data);
	zassert_equal(onrp_node_send(&member, ONRP_NODE_BACKEND, 0x1234, ONRP_NODE_QOS_0, "x", 1),
		      -ENOENT, "not the app's endpoint");
}

/* The join's part of onrp_node_start() and onrp_node_stop(): a device
 * without a network is the join's, one with a network starts as it is. */
static int svc_take;   /* what the service's start says */
static bool svc_ended; /* what its stop says */
static unsigned int svc_starts, svc_stops;

static int svc_start(void *ctx)
{
	ARG_UNUSED(ctx);
	svc_starts++;
	return svc_take;
}

static bool svc_stop(void *ctx)
{
	ARG_UNUSED(ctx);
	svc_stops++;
	return svc_ended;
}

ZTEST(node_join, test_start_and_stop_ask_the_join)
{
	static const struct onrp_node_svc s = {
		.ep = ONRP_CVG_EP_COJP, .msg = svc_msg, .link = svc_link,
		.start = svc_start, .stop = svc_stop, .ctx = &s_member};
	struct onrp_node_status st;

	world_init(&w, 5, 0);
	node_up(&member, node_at(&w, 20, 0), ONRP_NODE_ROLE_NODE, MEMBER_ID, &s_member);
	onrp_node_svc_set(&member, &s);
	svc_starts = 0;
	svc_stops = 0;

	/* Without a network: the join takes the start, the node does not run. */
	svc_take = 1;
	zassert_ok(onrp_node_start(&member));
	zassert_ok(onrp_node_status(&member, &st));
	zassert_false(st.running, "the join's, not started");
	svc_take = -EALREADY;
	zassert_equal(onrp_node_start(&member), -EALREADY, "it tries already");
	/* Stopped while it tries: the tries end, and that is a stop. */
	svc_ended = true;
	zassert_ok(onrp_node_stop(&member));
	svc_ended = false;
	zassert_equal(onrp_node_stop(&member), -EALREADY);
	zassert_equal(svc_starts, 2);
	zassert_equal(svc_stops, 2);

	/* With a network: as it is; the join's own start and stop pass it by. */
	svc_take = 0;
	zassert_ok(onrp_node_start(&member));
	zassert_ok(onrp_node_status(&member, &st));
	zassert_true(st.running);
	zassert_ok(onrp_node_stop(&member));
	zassert_equal(svc_stops, 3);
	zassert_ok(onrp_node_start_plain(&member));
	zassert_ok(onrp_node_stop_plain(&member));
	zassert_equal(svc_starts, 3, "plain: the join is not asked");
	zassert_equal(svc_stops, 3);
}

ZTEST_SUITE(node_join, NULL, NULL, NULL, NULL, NULL);
