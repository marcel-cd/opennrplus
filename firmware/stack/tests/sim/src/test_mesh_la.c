// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * Link adaptation (la.c). Beacons and association run at the
 * signalling MCS (MCS1), a link's data between that and radio.mcs (MCS3
 * here), each end from the CQI in the other's HARQ feedback (TS 103 636-4
 * Table 6.2.2-3) and from how its own blocks fared. The sink and one
 * member, the path loss between them set by hand:
 *  - near (SNR 25 dB): both directions at MCS3 from the first blocks, a
 *    full block of 199 octets;
 *  - at the edge (SNR 6 dB): it hears the MCS1 beacons, associates and
 *    carries its data at MCS1 — an MCS3 beacon (9 dB) it would not hear;
 *  - a link that turns bad (25 -> 7.5 dB at once): the block on its way
 *    fails at MCS3, the next ones go lower and arrive, the association
 *    holds; good again, it climbs back to MCS3.
 */

#include <zephyr/ztest.h>

#include <onrp/sim/node_env.h>
#include <onrp/node_net.h>

#include "scenario.h"

#define SINK_ID 0x00000100U
#define NODE_ID 0x00000301U
#define NOISE_DBM (-105)

static struct onrp_sim w;
static struct onrp_node sink, node;
static int sd, nd, tx_dbm;
static unsigned int at_sink, at_node, refused;
static bool up;

static void sink_data(void *u, const struct onrp_node_msg *m)
{
	ARG_UNUSED(u);
	ARG_UNUSED(m);
	at_sink++;
}

static void node_data(void *u, const struct onrp_node_msg *m)
{
	ARG_UNUSED(u);
	ARG_UNUSED(m);
	at_node++;
}

static void node_link(void *u, enum onrp_node_link st)
{
	ARG_UNUSED(u);
	up = st == ONRP_NODE_LINK_UP;
}

/* The path loss that gives this SNR at both ends. */
static void snr_set(int snr_db)
{
	onrp_sim_link_loss_set(&w, sd, nd, (int16_t)(2 * (tx_dbm - NOISE_DBM - snr_db)));
}

static void add(struct onrp_node *n, enum onrp_node_role role, uint32_t id, int dev, uint16_t cell)
{
	static const uint16_t eps[] = {ONRP_NODE_ENDPOINT_APP};
	static const struct onrp_node_hooks h_sink = {.received = sink_data};
	static const struct onrp_node_hooks h_node = {.received = node_data, .link = node_link};
	struct onrp_mac_cfg cfg = cfg_firmware();
	const struct onrp_node_cfg nc = {
		.role = role,
		.long_id = id,
		.channel = cell,
		.settings = &cfg,
		.endpoints = eps,
		.endpoint_count = 1,
		.hooks = role == ONRP_NODE_ROLE_SINK ? &h_sink : &h_node,
	};
	const struct onrp_sim_node_env_cfg ec = {.fixed = test_fixed, .phy = test_phy_cfg()};

	cfg.radio.channel = 0;
	tx_dbm = cfg.radio.tx_power_dbm;
	zassert_ok(onrp_sim_node_env(&w, dev, n, &nc, &ec));
	zassert_ok(onrp_node_keys_set(n, 0, test_cipher_key, test_integrity_key));
}

static void setup(uint64_t seed, int snr_db)
{
	world_init(&w, seed, 0);
	at_sink = at_node = refused = 0;
	up = false;
	sd = node_at(&w, 0, 0);
	nd = node_at(&w, 10, 0);
	add(&sink, ONRP_NODE_ROLE_SINK, SINK_ID, sd, TEST_CHANNEL(0));
	add(&node, ONRP_NODE_ROLE_NODE, NODE_ID, nd, 0);
	snr_set(snr_db);
	zassert_ok(onrp_node_start(&sink));
	zassert_ok(onrp_node_start(&node));
	for (int t = 0; t < 600 && !up; t++) {
		onrp_sim_run_for(&w, MS(100));
	}
	zassert_true(up, "associated at %d dB", snr_db);
}

static const struct onrp_mac_child *child(void)
{
	for (unsigned int i = 0; i < ONRP_MAC_CHILD_MAX; i++) {
		if (sink.ft->ft->child[i].used && sink.ft->ft->child[i].long_id == NODE_ID) {
			return &sink.ft->ft->child[i];
		}
	}
	return NULL;
}

