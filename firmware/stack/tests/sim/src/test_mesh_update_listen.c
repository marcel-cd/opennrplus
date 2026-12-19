// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The update to a child that always listens (the bench of 2026-12-14: a DK
 * that may route and is no router). The gateway and three such nodes of
 * the file's model, with the stack's own links. Each gets the file in its
 * transfer slot, one after the other; then
 *  - the gateway tells each the slot's end, and the slot is gone,
 *  - a message from the gateway reaches each,
 *  - "take into use" reaches each, and it takes the file,
 * and the gateway's send buffers are free again.
 * (Before: a child that always listens gets what the gateway has for it
 * at once, in a block free for it — and its transfer slot left none. It
 * was never told the end, and nothing after it: the board had the file
 * and never installed it, the gateway's buffers filled with what waited
 * for it. Every other update test had children that sleep.)
 */

#include <stdio.h>
#include <string.h>

#include <zephyr/ztest.h>

#include <onrp/mac/airtime.h>

#include "mesh_net.h"
#include "scenario.h"
#include "upd_file.h"
#include <onrp/node_adv.h>
#include <onrp/sink.h>

#define GW 0
#define L  1

#define MODEL_DK 65
#define FILE_LEN 248046U

static struct onrp_sim w;
static uint8_t file[UPD_STORE_CAP];

static void hold(struct mesh *m, struct onrp_ota_ctl *ctl)
{
	uint32_t total = upd_file_make(file, sizeof(file), upd_vendor_a, MODEL_DK,
				       FILE_LEN - ONRP_OTA_FILE_HDR_UUID - ONRP_OTA_CLEAR_LEN, 5,
				       &ctl->image_id);

	ctl->image_len = total - ONRP_OTA_FILE_HDR_UUID;
	memcpy(upd_store(GW)->mem, file, total);
	zassert_ok(onrp_node_update_hold(&m->node[GW].dev, total));
	for (int s = 0; s < 3000 && m->node[GW].upd[ONRP_OTA_EVT_COMPLETE] == 0; s++) {
		upd_run(&w, 10);
	}
	zassert_equal(m->node[GW].upd[ONRP_OTA_EVT_COMPLETE], 1, "the gateway's file checks");
}

static unsigned int used(const struct mesh *m)
{
	unsigned int k = 0;

	for (unsigned int i = 0; i < ONRP_NET_TX_BUFS; i++) {
		k += m->node[GW].dev.net.tx[i].used;
	}
	return k;
}

#define KIDS 3

ZTEST(mesh_update_listen, test_children_that_always_listen)
{
	static const uint8_t msg[] = "diagnostics on";
	struct onrp_ota_ctl ctl = {.process_id = 3, .action = ONRP_OTA_ACTION_DISTRIBUTE};
	struct onrp_mac_child *c[KIDS + 1] = {NULL};
	struct onrp_mac *ft;
	struct mesh *m;
	uint32_t got0[KIDS + 1], t;
	unsigned int have, told, got, taken;

	world_init(&w, 215, 0);
	m = mesh_init(&w);
	/* Not the tests' profiles: the stack's, as a firmware has them — a
	 * node that may route has a slot every second and always listens. */
	onrp_airtime_profiles_reset();
	onrp_airtime_selector_set(NULL);
	m->vendor = upd_vendor_a;
	m->hw_model = MODEL_DK;
	(void)mesh_gw(m, 0, 0, TEST_CHANNEL(0));
	(void)mesh_capable(m, 30, 0, 0, 0); /* may route: always listens */
	(void)mesh_capable(m, 0, 30, 0, 0);
	(void)mesh_capable(m, -30, 0, 0, 0);
	upd_stores(m, true);
	mesh_start(m);
	ft = m->node[GW].dev.ft;
	ft->ft->by_need = true; /* they stay nodes */
	mesh_run(m, 60000, 5000);
	for (int k = L; k <= KIDS; k++) {
		zassert_equal(mesh_parent(m, k), GW);
		for (unsigned int i = 0; i < ONRP_MAC_CHILD_MAX; i++) {
			if (ft->ft->child[i].used && ft->ft->child[i].long_id == m->node[k].long_id) {
				c[k] = &ft->ft->child[i];
			}
		}
		zassert_true(c[k] != NULL && c[k]->lk.always_listen && c[k]->alloc.valid,
			     "node %d always listens and has a slot", k);
	}

	hold(m, &ctl);
	zassert_ok(onrp_sink_update_control(&m->node[GW].dev, &ctl));
	for (t = 0, have = 0; t < 240000U && have < KIDS; t += 10U) {
		upd_run(&w, 10);
		for (have = 0, told = L; told <= KIDS; told++) {
			have += m->node[told].upd[ONRP_OTA_EVT_COMPLETE] != 0;
		}
	}
	printf("update listen: %u of %u have the file after %u ms\n", have, KIDS, (unsigned int)t);
	zassert_equal(have, KIDS, "every node has the file");

	/* Each one's transfer slot is ended, and it is told. */
	for (t = 0, told = 0; t < 30000U && told < KIDS; t += 10U) {
		upd_run(&w, 10);
		for (int k = L, n = 0; k <= KIDS; k++) {
			n += c[k]->xfer == ONRP_MAC_XFER_NONE;
			told = (unsigned int)n;
		}
	}
	printf("update listen: %u told their transfer slot's end after %u ms, send buffers in use %u\n",
	       told, (unsigned int)t, used(m));
	zassert_equal(told, KIDS, "a node was never told its transfer slot's end");

	/* A message reaches each. */
	for (int k = L; k <= KIDS; k++) {
		got0[k] = m->node[k].dl_got;
		zassert_true(onrp_net_send(&m->node[GW].dev.net, ft, m->node[k].long_id,
					   ONRP_NODE_ENDPOINT_APP, msg, sizeof(msg)) > 0);
	}
	for (t = 0, got = 0; t < 10000U && got < KIDS; t += 10U) {
		upd_run(&w, 10);
		for (int k = L, n = 0; k <= KIDS; k++) {
			n += m->node[k].dl_got > got0[k];
			got = (unsigned int)n;
		}
	}
	zassert_equal(got, KIDS, "a message did not arrive");

	/* "Take into use" reaches each. */
	ctl.action = ONRP_OTA_ACTION_USE;
	zassert_ok(onrp_sink_update_control(&m->node[GW].dev, &ctl));
	for (t = 0, taken = 0; t < 60000U && taken < KIDS; t += 10U) {
		upd_run(&w, 10);
		for (int k = L, n = 0; k <= KIDS; k++) {
			n += m->node[k].upd[ONRP_OTA_EVT_TAKE] != 0;
			taken = (unsigned int)n;
		}
	}
	printf("update listen: %u take it into use, %u ms after the control, send buffers in use %u\n",
	       taken, (unsigned int)t, used(m));
	zassert_equal(taken, KIDS, "a node never heard it should take the file into use");
	upd_run(&w, 5000);
	zassert_true(used(m) <= 1U, "send buffers still in use: %u", used(m));
	mesh_check(m);
}

ZTEST_SUITE(mesh_update_listen, NULL, NULL, NULL, NULL, NULL);
