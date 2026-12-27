// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * Long messages. A message of up to ONRP_NET_SDU_MAX (1500)
 * octets goes in CVG segments end to end; it takes one of the few long
 * buffers, a short message one of the short ones. The sink; a node that
 * may route near it; two leaves out of the sink's reach behind it; a leaf
 * with the sink.
 *  - 1500 octets up and down over one hop and over two, every octet
 *    right, each message once.
 *  - With QoS 1 the same; two leaves sending 1500 octets at once to a
 *    sink with one long reassembly buffer: both arrive (the second after
 *    its repeat), nothing twice.
 *  - A second long message while the one long TX buffer is taken is
 *    refused; short ones still go.
 */

#include <zephyr/ztest.h>

#include <onrp/mac/airtime.h>
#include <onrp/sim/node_env.h>
#include <onrp/node_net.h>

#include "scenario.h"

#define SINK_ID 0x00000100U
#define R_ID    0x00000201U
#define NEAR_ID 0x00000301U
#define FAR1_ID 0x00000302U
#define FAR2_ID 0x00000303U
#define LONG    1500U

static struct onrp_sim w;
static struct onrp_node sink, router, near, far1, far2;
static unsigned int up1, up2; /* the leaves' links */
static unsigned int got[8], bad[8]; /* at the sink (0-3) and the leaves (4-7), by message id */
static unsigned int ok, lost;

static const struct onrp_airtime_profile listening = {
	.id = 9,
	.name = "listening",
	.label = "Spares, no slot",
	.link = {.repetition = 0, .length = ONRP_AIRTIME_LENGTH_NETWORK, .listen_every = 1,
		 .always_listen = true},
};

/* A node that sleeps: a slot every 2.5 s, listening in every fourth. */
static const struct onrp_airtime_profile sleeping = {
	.id = 10,
	.name = "sleeping",
	.label = "Listens every 10 s",
	.link = {.repetition = 250, .length = ONRP_AIRTIME_LENGTH_NETWORK, .listen_every = 4},
};
static bool slow_leaf; /* the first leaf behind the router sleeps */

static const struct onrp_airtime_profile *select_profile(const struct onrp_airtime_who *who)
{
	if (slow_leaf && who->long_id == FAR1_ID && !who->pledge) {
		return &sleeping;
	}
	return who->pledge     ? NULL
	       : who->ft_mode   ? &test_router
	       : who->can_route ? &listening
				: NULL;
}

/* Message `id`: len octets, each a function of its place. */
static void fill(uint8_t *p, size_t len, uint8_t id)
{
	for (size_t i = 0; i < len; i++) {
		p[i] = (uint8_t)(i == 0 ? id : (i * 7U + id) & 0xFFU);
	}
}

static void check(unsigned int at, const struct onrp_node_msg *m)
{
	uint8_t id = m->len > 0 ? m->data[0] : 0xFFU;
	bool good = id < 4U;

	for (size_t i = 1; good && i < m->len; i++) {
		good = m->data[i] == (uint8_t)((i * 7U + id) & 0xFFU);
	}
	if (id < 4U) {
		got[at + id]++;
		bad[at + id] += !good;
	}
}

static void sink_data(void *u, const struct onrp_node_msg *m)
{
	ARG_UNUSED(u);
	check(0, m);
}

static void leaf_data(void *u, const struct onrp_node_msg *m)
{
	ARG_UNUSED(u);
	check(4, m);
}

static void link1(void *u, enum onrp_node_link st)
{
	ARG_UNUSED(u);
	up1 = st == ONRP_NODE_LINK_UP;
}

static void link2(void *u, enum onrp_node_link st)
{
	ARG_UNUSED(u);
	up2 = st == ONRP_NODE_LINK_UP;
}

static void sent(void *u, int handle, bool delivered)
{
	ARG_UNUSED(u);
	ARG_UNUSED(handle);
	ok += delivered;
	lost += !delivered;
}

