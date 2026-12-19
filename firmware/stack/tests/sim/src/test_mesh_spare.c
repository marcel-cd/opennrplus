// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * A spare without a slot made a router (rule E1), as the
 * gateway's app gives it: a node that may route gets random access only
 * and always listens. A member that hears only the spare asks for a
 * router; the sink's word reaches the spare in its answers to the spare's
 * random access (its keep-alives), the spare opens its cell, the member
 * associates there and its data goes up and down over two hops; the
 * spare's first scan measures every channel. (Found on the bench
 * 2026-12-05: the word rode only in answers on a slot; in the simulator the
 * scan then skipped every channel its PT's random access held.)
 */

#include <zephyr/ztest.h>

#include <onrp/mac/airtime.h>
#include <onrp/sim/node_env.h>
#include <onrp/node_net.h>

#include "scenario.h"

#define SINK_ID  0x00000100U
#define SPARE_ID 0x00000201U
#define LEAF_ID  0x00000301U

static struct onrp_sim w;
static struct onrp_node sink, spare, leaf;
static unsigned int at_sink, at_leaf;
static bool leaf_up;

/* The gateway app's "listening": no slot, always listening. */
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
		uint16_t cell, unsigned int *count)
{
	static const uint16_t eps[] = {ONRP_NODE_ENDPOINT_APP};
	static const struct onrp_node_hooks h_data = {.received = on_data};
	static const struct onrp_node_hooks h_leaf = {.received = on_data, .link = on_link};
	struct onrp_mac_cfg cfg = cfg_firmware();
	const struct onrp_node_cfg nc = {
		.role = role,
		.may_route = id == SPARE_ID,
		.long_id = id,
		.channel = cell,
		.settings = &cfg,
		.endpoints = eps,
		.endpoint_count = 1,
		.hooks = id == LEAF_ID ? &h_leaf : &h_data,
		.user = count,
	};
	const struct onrp_sim_node_env_cfg ec = {.fixed = test_fixed, .phy = test_phy_cfg()};

	cfg.radio.channel = 0;
	zassert_ok(onrp_sim_node_env(&w, dev, n, &nc, &ec));
	zassert_ok(onrp_node_keys_set(n, 0, test_cipher_key, test_integrity_key));
}

static unsigned int measured(struct onrp_node *n)
{
	unsigned int k = 0;

	for (int i = 0; i < n->ft->ft->n_chan; i++) {
		k += n->ft->ft->chan[i].done;
	}
	return k;
}

ZTEST(mesh_spare, test_spare_without_a_slot_made_a_router)
{
	static const uint8_t up[] = "up", down[] = "down";
	int sd, rd, ld;

	world_init(&w, 61, 0);
	onrp_airtime_selector_set(select_profile);
	zassert_ok(onrp_airtime_profile_register(&listening));
	at_sink = at_leaf = 0;
	leaf_up = false;
	sd = node_at(&w, 0, 0);
	rd = node_at(&w, 40, 0);
	ld = node_at(&w, 80, 0);
	onrp_sim_link_loss_set(&w, sd, ld, ONRP_SIM_LOSS_BLOCKED);
	add(&sink, ONRP_NODE_ROLE_SINK, SINK_ID, sd, TEST_CHANNEL(0), &at_sink);
	add(&spare, ONRP_NODE_ROLE_NODE, SPARE_ID, rd, 0, NULL);
	add(&leaf, ONRP_NODE_ROLE_NODE, LEAF_ID, ld, 0, &at_leaf);
	zassert_ok(onrp_node_start(&sink));
	zassert_ok(onrp_node_start(&spare));
	/* Looked at when it has just associated: with a router's scan of 5 s
	 * the sink has made it one, with a slot, half a minute later. */
	for (int t = 0; t < 300 && !spare.linked; t++) {
		onrp_sim_run_for(&w, MS(100));
	}
	zassert_true(spare.linked, "the spare associated");
	zassert_false(spare.pt->pt->as.alloc.valid, "random access only: no slot");
	onrp_sim_run_for(&w, MS(30000));

	zassert_ok(onrp_node_start(&leaf));
	for (int t = 0; t < 4000 && !leaf_up; t++) {
		onrp_sim_run_for(&w, MS(100));
	}
	TC_PRINT("spare a router: %s; leaf linked: %s, after %u asks\n",
		 spare.ft->running ? "yes" : "no", leaf_up ? "yes" : "no",
		 (unsigned int)leaf.pt->stats.asks);
	zassert_true(spare.ft->running, "the sink's word reached the spare without a slot");
	zassert_true(leaf_up && leaf.pt->pt->ft.long_id == SPARE_ID, "the leaf on the spare's cell");

	zassert_true(onrp_node_send(&leaf, ONRP_NODE_BACKEND, ONRP_NODE_ENDPOINT_APP,
			ONRP_NODE_QOS_0, up, 2) > 0);
	zassert_true(onrp_node_send(&sink, LEAF_ID, ONRP_NODE_ENDPOINT_APP, ONRP_NODE_QOS_0, down, 4) > 0);
	onrp_sim_run_for(&w, MS(15000));
	zassert_true(at_sink == 1 && at_leaf == 1, "up %u, down %u over two hops", at_sink, at_leaf);
	/* Its first scan measured every channel: a measurement its PT's
	 * random access held off waits (the simulator, all ten
	 * were skipped, the cell's channel chosen blind). */
	TC_PRINT("the spare's scan: %u of %u channels measured; %u operation(s) refused\n",
		 measured(&spare), (unsigned int)spare.ft->ft->n_chan,
		 (unsigned int)spare.mux.stats.overlaps);
	zassert_equal(measured(&spare), spare.ft->ft->n_chan, "every channel measured");
}

ZTEST_SUITE(mesh_spare, NULL, NULL, NULL, NULL, NULL);
