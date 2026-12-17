// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The network's beacon channel (beacon.network_channel; TS 103 636-4
 * 5.1.5, ft_nbc.c): every parent sends its Network Beacon there too, a
 * node that searches listens there first.
 *  - A node finds the sink, whose cell is on another channel, within one
 *    Network Beacon period and a Cluster Beacon period — not after a pass
 *    over every channel. (Before: a Network Beacon went out on the cell's
 *    own channel only; following one to another channel was never run.)
 *  - A router sends it too, between its own and its PT's times: its two
 *    sides never overlap, and the node it was made for finds it.
 *  - The channel is no parent's own: one listens before it sends, and
 *    sends nothing while another signal is there.
 *  - Two parents whose frames meet: each draws its moment in the frame
 *    anew, so theirs do not fall on each other period after period.
 *    (Before: both took the first free subslot, every time.)
 *  - Every router sends it, whatever else its radio has in that frame.
 */

#include <zephyr/ztest.h>

#include <onrp/sim/node_env.h>
#include <onrp/node_net.h>

#include "scenario.h"

#define SINK_ID 0x00000100U
/* A second network's sink beside it (the test of two parents in step). */
#define IS_SINK(id) ((id) < 0x200U)
#define NBC     TEST_CHANNEL(6)

static struct onrp_sim w;
static struct onrp_node sink, node[3];

/* Routers stay routers without a child (the test of every router). */
static bool routers_stay;

static void add(struct onrp_node *n, uint32_t id, int dev, bool may_route, uint16_t nbc,
		uint8_t room)
{
	static const uint16_t eps[] = {ONRP_NODE_ENDPOINT_APP};
	static const struct onrp_node_hooks none;
	struct onrp_mac_cfg cfg = cfg_firmware();
	const struct onrp_node_cfg nc = {
		.role = IS_SINK(id) ? ONRP_NODE_ROLE_SINK : ONRP_NODE_ROLE_NODE,
		.may_route = may_route,
		.long_id = id,
		.channel = IS_SINK(id) ? TEST_CHANNEL(3 + 2 * (id - SINK_ID)) : 0,
		.settings = &cfg,
		.endpoints = eps,
		.endpoint_count = 1,
		.hooks = &none,
	};
	const struct onrp_sim_node_env_cfg ec = {.fixed = test_fixed, .phy = test_phy_cfg()};

	cfg.radio.channel = 0;
	cfg.beacon.network_channel = nbc;
	cfg.assoc.max_children = room;
	cfg.mesh.router_idle_s = routers_stay ? 65535 : cfg.mesh.router_idle_s;
	zassert_ok(onrp_sim_node_env(&w, dev, n, &nc, &ec));
	zassert_ok(onrp_node_keys_set(n, 0, test_cipher_key, test_integrity_key));
	zassert_ok(onrp_node_start(n));
}

/* Seconds until node i has a parent, at most `secs`. */
static unsigned int until_linked(int i, unsigned int secs)
{
	struct onrp_node_status st;
	unsigned int t = 0;

	for (; t < secs * 10U; t++) {
		zassert_ok(onrp_node_status(&node[i], &st));
		if (st.linked) {
			break;
		}
		onrp_sim_run_for(&w, MS(100));
	}
	return (t + 9U) / 10U;
}

/* The sink up for 5 s, then one node starts: how long until it is linked. */
static unsigned int one_node(uint64_t seed, uint16_t nbc)
{
	world_init(&w, seed, 0);
	add(&sink, SINK_ID, node_at(&w, 0, 0), false, nbc, 8);
	onrp_sim_run_for(&w, MS(5000));
	add(&node[0], 0x201, node_at(&w, 20, 0), false, nbc, 8);
	return until_linked(0, 60);
}

ZTEST(mesh_nbc, test_found_on_the_beacon_channel)
{
	unsigned int worst = 0, plain = 0;

	for (uint64_t seed = 81; seed < 86; seed++) {
		unsigned int with = one_node(seed, NBC);
		unsigned int without = one_node(seed, 0);

		TC_PRINT("seed %u: linked after %u s with the beacon channel, %u s without\n",
			 (unsigned int)seed, with, without);
		worst = MAX(worst, with);
		plain = MAX(plain, without);
	}
	/* One Network Beacon period (4 s), one Cluster Beacon period (2 s)
	 * and the association. */
	zassert_true(worst <= 9, "%u s", worst);
	zassert_true(worst < plain, "no faster than a pass over every channel");
}

