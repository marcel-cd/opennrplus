// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The sink stopped while a message down is in its MAC's queue and started
 * again (the gateway radio at every new network or MAC configuration from
 * its host). The MAC's queue goes without a report; the data service
 * takes the message back (onrp_net_on_mac_stop()) and it goes again.
 *  - To a child: taken back (a child that associates anew also clears
 *    what waited for it).
 *  - To a leaf behind a router: before, nothing cleared it — it waited
 *    for the MAC's report for ever, every later message to the leaf
 *    waited behind it, and once the send buffers were full the sink
 *    refused every message down. Now each one arrives and the buffers
 *    are free again.
 */

#include <string.h>

#include <zephyr/ztest.h>

#include "mesh_net.h"
#include "scenario.h"

#define GW 0
#define A  1
#define L  2

static struct onrp_sim w;

/* The gateway's send buffers in use; *in_mac: of them with a PDU in the MAC. */
static unsigned int used(const struct mesh *m, unsigned int *in_mac)
{
	const struct onrp_net *n = &m->node[GW].dev.net;
	unsigned int k = 0;

	*in_mac = 0;
	for (unsigned int i = 0; i < ONRP_NET_TX_BUFS; i++) {
		k += n->tx[i].used ? 1U : 0U;
		*in_mac += n->tx[i].used && n->tx[i].mac_handle != 0U ? 1U : 0U;
	}
	return k;
}

/* The gateway; router A; leaf L that hears only A (`behind`), else a
 * second child of the gateway. */
static struct mesh *setup(uint64_t seed, bool behind)
{
	struct mesh *m;

	world_init(&w, seed, 0);
	m = mesh_init(&w);
	m->router_idle_s = 65535; /* A stays a router */
	(void)mesh_gw(m, 0, 0, TEST_CHANNEL(0));
	(void)mesh_capable(m, 40, 0, 0, 0);
	(void)mesh_leaf(m, behind ? 90 : 20, behind ? 0 : 20, 0);
	if (behind) {
		onrp_sim_link_loss_set(&w, m->node[GW].ix, m->node[L].ix, ONRP_SIM_LOSS_BLOCKED);
	}
	mesh_start(m);
	for (int s = 0; s < 300 && mesh_parent(m, L) != (behind ? A : GW); s += 10) {
		mesh_run(m, 10000, 5000);
	}
	zassert_equal(mesh_parent(m, L), behind ? A : GW, "L in its place");
	mesh_run(m, 20000, 5000);
	return m;
}

static int down(struct mesh *m)
{
	static const uint8_t text[] = "down";

	return onrp_net_send(&m->node[GW].dev.net, m->node[GW].dev.ft, m->node[L].long_id,
			     ONRP_NODE_ENDPOINT_APP, text, sizeof(text));
}

/* A message to L in the gateway's MAC; the gateway off and on at once;
 * then until A and L are back in their places. */
static void restart_with_one_queued(struct mesh *m, bool behind)
{
	unsigned int in_mac, n;

	zassert_true(down(m) > 0);
	n = used(m, &in_mac);
	zassert_true(n == 1U && in_mac == 1U, "%u used, %u in the MAC", n, in_mac);
	mesh_stop_node(m, GW);
	mesh_start_node(m, GW);
	n = used(m, &in_mac);
	zassert_true(n == 1U && in_mac == 0U, "taken back: %u used, %u in the MAC", n, in_mac);
	for (int s = 0; s < 400 && (mesh_parent(m, A) != GW || mesh_parent(m, L) != (behind ? A : GW));
	     s += 5) {
		mesh_run(m, 5000, 5000);
	}
	zassert_equal(mesh_parent(m, L), behind ? A : GW, "L back");
	mesh_run(m, 20000, 5000);
}

/* More messages than send buffers, one after the other: each arrives,
 * none is refused; in the end every buffer is free. */
static void all_arrive(struct mesh *m)
{
	unsigned int in_mac, n;

	for (int k = 0; k < 2 * (int)ONRP_NET_TX_BUFS; k++) {
		uint32_t was = m->node[L].dl_got;

		zassert_true(down(m) > 0, "message %d refused", k);
		for (int s = 0; s < 20 && m->node[L].dl_got == was; s++) {
			mesh_run(m, 1000, 5000);
		}
		zassert_true(m->node[L].dl_got > was, "message %d did not arrive", k);
	}
	mesh_run(m, 10000, 5000);
	n = used(m, &in_mac);
	zassert_equal(n, 0U, "%u send buffer(s) still in use", n);
	zassert_equal(mesh_loops(m), 0);
	mesh_check(m);
}

ZTEST(node_restart, test_child)
{
	struct mesh *m = setup(141, false);

	restart_with_one_queued(m, false);
	all_arrive(m);
}

ZTEST(node_restart, test_leaf_behind_a_router)
{
	struct mesh *m = setup(142, true);

	restart_with_one_queued(m, true);
	all_arrive(m);
}

ZTEST_SUITE(node_restart, NULL, NULL, NULL, NULL, NULL);
