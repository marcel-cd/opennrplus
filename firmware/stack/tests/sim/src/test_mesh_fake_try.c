// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * An answer that is not proven, at a node that tries a better parent
 * (rule S1; TS 103 636-4 5.7, 5.8.5, 5.9.1). Router B is under router A;
 * the gateway comes into its reach and B asks it beside its association
 * (test_mesh_better.c has the scene). A radio beside B answers first, in
 * the gateway's name — accepting, with a slot — once without MAC
 * security, once with a wrong MIC, once sealed from another address, once
 * sealed without the Association Nonce. None is taken: B stays with A on
 * the slot it has, each request counts as unanswered. The gateway's own
 * answer moves it.
 */

#include <string.h>

#include <zephyr/ztest.h>

#include "../../../src/mac/core/assoc_priv.h"
#include "answer_forge.h"
#include "mesh_net.h"
#include "scenario.h"

#define GW 0

static struct onrp_sim w;

static void block(struct mesh *m, int a, int b)
{
	onrp_sim_link_loss_set(&w, m->node[a].ix, m->node[b].ix, ONRP_SIM_LOSS_BLOCKED);
}

ZTEST(mesh_fake_try, test_at_a_node_that_tries)
{
	static const char *const name[ANSWER_KINDS] = {"plain", "wrong MIC", "another sender",
						       "no nonce"};
	uint8_t pdu[ONRP_MAC_TB_MAX];
	const struct onrp_mac *pt;
	struct onrp_mac *gw, *fta;
	struct onrp_mac_alloc slot;
	struct mesh *m;
	int a, b, l;
	int16_t gb;

	world_init(&w, 121, 0);
	m = mesh_init(&w);
	m->router_idle_s = 65535;
	(void)mesh_gw(m, 0, 0, TEST_CHANNEL(0));
	a = mesh_capable(m, 40, 0, 0, 0);
	b = mesh_capable(m, 70, 0, 0, 0);
	l = mesh_leaf(m, 110, 0, 0);
	gb = onrp_sim_link_loss(&w, m->node[GW].ix, m->node[b].ix);
	block(m, GW, b);
	block(m, GW, l);
	block(m, a, l);
	answer_forge_init(&w, 71, 0);
	mesh_start(m);
	for (int s = 0; s < 400 && mesh_parent(m, l) != b; s += 10) {
		mesh_run(m, 10000, 5000);
	}
	zassert_equal(mesh_parent(m, l), b, "the leaf under B");
	zassert_equal(mesh_parent(m, b), a, "B under A");
	mesh_run(m, 30000, 5000);
	pt = m->node[b].dev.pt;
	gw = m->node[GW].dev.ft;
	fta = m->node[a].dev.ft;
	onrp_sim_link_loss_set(&w, m->node[GW].ix, m->node[b].ix, gb);

	for (int how = 0; how < ANSWER_KINDS; how++) {
		const struct onrp_mac_stats s0 = pt->stats;
		uint64_t t = answer_forge_window(&w, pt, true, 3600000);

		zassert_true(t != 0, "%s: B does not try the gateway", name[how]);
		zassert_equal(pt->pt->look.tgt.long_id, MESH_GW_ID);
		memcpy(&slot, &pt->pt->as.alloc, sizeof(slot));
		/* The slot B has with A: any slot would do for a stranger. */
		answer_forge_send(&w, gw, pt, t, pdu,
				  answer_forge_build(gw, pt, mac_ft_child_find(fta, pt->long_id), how,
						     pdu, sizeof(pdu)));
		zassert_equal(pt->stats.sec_err - s0.sec_err, how == ANSWER_SENDER ? 0U : 1U, "%s",
			      name[how]);
		zassert_equal(pt->stats.ra_noresp - s0.ra_noresp, 1U, "%s: the request answered",
			      name[how]);
		zassert_equal(pt->stats.rx_bad, s0.rx_bad, "%s", name[how]);
		zassert_equal(pt->stats.moves, 0, "%s: it moved", name[how]);
		zassert_false(pt->pt->look.moving, "%s: it moves", name[how]);
		zassert_equal(pt->stats.assoc_rej, s0.assoc_rej, "%s: read as a refusal", name[how]);
		zassert_equal(pt->pt->as.state, ONRP_MAC_ASSOC_DONE, "%s", name[how]);
		zassert_equal(pt->pt->parent_id, m->node[a].long_id, "%s: another parent",
			      name[how]);
		zassert_equal(pt->stats.lost, s0.lost, "%s", name[how]);
		zassert_mem_equal(&pt->pt->as.alloc, &slot, sizeof(slot), "%s: another slot",
				  name[how]);
	}
	zassert_equal(mesh_parent(m, b), a);
	/* The gateway's own answer. */
	for (int s = 0; s < 7200 && mesh_parent(m, b) != GW; s += 10) {
		mesh_run(m, 10000, 5000);
	}
	zassert_equal(mesh_parent(m, b), GW, "B did not move to the gateway");
	zassert_equal(pt->stats.moves, 1);
	mesh_check(m);
	zassert_equal(onrp_sim_overflows(&w), 0);
}

ZTEST_SUITE(mesh_fake_try, NULL, NULL, NULL, NULL, NULL);
