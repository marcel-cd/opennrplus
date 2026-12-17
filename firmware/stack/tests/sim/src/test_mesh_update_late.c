// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * A node that joins after an update is done gets it (TS 103 874-4 5.2: the
 * control element stays in the configuration data). The gateway; D1 of the
 * file's model at the gateway; R, a router of another model; L, of the
 * file's model, behind R, off during the whole update. The update runs to
 * its end: D1 and R have the file, D1 takes it into use. Then L starts: it
 * associates with R, R offers it the file it kept to pass on, L fetches it
 * and takes it into use — no new update, nothing from the gateway's side.
 *
 * A node that could not take part while its parent offered the file (no
 * store yet: it ignored the offers, and three went) gets it later: the
 * parent goes on offering every 5 minutes to a child not done.
 */

#include <stdio.h>
#include <string.h>

#include <zephyr/ztest.h>

#include "mesh_net.h"
#include "scenario.h"
#include "upd_file.h"
#include <onrp/node_adv.h>
#include <onrp/sink.h>

#define GW 0
#define D1 1
#define R  2
#define L  3

#define MODEL_DK 65
#define MODEL_TH 64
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

/* Up to ms, until node i heard event e (ms: how long it took). */
static uint32_t until(struct mesh *m, int i, int e, uint32_t ms)
{
	uint32_t t;

	for (t = 0; t < ms && m->node[i].upd[e] == 0; t += 10U) {
		upd_run(&w, 10);
	}
	return t;
}

ZTEST(mesh_update_late, test_a_node_that_joins_after_the_update)
{
	struct onrp_ota_ctl ctl = {.process_id = 7, .action = ONRP_OTA_ACTION_DISTRIBUTE};
	struct mesh *m;
	uint32_t t;

	world_init(&w, 216, 0);
	m = mesh_init(&w);
	m->vendor = upd_vendor_a;
	m->hw_model = MODEL_DK;
	(void)mesh_gw(m, 0, 0, TEST_CHANNEL(0));
	(void)mesh_leaf(m, 20, 0, TEST_CHANNEL(0));
	m->hw_model = MODEL_TH;
	(void)mesh_router(m, 0, 20, TEST_CHANNEL(0), TEST_CHANNEL(1));
	m->hw_model = MODEL_DK;
	(void)mesh_leaf(m, 0, 40, TEST_CHANNEL(1));
	m->node[L].late = true; /* off during the update */
	upd_stores(m, true);
	mesh_start(m);
	mesh_run(m, 60000, 5000);
	zassert_equal(mesh_parent(m, D1), GW);
	zassert_equal(mesh_parent(m, R), GW);

	/* The update, to its end. */
	hold(m, &ctl);
	zassert_ok(onrp_sink_update_control(&m->node[GW].dev, &ctl));
	zassert_true(until(m, D1, ONRP_OTA_EVT_COMPLETE, 120000) < 120000U, "D1 has the file");
	zassert_true(until(m, R, ONRP_OTA_EVT_COMPLETE, 120000) < 120000U,
		     "R keeps the file to pass it on");
	ctl.action = ONRP_OTA_ACTION_USE;
	zassert_ok(onrp_sink_update_control(&m->node[GW].dev, &ctl));
	zassert_true(until(m, D1, ONRP_OTA_EVT_TAKE, 60000) < 60000U, "D1 takes it into use");
	zassert_equal(m->node[R].upd[ONRP_OTA_EVT_TAKE], 0, "R, of another model, does not");
	upd_run(&w, 30000);

	/* L joins: behind R, it gets the file and takes it into use. */
	mesh_start_node(m, L);
	t = until(m, L, ONRP_OTA_EVT_TAKE, 240000);
	printf("update late: L behind %d took the file into use %u ms after its start\n",
	       mesh_parent(m, L), (unsigned int)t);
	zassert_equal(mesh_parent(m, L), R, "L is behind the router");
	zassert_equal(m->node[L].upd[ONRP_OTA_EVT_COMPLETE], 1, "L has the file");
	zassert_equal(m->node[L].upd[ONRP_OTA_EVT_TAKE], 1, "L takes it into use");
	mesh_check(m);
}

ZTEST(mesh_update_late, test_offered_again_later)
{
	struct onrp_ota_ctl ctl = {.process_id = 9, .action = ONRP_OTA_ACTION_DISTRIBUTE};
	struct mesh *m;
	uint32_t t;

	world_init(&w, 217, 0);
	m = mesh_init(&w);
	m->vendor = upd_vendor_a;
	m->hw_model = MODEL_DK;
	(void)mesh_gw(m, 0, 0, TEST_CHANNEL(0));
	(void)mesh_leaf(m, 20, 0, TEST_CHANNEL(0));
	upd_stores(m, true);
	zassert_ok(onrp_node_update_store(&m->node[D1].dev, NULL)); /* none yet */
	mesh_start(m);
	mesh_run(m, 60000, 5000);
	zassert_equal(mesh_parent(m, D1), GW);
	hold(m, &ctl);
	zassert_ok(onrp_sink_update_control(&m->node[GW].dev, &ctl));
	upd_run(&w, 240000); /* the three offers a minute apart went by */
	zassert_equal(m->node[D1].upd[ONRP_OTA_EVT_COMPLETE], 0, "D1 could not take part");
	zassert_ok(onrp_node_update_store(&m->node[D1].dev, onrp_sim_store_ops(upd_store(D1))));
	t = until(m, D1, ONRP_OTA_EVT_COMPLETE, 400000);
	printf("update late: D1 had the file %u ms after it got its store\n", (unsigned int)t);
	zassert_equal(m->node[D1].upd[ONRP_OTA_EVT_COMPLETE], 1, "D1 has the file");
	mesh_check(m);
}

ZTEST_SUITE(mesh_update_late, NULL, NULL, NULL, NULL, NULL);
