// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * An answer to an Association Request that is not proven (rule S1;
 * TS 103 636-4 5.8.5, 5.9.1), at a member: a router reports its cell's new
 * channel to its parent with a new request (rule F1), and a radio beside
 * it answers first, in the parent's name — accepting, with the router's
 * slot — once without MAC security, once with a wrong MIC, once sealed
 * from another parent's address, once sealed without the Association
 * Nonce. None is taken: the router keeps its parent, its slot and its
 * link, the request counts as unanswered and goes again; the parent's
 * own answer to a later one gets the report through.
 */

#include <string.h>

#include <zephyr/ztest.h>

#include "../../../src/mac/core/assoc_priv.h"
#include "answer_forge.h"
#include "mesh_net.h"
#include "scenario.h"

#define GW 0
#define R  1

static struct onrp_sim w;

ZTEST(mesh_fake_answer, test_at_a_member)
{
	static const char *const name[ANSWER_KINDS] = {"plain", "wrong MIC", "another sender",
						       "no nonce"};
	uint8_t pdu[ONRP_MAC_TB_MAX];
	const struct onrp_mac *pt;
	struct onrp_mac *ft, *gw;
	struct mesh *m;
	struct answer_kept k;

	world_init(&w, 11, 0);
	m = mesh_init(&w);
	m->router_idle_s = 65535;
	(void)mesh_gw(m, 0, 0, TEST_CHANNEL(0));
	(void)mesh_capable(m, 30, 0, 0, 0);
	answer_forge_init(&w, 31, 0);
	mesh_start(m);
	pt = m->node[R].dev.pt;
	ft = m->node[R].dev.ft;
	gw = m->node[GW].dev.ft;
	for (int s = 0; s < 600 && ft->state != ONRP_MAC_STATE_BEACON; s += 5) {
		mesh_run(m, 5000, 5000);
	}
	mesh_run(m, 60000, 5000);
	zassert_equal(ft->state, ONRP_MAC_STATE_BEACON, "no router");

	zassert_ok(onrp_mac_ft_channel_move(ft, TEST_CHANNEL(8)));
	for (int s = 0; s < 600 && ft->ft->carrier != TEST_CHANNEL(8); s++) {
		onrp_sim_run_for(&w, MS(100));
	}
	k = answer_keep(pt);
	for (int how = 0; how < ANSWER_KINDS; how++) {
		const struct onrp_mac_stats s0 = pt->stats;
		uint64_t t = answer_forge_window(&w, pt, false, 60000);

		zassert_true(t != 0, "%s: no request", name[how]);
		answer_forge_send(&w, gw, pt, t, pdu,
				  answer_forge_build(gw, pt, mac_ft_child_find(gw, pt->long_id), how,
						     pdu, sizeof(pdu)));
		/* Counted by why: the other parent's opened (its seal is
		 * good) and was dropped for its address. */
		zassert_equal(pt->stats.sec_err - s0.sec_err, how == ANSWER_SENDER ? 0U : 1U, "%s",
			      name[how]);
		zassert_equal(pt->stats.resp_sender - s0.resp_sender, how == ANSWER_SENDER ? 1U : 0U,
			      "%s", name[how]);
		zassert_equal(pt->stats.rx_bad, s0.rx_bad, "%s: not read as an answer", name[how]);
		zassert_equal(pt->stats.ra_noresp - s0.ra_noresp, 1U, "%s: the request answered",
			      name[how]);
		answer_kept(pt, &k, name[how]);
	}
	/* The parent's own answer. */
	for (int s = 0; s < 600 && pt->pt->as.told_cell != TEST_CHANNEL(8); s++) {
		onrp_sim_run_for(&w, MS(100));
	}
	zassert_equal(pt->pt->as.told_cell, TEST_CHANNEL(8), "the report did not get through");
	k.told_cell = TEST_CHANNEL(8);
	k.assoc_ok = pt->stats.assoc_ok;
	memcpy(&k.alloc, &pt->pt->as.alloc, sizeof(k.alloc));
	answer_kept(pt, &k, "the parent's own answer");
	mesh_run(m, 30000, 5000);
	zassert_true(m->node[R].got > 0, "no report at the gateway");
	zassert_equal(pt->pt->as.state, ONRP_MAC_ASSOC_DONE);
}

ZTEST_SUITE(mesh_fake_answer, NULL, NULL, NULL, NULL, NULL);