static void add(struct onrp_node *n, enum onrp_node_role role, uint32_t id, int dev, uint16_t cell)
{
	static const uint16_t eps[] = {ONRP_NODE_ENDPOINT_APP};
	static const struct onrp_node_hooks h_sink = {.received = sink_data, .sent = sent};
	static const struct onrp_node_hooks h_1 = {.received = leaf_data, .link = link1, .sent = sent};
	static const struct onrp_node_hooks h_2 = {.received = leaf_data, .link = link2, .sent = sent};
	static const struct onrp_node_hooks h_none;
	struct onrp_mac_cfg cfg = cfg_firmware();
	const struct onrp_node_cfg nc = {
		.role = role,
		.may_route = id == R_ID,
		.long_id = id,
		.channel = cell,
		.settings = &cfg,
		.endpoints = eps,
		.endpoint_count = 1,
		.hooks = id == SINK_ID   ? &h_sink
			 : id == FAR2_ID ? &h_2
			 : id == R_ID	 ? &h_none
					 : &h_1,
	};
	const struct onrp_sim_node_env_cfg ec = {.fixed = test_fixed, .phy = test_phy_cfg()};

	cfg.radio.channel = 0;
	zassert_ok(onrp_sim_node_env(&w, dev, n, &nc, &ec));
	zassert_ok(onrp_node_keys_set(n, 0, test_cipher_key, test_integrity_key));
}

static int long_msg(struct onrp_node *n, uint32_t to, uint8_t id, enum onrp_node_qos qos,
		    size_t len)
{
	static uint8_t p[LONG + 1U]; /* one more: the message that is too long */

	zassert_true(len <= sizeof(p));
	fill(p, len, id);
	return onrp_node_send(n, to, ONRP_NODE_ENDPOINT_APP, qos, p, len);
}

/* Until `cond` counters reach their targets, at most s seconds; the time it took. */
static unsigned int until(const unsigned int *a, unsigned int ta, const unsigned int *b,
			  unsigned int tb, int s)
{
	uint64_t t0 = onrp_sim_now(&w);

	for (int t = 0; t < 10 * s && (*a < ta || (b != NULL && *b < tb)); t++) {
		onrp_sim_run_for(&w, MS(100));
	}
	return (unsigned int)((onrp_sim_now(&w) - t0) / ONRP_PHY_TICKS_PER_MS);
}

/* far: with the router and the two leaves behind it. */
static void setup(uint64_t seed, bool far)
{
	int sd, rd, nd, f1, f2;

	world_init(&w, seed, 0);
	onrp_airtime_selector_set(select_profile);
	zassert_ok(onrp_airtime_profile_register(&listening));
	zassert_ok(onrp_airtime_profile_register(&sleeping));
	memset(got, 0, sizeof(got));
	memset(bad, 0, sizeof(bad));
	ok = lost = up1 = up2 = 0;
	sd = node_at(&w, 0, 0);
	nd = node_at(&w, 10, 5);
	add(&sink, ONRP_NODE_ROLE_SINK, SINK_ID, sd, TEST_CHANNEL(0));
	zassert_ok(onrp_node_start(&sink));
	if (!far) {
		add(&near, ONRP_NODE_ROLE_NODE, NEAR_ID, nd, 0);
		zassert_ok(onrp_node_start(&near));
		(void)until(&up1, 1, NULL, 0, 120);
		zassert_true(up1, "the leaf with the sink");
		return;
	}
	rd = node_at(&w, 40, 0);
	f1 = node_at(&w, 80, 10);
	f2 = node_at(&w, 80, -10);
	onrp_sim_link_loss_set(&w, sd, f1, ONRP_SIM_LOSS_BLOCKED);
	onrp_sim_link_loss_set(&w, sd, f2, ONRP_SIM_LOSS_BLOCKED);
	add(&router, ONRP_NODE_ROLE_NODE, R_ID, rd, 0);
	add(&far1, ONRP_NODE_ROLE_NODE, FAR1_ID, f1, 0);
	add(&far2, ONRP_NODE_ROLE_NODE, FAR2_ID, f2, 0);
	zassert_ok(onrp_node_start(&router));
	onrp_sim_run_for(&w, MS(30000));
	zassert_ok(onrp_node_start(&far1));
	zassert_ok(onrp_node_start(&far2));
	(void)until(&up1, 1, &up2, 1, 600);
	zassert_true(up1 && up2, "both leaves behind the router");
	onrp_sim_run_for(&w, MS(5000));
}

