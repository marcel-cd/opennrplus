// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * A node without a slot that keeps one parent until its count of the
 * parent's frames wraps (2^32 of 10 ms: 497 days), and misses a beacon
 * there: its beacon windows go on. The counts are moved on by hand to 20 s
 * before the wrap.
 */

#include <zephyr/ztest.h>

#include "../../../src/mac/core/data_priv.h"
#include "mesh_net.h"
#include "scenario.h"

static struct onrp_sim w;

static const struct onrp_airtime_profile no_slot = {
	.id = 5,
	.name = "listening",
	.label = "No slot",
	.link = {.repetition = 0, .length = ONRP_AIRTIME_LENGTH_NETWORK, .listen_every = 1,
		 .always_listen = true},
};

static const struct onrp_airtime_profile *pick(const struct onrp_airtime_who *who)
{
	return who->pledge ? NULL : &no_slot;
}

ZTEST(pt_wrap, test_beacon_missed_at_the_wrap)
{
	const struct onrp_mac *pt;
	struct onrp_mac_pt_state *p;
	struct mesh *m;
	uint32_t k;
	int16_t loss;

	world_init(&w, 11, 0);
	zassert_ok(onrp_airtime_profile_register(&no_slot));
	onrp_airtime_selector_set(pick);
	m = mesh_init(&w);
	(void)mesh_gw(m, 0, 0, TEST_CHANNEL(0));
	(void)mesh_leaf(m, 30, 0, 0);
	mesh_start(m);
	mesh_run(m, 120000, 5000);
	pt = m->node[1].dev.pt;
	p = m->node[1].dev.pt->pt;
	zassert_equal(mesh_parent(m, 1), 0);
	zassert_false(p->as.alloc.valid, "no slot");

	k = (UINT32_MAX - 2000U - p->base_frame) / 1000U * 1000U;
	p->base_frame += k;
	p->cb_frame += k;
	p->ra.rach_frame += k;
	p->ra.cur_frame += k;
	p->as.alloc.first += k;
	p->d.ka_frame += k;
	while (p->base_frame + p->n_next > 0x80000000U) {
		onrp_sim_run_for(&w, MS(100)); /* until the next window is past the wrap */
	}
	loss = onrp_sim_link_loss(&w, m->node[0].ix, m->node[1].ix);
	onrp_sim_link_loss_set(&w, m->node[0].ix, m->node[1].ix, ONRP_SIM_LOSS_BLOCKED);
	onrp_sim_run_for(&w, MS(2100));
	onrp_sim_link_loss_set(&w, m->node[0].ix, m->node[1].ix, loss);
	mesh_run(m, 60000, 5000);
	zassert_equal(mesh_parent(m, 1), 0);
	zassert_true(mac_pt_frame_of(pt, mac_now(pt)) < 0x80000000U);
}

static void after(void *f)
{
	ARG_UNUSED(f);
	onrp_airtime_selector_set(test_airtime_select); /* the tests' app for the others */
}

ZTEST_SUITE(pt_wrap, NULL, NULL, NULL, after, NULL);
