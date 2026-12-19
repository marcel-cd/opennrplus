// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * Association Requests nobody answers (pt_noresp.c). The
 * gateway; one node near it. The gateway's unicasts to the node are cut
 * (the simulator's unicast block): the node hears every beacon, the
 * gateway every request, no answer arrives.
 *  - A new association: after the bound the PT selects an FT again
 *    (as on dectRachResourceFailure's expiry, -4 5.3.3), hearing beacons
 *    all the while; with the answers back it associates.
 *  - A change of operating mode (made a router): after the bound the
 *    change is given up, the FT stops, the node stays associated as a
 *    plain PT.
 *  - The bench's loop: the gateway goes away while the change waits for
 *    its answer and comes back. The node associates again at once; no
 *    answer is dropped because of its state. (Before: the change outlived
 *    the association, the new request left the state "none", every answer
 *    was dropped and the node asked for ever.)
 */

#include <zephyr/sys/byteorder.h>
#include <zephyr/ztest.h>

#include <onrp/mac/airtime.h>

#include "mesh_net.h"
#include "scenario.h"

#define GW         0
#define N          1
#define NORESP_MAX 16U /* MAC_ASSOC_NORESP_MAX (src/mac/core/mac_consts.h) */

static struct onrp_sim w;

static const struct onrp_airtime_profile listening = {
	.id = 9,
	.name = "listening",
	.label = "Spares, no slot",
	.link = {.repetition = 0, .length = ONRP_AIRTIME_LENGTH_NETWORK, .listen_every = 1,
		 .always_listen = true},
};

static const struct onrp_airtime_profile *select_profile(const struct onrp_airtime_who *who)
{
	return who->pledge     ? NULL
	       : who->ft_mode   ? &test_router
	       : who->can_route ? &listening
				: NULL;
}

static struct mesh *setup(uint64_t seed, bool capable)
{
	struct mesh *m;

	world_init(&w, seed, 0);
	onrp_airtime_selector_set(select_profile);
	zassert_ok(onrp_airtime_profile_register(&listening));
	m = mesh_init(&w);
	m->router_idle_s = 65535;
	(void)mesh_gw(m, 0, 0, TEST_CHANNEL(0));
	if (capable) {
		(void)mesh_capable(m, 30, 0, 0, 0);
	} else {
		(void)mesh_leaf(m, 30, 0, 0);
	}
	return m;
}

static void block(struct mesh *m, bool on)
{
	onrp_sim_unicast_block(&w, m->node[GW].ix, m->node[N].ix, on);
}

static uint32_t secs_since(uint64_t t0)
{
	return (uint32_t)((onrp_sim_now(&w) - t0) / ONRP_PHY_TICKS_PER_MS / 1000U);
}

static uint32_t dropped(const struct onrp_mac *pt)
{
	return pt->stats.resp_late + pt->stats.resp_state + pt->stats.resp_sender;
}

/* Associated and reporting until its parent makes it a router and its
 * cell's scan chose a channel: then it wants to tell the parent. */
static void until_change(struct mesh *m)
{
	struct mesh_node *nd = &m->node[N];
	const struct onrp_mac *pt = nd->dev.pt;
	uint8_t p[4];

	for (int t = 0; t < 1800 && !nd->dev.ft->running; t++) {
		onrp_sim_run_for(&w, MS(100));
		if (t % 50 == 49 && nd->assoc) {
			sys_put_le32(nd->seq++, p);
			(void)onrp_node_send(&nd->dev, ONRP_NODE_BACKEND, ONRP_NODE_ENDPOINT_APP,
					     ONRP_NODE_QOS_0, p, sizeof(p));
		}
	}
	zassert_true(nd->dev.ft->running, "made a router");
	for (int t = 0; t < 6000 && pt->pt->as.mode_change == MAC_MODE_NONE; t++) {
		onrp_sim_run_for(&w, MS(10));
	}
	zassert_equal(pt->pt->as.mode_change, MAC_MODE_WANT, "its scan chose, it wants to tell");
}

ZTEST(mesh_noresp, test_new_association_selects_again)
{
	struct mesh *m = setup(43, false);
	const struct onrp_mac *pt = m->node[N].dev.pt;

	block(m, true);
	mesh_start(m);
	for (int t = 0; t < 600 && pt->state != ONRP_MAC_STATE_SYNCED; t++) {
		onrp_sim_run_for(&w, MS(100));
	}
	zassert_equal(pt->state, ONRP_MAC_STATE_SYNCED, "synced to the gateway");

	uint64_t t0 = onrp_sim_now(&w);
	uint32_t b0 = pt->stats.beacons;

	for (int t = 0; t < 900 && pt->state != ONRP_MAC_STATE_SEARCH; t++) {
		onrp_sim_run_for(&w, MS(100));
	}

	uint32_t s = secs_since(t0), b = pt->stats.beacons - b0;

	TC_PRINT("new association: %u requests unanswered in %u s, %u beacons heard, then FT "
		 "selection\n", pt->stats.ra_noresp, s, b);
	zassert_equal(pt->state, ONRP_MAC_STATE_SEARCH, "it gave up: FT selection again");
	zassert_equal(pt->stats.ra_noresp, NORESP_MAX, "after the bound");
	zassert_true(b + 1U >= s / 2U, "beacons heard meanwhile: %u in %u s", b, s);
	zassert_equal(dropped(pt), 0, "no answer came");

	block(m, false);
	for (int t = 0; t < 900 && pt->pt->as.state != ONRP_MAC_ASSOC_DONE; t++) {
		onrp_sim_run_for(&w, MS(100));
	}
	zassert_equal(pt->pt->as.state, ONRP_MAC_ASSOC_DONE, "answered again: associated");
	mesh_check(m);
}

ZTEST(mesh_noresp, test_mode_change_given_up)
{
	struct mesh *m = setup(44, true);
	struct mesh_node *nd = &m->node[N];
	const struct onrp_mac *pt = nd->dev.pt;

	mesh_start(m);
	until_change(m);
	block(m, true);

	uint64_t t0 = onrp_sim_now(&w);
	uint32_t b0 = pt->stats.beacons, n0 = pt->stats.ra_noresp;

	for (int t = 0; t < 900 && nd->dev.ft->running; t++) {
		onrp_sim_run_for(&w, MS(100));
	}

	uint32_t s = secs_since(t0), b = pt->stats.beacons - b0;

	TC_PRINT("mode change: %u requests unanswered in %u s, %u beacons heard, then given up\n",
		 pt->stats.ra_noresp - n0, s, b);
	zassert_false(nd->dev.ft->running, "the change given up: its FT stopped");
	zassert_equal(pt->stats.ra_noresp - n0, NORESP_MAX, "after the bound");
	zassert_equal(pt->pt->as.state, ONRP_MAC_ASSOC_DONE, "still associated ...");
	zassert_false(pt->pt->as.ft_mode, "... as a plain PT");
	zassert_false(pt->pt->as.appointed, "the role went back");
	zassert_equal(pt->pt->as.mode_change, MAC_MODE_NONE);
	zassert_equal(pt->state, ONRP_MAC_STATE_SYNCED);
	zassert_true(b + 1U >= s / 2U, "beacons heard meanwhile: %u in %u s", b, s);
	zassert_equal(dropped(pt), 0, "no answer came");
	mesh_check(m);
}

ZTEST(mesh_noresp, test_parent_gone_during_the_change)
{
	struct mesh *m = setup(45, true);
	struct mesh_node *nd = &m->node[N];
	const struct onrp_mac *pt = nd->dev.pt;

	mesh_start(m);
	until_change(m);
	block(m, true);
	for (int t = 0; t < 400 && pt->pt->as.mode_change != MAC_MODE_SENT; t++) {
		onrp_sim_run_for(&w, MS(10));
	}
	zassert_equal(pt->pt->as.mode_change, MAC_MODE_SENT, "the change asked for");
	onrp_sim_run_for(&w, MS(1000));
	mesh_stop_node(m, GW);
	for (int t = 0; t < 600 && pt->state != ONRP_MAC_STATE_SEARCH; t++) {
		onrp_sim_run_for(&w, MS(100));
	}
	zassert_equal(pt->state, ONRP_MAC_STATE_SEARCH, "its parent lost");
	zassert_equal(pt->pt->as.mode_change, MAC_MODE_NONE, "the change went with the association");
	onrp_sim_run_for(&w, MS(30000));

	uint64_t t0 = onrp_sim_now(&w);

	block(m, false);
	mesh_start_node(m, GW);
	for (int t = 0; t < 1200 && pt->pt->as.state != ONRP_MAC_ASSOC_DONE; t++) {
		onrp_sim_run_for(&w, MS(100));
	}
	TC_PRINT("parent back: associated after %u s, %u requests unanswered, %u answers dropped "
		 "(state)\n", secs_since(t0), pt->stats.ra_noresp, pt->stats.resp_state);
	zassert_equal(pt->pt->as.state, ONRP_MAC_ASSOC_DONE, "associated again");
	zassert_equal(pt->stats.resp_state, 0, "no answer dropped because of its state");
	mesh_check(m);
}

ZTEST_SUITE(mesh_noresp, NULL, NULL, NULL, NULL, NULL);