/* n messages each way, the next once the one before is through (or 20 s). */
static void talk(int n)
{
	static const uint8_t p[24] = {0x55};

	for (int i = 0; i < n; i++) {
		unsigned int s0 = at_sink, n0 = at_node;

		refused += onrp_node_send(&node, ONRP_NODE_BACKEND, ONRP_NODE_ENDPOINT_APP, ONRP_NODE_QOS_0,
					  p, sizeof(p)) <= 0;
		refused += onrp_node_send(&sink, NODE_ID, ONRP_NODE_ENDPOINT_APP, ONRP_NODE_QOS_0, p,
					  sizeof(p)) <= 0;
		for (int t = 0; t < 200 && (at_sink == s0 || at_node == n0); t++) {
			onrp_sim_run_for(&w, MS(100));
		}
	}
	onrp_sim_run_for(&w, MS(2000));
}

ZTEST(mesh_la, test_near_runs_at_the_networks_mcs)
{
	setup(81, 25);
	zassert_equal(onrp_mac_data_max(node.pt), 199, "a full block from the start: %u",
		      (unsigned int)onrp_mac_data_max(node.pt));
	talk(5);
	TC_PRINT("near: UL MCS %u, DL MCS %u, SNR %d dB, CQI from the sink %u; %u up, %u down; "
		 "refused %u, slot every %u frames, DL nacked %u retx %u\n",
		 node.pt->pt->d.la.mcs, child()->d.la.mcs, node.pt->pt->d.la.snr_q2 / 4,
		 node.pt->pt->d.la.peer_cqi, at_sink, at_node, refused,
		 (unsigned int)node.pt->pt->as.alloc.repeat, (unsigned int)sink.ft->stats.data.nacked,
		 (unsigned int)sink.ft->stats.data.retx);
	zassert_equal(node.pt->pt->d.la.mcs, 3, "uplink at radio.mcs");
	zassert_equal(child()->d.la.mcs, 3, "downlink at radio.mcs");
	zassert_equal(node.pt->pt->d.la.peer_cqi, 5, "the sink reports MCS-4 (Table 6.2.2-3)");
	zassert_equal(at_sink, 5);
	zassert_equal(at_node, 5);
}

ZTEST(mesh_la, test_edge_associates_and_runs_at_mcs1)
{
	setup(82, 6);
	talk(8);
	TC_PRINT("edge: SNR %d dB, UL MCS %u, DL MCS %u; %u up, %u down, lost %u\n",
		 node.pt->pt->d.la.snr_q2 / 4, node.pt->pt->d.la.mcs, child()->d.la.mcs, at_sink,
		 at_node, (unsigned int)node.pt->stats.lost);
	zassert_true(node.pt->pt->d.la.snr_q2 < 4 * 9, "below what an MCS3 beacon needs");
	zassert_equal(node.pt->pt->d.la.mcs, 1, "uplink at the signalling MCS");
	zassert_equal(child()->d.la.mcs, 1, "downlink at the signalling MCS");
	zassert_equal(at_sink, 8, "its data arrives");
	zassert_equal(at_node, 8);
	zassert_equal(node.pt->stats.lost, 0, "the link holds");
}

ZTEST(mesh_la, test_link_turns_bad_and_recovers)
{
	uint32_t lost0;

	setup(83, 25);
	talk(5);
	zassert_equal(node.pt->pt->d.la.mcs, 3);
	lost0 = node.pt->stats.lost;
	at_sink = at_node = 0;

	snr_set(7); /* MCS3 (9 dB) no longer gets through; MCS1 does */
	talk(12);
	TC_PRINT("bad: SNR %d dB, UL MCS %u, DL MCS %u; %u up, %u down of 12; UL blocks lost %u, "
		 "again %u\n",
		 node.pt->pt->d.la.snr_q2 / 4, node.pt->pt->d.la.mcs, child()->d.la.mcs, at_sink,
		 at_node, (unsigned int)node.pt->stats.data.failed,
		 (unsigned int)node.pt->stats.data.retx);
	zassert_true(node.pt->pt->d.la.mcs < 3, "the uplink fell back");
	zassert_true(child()->d.la.mcs < 3, "the downlink fell back");
	zassert_equal(node.pt->stats.lost, lost0, "the association held");
	zassert_equal(at_sink, 12, "every message up arrived (the DLC repeats what failed)");
	zassert_equal(at_node, 12, "every message down arrived");

	snr_set(25);
	at_sink = at_node = 0;
	talk(40);
	TC_PRINT("good again: UL MCS %u, DL MCS %u; %u up, %u down of 40\n", node.pt->pt->d.la.mcs,
		 child()->d.la.mcs, at_sink, at_node);
	zassert_equal(node.pt->pt->d.la.mcs, 3, "the uplink climbed back");
	zassert_equal(child()->d.la.mcs, 3, "the downlink climbed back");
	zassert_equal(at_sink, 40);
	zassert_equal(at_node, 40);
}

ZTEST_SUITE(mesh_la, NULL, NULL, NULL, NULL, NULL);