ZTEST(mesh_long, test_1500_one_hop)
{
	unsigned int t_up, t_down;

	setup(91, false);
	TC_PRINT("the data service: %u octets (send %u short + %u long, take %u + %u); the largest "
		 "message %u\n",
		 (unsigned int)sizeof(struct onrp_net), ONRP_NET_TX_SHORT, ONRP_NET_TX_LONG,
		 ONRP_NET_RX_SHORT, ONRP_NET_RX_LONG,
		 (unsigned int)onrp_net_payload_max(&near.net, ONRP_NODE_BACKEND, ONRP_NODE_ENDPOINT_APP));
	zassert_true(long_msg(&near, ONRP_NODE_BACKEND, 1, ONRP_NODE_QOS_0, LONG) > 0);
	/* The one long TX buffer is taken: a second long one waits its turn
	 * with the app; a short one goes. */
	zassert_equal(long_msg(&near, ONRP_NODE_BACKEND, 2, ONRP_NODE_QOS_0, LONG), -ENOBUFS);
	zassert_true(long_msg(&near, ONRP_NODE_BACKEND, 3, ONRP_NODE_QOS_0, 40) > 0);
	t_up = until(&got[1], 1, &got[3], 1, 120);
	zassert_true(long_msg(&sink, NEAR_ID, 1, ONRP_NODE_QOS_0, LONG) > 0);
	t_down = until(&got[4 + 1], 1, NULL, 0, 120);
	TC_PRINT("one hop: 1500 octets up in %u ms (%u DLC PDUs), down in %u ms; the short one "
		 "beside it: %u\n",
		 t_up, (unsigned int)near.net.stats.pdu_out, t_down, got[3]);
	zassert_equal(got[1], 1, "up, once");
	zassert_equal(bad[1], 0, "every octet right");
	zassert_equal(got[3], 1, "the short message beside it");
	zassert_equal(got[4 + 1], 1, "down, once");
	zassert_equal(bad[4 + 1], 0);
	zassert_equal(onrp_net_payload_max(&near.net, ONRP_NODE_BACKEND, ONRP_NODE_ENDPOINT_APP), LONG);
	zassert_true(long_msg(&near, ONRP_NODE_BACKEND, 2, ONRP_NODE_QOS_0, LONG + 1U) < 0,
		     "longer than the largest message");
}

ZTEST(mesh_long, test_1500_two_hops)
{
	unsigned int t_up, t_down;

	setup(92, true);
	zassert_true(long_msg(&far1, ONRP_NODE_BACKEND, 1, ONRP_NODE_QOS_0, LONG) > 0);
	t_up = until(&got[1], 1, NULL, 0, 180);
	zassert_true(long_msg(&sink, FAR1_ID, 2, ONRP_NODE_QOS_0, LONG) > 0);
	t_down = until(&got[4 + 2], 1, NULL, 0, 180);
	TC_PRINT("two hops: 1500 octets up in %u ms, down in %u ms; the router passed on %u up, "
		 "%u down, lost %u\n",
		 t_up, t_down, (unsigned int)router.net.stats.fwd_out,
		 (unsigned int)router.net.stats.dl_fwd, (unsigned int)router.net.stats.fwd_lost);
	zassert_equal(got[1], 1, "up over the router, once");
	zassert_equal(bad[1], 0);
	zassert_equal(got[4 + 2], 1, "down over the router, once");
	zassert_equal(bad[4 + 2], 0);
	zassert_equal(router.net.stats.fwd_lost, 0);
}