ZTEST(mesh_nbc, test_a_router_sends_it_too)
{
	struct onrp_node_status st;
	unsigned int below = 0;

	world_init(&w, 71, 0);
	add(&sink, SINK_ID, node_at(&w, 0, 0), false, NBC, 2);
	add(&node[0], 0x201, node_at(&w, 20, 0), true, NBC, 2);
	add(&node[1], 0x202, node_at(&w, 0, 20), true, NBC, 2);
	add(&node[2], 0x203, node_at(&w, 15, 15), false, NBC, 2);
	for (int t = 0; t < 600; t++) {
		unsigned int n = 0;

		below = 0;
		for (int i = 0; i < 3; i++) {
			zassert_ok(onrp_node_status(&node[i], &st));
			n += st.linked;
			below += st.linked && st.parent != SINK_ID;
		}
		if (n == 3) {
			break;
		}
		onrp_sim_run_for(&w, MS(1000));
	}
	zassert_equal(below, 1, "the third one has a router as its parent");
	onrp_sim_run_for(&w, MS(60000));
	for (int i = 0; i < 3; i++) {
		zassert_equal(node[i].mux.stats.overlaps, 0, "node %d: its two sides overlapped", i);
		zassert_ok(onrp_node_status(&node[i], &st));
		zassert_true(st.linked, "node %d lost its parent", i);
	}
}

/* Every router sends it, 15 times a minute. (A router whose Network
 * Beacon fell into the frame of its last-minute scan every time never
 * sent one, and a node that searched did not hear it: the simulator's
 * story of the router that dies has that case, simulator/engine/test.) */
ZTEST(mesh_nbc, test_every_router_sends_it)
{
	struct onrp_node_status st;
	uint32_t before[3];
	unsigned int routers = 0;

	routers_stay = true;
	for (uint64_t seed = 61; seed < 73; seed++) {
		world_init(&w, seed, 0);
		add(&sink, SINK_ID, node_at(&w, 0, 0), false, NBC, 2);
		for (int i = 0; i < 3; i++) {
			add(&node[i], 0x201U + (uint32_t)i, node_at(&w, 10 * (i + 1), 0), true, NBC, 2);
		}
		onrp_sim_run_for(&w, MS(180000));
		for (int i = 0; i < 3; i++) {
			before[i] = onrp_mac_stats(node[i].ft)->nbc;
		}
		onrp_sim_run_for(&w, MS(60000));
		for (int i = 0; i < 3; i++) {
			uint32_t n = onrp_mac_stats(node[i].ft)->nbc - before[i];

			zassert_ok(onrp_node_status(&node[i], &st));
			if (!st.routing) {
				continue;
			}
			routers++;
			zassert_true(n >= 12, "seed %u, node %d: %u in a minute", (unsigned int)seed, i,
				     (unsigned int)n);
		}
	}
	routers_stay = false;
	TC_PRINT("%u routers in 12 networks, each sends its Network Beacon there\n", routers);
	zassert_true(routers >= 24);
}

ZTEST(mesh_nbc, test_listens_before_it_sends)
{
	const struct onrp_sim_interferer other = {.carrier = NBC, .power_q1 = 2 * -60};
	const struct onrp_mac_stats *s;

	world_init(&w, 91, 0);
	zassert_true(onrp_sim_interferer_add(&w, &other) >= 0);
	add(&sink, SINK_ID, node_at(&w, 0, 0), false, NBC, 8);
	s = onrp_mac_stats(sink.ft);
	onrp_sim_run_for(&w, MS(30000));
	zassert_equal(s->nbc, 0, "sent into a busy channel");
	zassert_true(s->nbc_busy >= 5, "%u", (unsigned int)s->nbc_busy);
	zassert_equal(s->tx_err, 0, "a busy channel is no error");

	onrp_sim_interferers_clear(&w);
	onrp_sim_run_for(&w, MS(30000));
	zassert_true(s->nbc >= 5, "%u", (unsigned int)s->nbc);
}

/* The parents' Network Beacons on the beacon channel: how many, and how
 * many began while another one was on air. */
static struct {
	uint64_t end;
	unsigned int sent, met;
} air;

static void on_air(void *user, const struct onrp_sim_air *a)
{
	ARG_UNUSED(user);
	if (a->kind != ONRP_SIM_AIR_TX || a->carrier != NBC) {
		return;
	}
	air.sent++;
	air.met += a->start < air.end;
	air.end = a->end;
}

ZTEST(mesh_nbc, test_two_parents_in_step)
{
	static struct onrp_node other;
	const struct onrp_mac_stats *a, *b;

	world_init(&w, 92, 0);
	air.end = 0;
	air.sent = air.met = 0;
	onrp_sim_air_watch(&w, on_air, NULL);
	/* Started at the same moment, the same clock: their frames fall on
	 * each other, and their Network Beacons are in the same one. */
	add(&sink, SINK_ID, node_at(&w, 0, 0), false, NBC, 8);
	add(&other, SINK_ID + 1U, node_at(&w, 10, 0), false, NBC, 8);
	onrp_sim_run_for(&w, MS(400000));
	a = onrp_mac_stats(sink.ft);
	b = onrp_mac_stats(other.ft);
	TC_PRINT("two parents in step: %u + %u sent (%u + %u held back), %u met on air\n",
		 (unsigned int)a->nbc, (unsigned int)b->nbc, (unsigned int)a->nbc_busy,
		 (unsigned int)b->nbc_busy, air.met);
	zassert_true(a->nbc >= 80 && b->nbc >= 80, "one of them hardly gets through");
	zassert_true(air.met * 20U <= air.sent, "%u of %u met", air.met, air.sent);
}

ZTEST_SUITE(mesh_nbc, NULL, NULL, NULL, NULL, NULL);
