// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * A message down to a child that always listens (ft_ra.c): it goes
 * at once, by the FT's timer, in a block free for a unicast. When that
 * send fails — the FT's unicast TX slots both taken (association answers,
 * releases, the answers of an update's transfer) — it is tried again a
 * frame on. Before, its retry time was cleared: the message waited for an
 * event that never came, every later one behind it, until the child's
 * share of the send buffers was full. On the bench of 2026-12-09 for 20
 * minutes: the update's control never reached the router Thingy.
 *
 * And when the message before it is still with the radio at that moment:
 * the same, a frame on. (Before: its try was cleared too; on the bench of
 * 2026-12-14 a board was never told the end of its transfer slot, and the
 * update's "take into use" behind it never reached it.)
 */

#include <zephyr/ztest.h>

#include "mesh_net.h"
#include "scenario.h"

#define GW 0
#define N  1

static struct onrp_sim w;

ZTEST(mesh_listen_retry, test_message_after_busy_tx_slots)
{
	static const uint8_t msg[] = "diagnostics on";
	bool faked[ONRP_MAC_FT_TX_SLOTS] = {false};
	struct onrp_mac *ft;
	struct mesh *m;
	bool listens = false;
	uint32_t got0;

	world_init(&w, 301, 0);
	m = mesh_init(&w);
	(void)mesh_gw(m, 0, 0, TEST_CHANNEL(0));
	(void)mesh_capable(m, 30, 0, 0, 0); /* may route: always listens (test_spare) */
	mesh_start(m);
	m->node[GW].dev.ft->ft->by_need = true; /* N stays a node: no ask, no router */
	mesh_run(m, 60000, 5000);
	zassert_equal(mesh_parent(m, N), GW);
	ft = m->node[GW].dev.ft;
	for (unsigned int i = 0; i < ONRP_MAC_CHILD_MAX; i++) {
		const struct onrp_mac_child *c = &ft->ft->child[i];

		listens |= c->used && c->long_id == m->node[N].long_id && c->lk.always_listen;
	}
	zassert_true(listens, "N always listens");

	/* Both unicast TX slots taken for 2 s: the message's first try finds
	 * none (frame 0: they meet no block from now on). */
	for (unsigned int i = 0; i < ONRP_MAC_FT_TX_SLOTS; i++) {
		if (!ft->ft->utx[i].busy) {
			ft->ft->utx[i].busy = true;
			ft->ft->utx[i].frame = 0;
			faked[i] = true;
		}
	}
	got0 = m->node[N].dl_got;
	zassert_true(onrp_net_send(&m->node[GW].dev.net, ft, m->node[N].long_id, ONRP_NODE_ENDPOINT_APP,
				   msg, sizeof(msg)) > 0);
	onrp_sim_run_for(&w, MS(2000));
	for (unsigned int i = 0; i < ONRP_MAC_FT_TX_SLOTS; i++) {
		ft->ft->utx[i].busy = faked[i] ? false : ft->ft->utx[i].busy;
	}
	mesh_run(m, 10000, 5000);
	zassert_true(m->node[N].dl_got > got0, "the message arrived");
	mesh_check(m);
}

ZTEST(mesh_listen_retry, test_message_while_the_one_before_is_with_the_radio)
{
	static const uint8_t msg[] = "take into use";
	struct onrp_mac_child *c = NULL;
	struct onrp_mac *ft;
	struct mesh *m;
	uint32_t got0;

	world_init(&w, 302, 0);
	m = mesh_init(&w);
	(void)mesh_gw(m, 0, 0, TEST_CHANNEL(0));
	(void)mesh_capable(m, 30, 0, 0, 0);
	mesh_start(m);
	m->node[GW].dev.ft->ft->by_need = true;
	mesh_run(m, 60000, 5000);
	zassert_equal(mesh_parent(m, N), GW);
	ft = m->node[GW].dev.ft;
	for (unsigned int i = 0; i < ONRP_MAC_CHILD_MAX; i++) {
		if (ft->ft->child[i].used && ft->ft->child[i].long_id == m->node[N].long_id) {
			c = &ft->ft->child[i];
		}
	}
	zassert_true(c != NULL && c->lk.always_listen, "N always listens");

	/* As if the message before it were still with the radio for 300 ms. */
	c->d.dl_utx = true;
	got0 = m->node[N].dl_got;
	zassert_true(onrp_net_send(&m->node[GW].dev.net, ft, m->node[N].long_id, ONRP_NODE_ENDPOINT_APP,
				   msg, sizeof(msg)) > 0);
	onrp_sim_run_for(&w, MS(300));
	zassert_equal(m->node[N].dl_got, got0, "not while the radio has the one before");
	c->d.dl_utx = false;
	mesh_run(m, 10000, 5000);
	zassert_true(m->node[N].dl_got > got0, "the message arrived");
	mesh_check(m);
}

ZTEST_SUITE(mesh_listen_retry, NULL, NULL, NULL, NULL, NULL);