/* Seeds: the repeat's timer once fired a microsecond early and was not set
 * again; with one seed only, another event happened to wake the node. */
static void two_long_at_once(uint64_t seed)
{
	unsigned int t;

	setup(seed, true);
	/* Both leaves at once, QoS 1; the sink reassembles one long message
	 * at a time (ONRP_NET_RX_LONG 1): the other is dropped there; its
	 * sender asks (ARQ Poll IE), is told no, and sends it again. */
	zassert_true(long_msg(&far1, ONRP_NODE_BACKEND, 1, ONRP_NODE_QOS_1, LONG) > 0);
	zassert_true(long_msg(&far2, ONRP_NODE_BACKEND, 2, ONRP_NODE_QOS_1, LONG) > 0);
	t = until(&got[1], 1, &got[2], 1, 280);
	onrp_sim_run_for(&w, MS(20000));
	TC_PRINT("two long QoS 1 messages at once over two hops: both in after %u ms; the sink "
		 "dropped %u segments, the senders asked %u + %u times and repeated %u + %u; "
		 "confirmed %u, lost %u; the router lost %u\n",
		 t, (unsigned int)sink.net.stats.discarded, (unsigned int)far1.net.stats.arq_polls,
		 (unsigned int)far2.net.stats.arq_polls, (unsigned int)far1.net.stats.arq_retx,
		 (unsigned int)far2.net.stats.arq_retx, ok, lost,
		 (unsigned int)router.net.stats.fwd_lost);
	zassert_equal(got[1], 1, "the first, once");
	zassert_equal(got[2], 1, "the second, once");
	zassert_equal(bad[1] + bad[2], 0);
	zassert_equal(ok, 2, "both confirmed by the sink");
	zassert_equal(lost, 0);
	zassert_equal(far1.net.stats.arq_retx + far2.net.stats.arq_retx, 1, "one sent again");
}

ZTEST(mesh_long, test_two_long_at_once_qos1)
{
	for (uint64_t seed = 93; seed < 99; seed++) {
		two_long_at_once(seed);
	}
}

ZTEST(mesh_long, test_long_qos1_down_is_asked_about)
{
	unsigned int t;

	slow_leaf = true;
	setup(94, true);
	slow_leaf = false;
	/* 1500 octets with QoS 1 down over the router to a leaf that listens
	 * every 10 s: the sink's wait for the feedback ends while the router
	 * still holds most of it. It asks (ARQ Poll IE, behind the segments)
	 * instead of sending the lot again. */
	zassert_true(long_msg(&sink, FAR1_ID, 3, ONRP_NODE_QOS_1, LONG) > 0);
	t = until(&ok, 1, NULL, 0, 290);
	onrp_sim_run_for(&w, MS(60000));
	TC_PRINT("1500 octets QoS 1 down over two hops: confirmed after %u ms; the sink asked %u "
		 "times, sent again %u; the leaf got it %u time(s), feedback out %u\n",
		 t, (unsigned int)sink.net.stats.arq_polls, (unsigned int)sink.net.stats.arq_retx,
		 got[4 + 3], (unsigned int)far1.net.stats.fb_out);
	zassert_equal(got[4 + 3], 1, "once");
	zassert_equal(bad[4 + 3], 0);
	zassert_equal(ok, 1, "confirmed");
	zassert_equal(sink.net.stats.arq_retx, 0, "not sent again");
	zassert_true(sink.net.stats.arq_polls >= 1, "asked");
	zassert_equal(router.net.stats.fwd_lost, 0);
}

ZTEST_SUITE(mesh_long, NULL, NULL, NULL, NULL, NULL);
