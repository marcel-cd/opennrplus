// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * Several children at once, two hops (doc/stack/update.org): the gateway
 * with four leaves and a router of the file's model, the router with
 * four leaves of its own (all the room its cell has here). The gateway
 * sends one pass to its five children, the router among them; the router,
 * once it has the file, serves its four one at a time — a pass would carry
 * less there (OTA_PASS_WORTH). Every node ends with the file; nothing goes
 * further than one hop.
 */

#include <stdio.h>
#include <string.h>

#include <zephyr/ztest.h>

#include "mesh_net.h"
#include "scenario.h"
#include "upd_file.h"
#include <onrp/node_adv.h>
#include <onrp/sink.h>

#define GW       0
#define R        5  /* after the gateway's four leaves */
#define NODES    9  /* the leaves and the router */
#define MODEL    65
#define FILE_LEN 248046U

static struct onrp_sim w;
static uint8_t file[UPD_STORE_CAP];

ZTEST(mesh_update_pass_router, test_a_router_passes_it_on)
{
	struct onrp_ota_ctl ctl = {.process_id = 8, .action = ONRP_OTA_ACTION_DISTRIBUTE};
	struct onrp_ota_status gs, rs;
	struct mesh *m;
	uint32_t total, t;
	unsigned int done = 0;

	world_init(&w, 231, 0);
	m = mesh_init(&w);
	m->vendor = upd_vendor_a;
	m->hw_model = MODEL;
	(void)mesh_gw(m, 0, 0, TEST_CHANNEL(0));
	for (int i = 0; i < 4; i++) {
		(void)mesh_leaf(m, -20, -15 + 10 * i, TEST_CHANNEL(0));
	}
	(void)mesh_router(m, 30, 0, TEST_CHANNEL(0), TEST_CHANNEL(1));
	for (int i = 0; i < 4; i++) {
		(void)mesh_leaf(m, 60, -15 + 10 * i, TEST_CHANNEL(1));
	}
	upd_stores(m, true);
	mesh_start(m);
	mesh_run(m, 90000, 5000);
	for (int i = 1; i < R; i++) {
		zassert_equal(mesh_parent(m, i), GW, "leaf %d", i);
	}
	for (int i = R + 1; i <= NODES; i++) {
		zassert_equal(mesh_parent(m, i), R, "leaf %d behind the router", i);
	}
	zassert_equal(mesh_parent(m, R), GW);
	total = upd_file_make(file, sizeof(file), upd_vendor_a, MODEL,
			      FILE_LEN - ONRP_OTA_FILE_HDR_UUID - ONRP_OTA_CLEAR_LEN, 13, &ctl.image_id);
	ctl.image_len = total - ONRP_OTA_FILE_HDR_UUID;
	memcpy(upd_store(GW)->mem, file, total);
	zassert_ok(onrp_node_update_hold(&m->node[GW].dev, total));
	for (int s = 0; s < 3000 && m->node[GW].upd[ONRP_OTA_EVT_COMPLETE] == 0; s++) {
		upd_run(&w, 10);
	}
	zassert_ok(onrp_sink_update_control(&m->node[GW].dev, &ctl));
	for (t = 0; t < 600000U && done < NODES; t += 1000U) {
		upd_run(&w, 1000);
		done = 0;
		for (int i = 1; i <= NODES; i++) {
			done += m->node[i].upd[ONRP_OTA_EVT_COMPLETE] != 0;
		}
	}
	upd_run(&w, 10000); /* the last Completed messages up */
	zassert_ok(onrp_node_update_status(&m->node[GW].dev, &gs));
	zassert_ok(onrp_node_update_status(&m->node[R].dev, &rs));
	printf("update pass, two hops: all done after %u ms; the gateway %u pass(es), %u blocks, "
	       "%u completed; the router %u pass(es), %u blocks, %u completed\n",
	       (unsigned int)t, gs.stats.passes, gs.stats.pass_out, gs.stats.served,
	       rs.stats.passes, rs.stats.pass_out, rs.stats.served);
	for (int i = 1; i <= NODES; i++) {
		zassert_equal(m->node[i].upd[ONRP_OTA_EVT_COMPLETE], 1, "node %d has the file", i);
		zassert_mem_equal(upd_store(i)->mem, file, total, "node %d: the same file", i);
	}
	zassert_equal(gs.stats.passes, 1U, "the gateway: one pass");
	zassert_equal(gs.stats.served, 5U, "its five children completed");
	zassert_equal(rs.stats.passes, 0U, "the router: one at a time (four children)");
	zassert_equal(rs.stats.served, 4U, "its four children completed");
	mesh_check(m);
}

ZTEST_SUITE(mesh_update_pass_router, NULL, NULL, NULL, NULL, NULL);
