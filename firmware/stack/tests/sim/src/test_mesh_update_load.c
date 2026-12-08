// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * Plan 7.1c: a parent with more children than it serves (TS 103 874-4 5.3,
 * 6.5). The gateway and five leaves of the file's model: it serves three
 * at a time (ONRP_OTA_SERVE_MAX), tells the others "FT side high load
 * detected"; they wait at least 150 s and a random 0..300 s (Table 6.5-2)
 * and come back. In virtual time every leaf ends with the file. The
 * gateway has two blocks for transfer slots at the defaults: a third
 * child served waits for one (and moves on its own slot meanwhile).
 */

#include <stdio.h>
#include <string.h>

#include <zephyr/ztest.h>

#include "mesh_net.h"
#include "scenario.h"
#include "upd_file.h"

#define GW      0
#define LEAVES  5
#define PAYLOAD (16U * 1024U)

static struct onrp_sim w;
static uint8_t file[UPD_STORE_CAP];

ZTEST(mesh_update_load, test_five_children)
{
	static const char *const name[] = {"GW", "L1", "L2", "L3", "L4", "L5"};
	struct onrp_ota_ctl ctl = {.process = 3, .action = ONRP_OTA_ACTION_DISTRIBUTE};
	struct onrp_ota_status gs;
	struct mesh *m;
	uint32_t total;
	int loaded = 0;

	world_init(&w, 191, 0);
	m = mesh_init(&w);
	m->vendor = upd_vendor_a;
	m->hw_model = 65;
	(void)mesh_gw(m, 0, 0, TEST_CHANNEL(0));
	for (int i = 0; i < LEAVES; i++) {
		(void)mesh_leaf(m, 10 + 5 * i, (i % 2) * 10, TEST_CHANNEL(0));
	}
	upd_stores(m, false);
	mesh_start(m);
	mesh_run(m, 60000, 5000);
	for (int i = 1; i <= LEAVES; i++) {
		zassert_equal(mesh_parent(m, i), GW, "leaf %d", i);
	}
	total = upd_file_make(file, sizeof(file), upd_vendor_a, 65, PAYLOAD, 7, &ctl.image);
	ctl.length = total - ONRP_OTA_FILE_HDR_UUID;
	memcpy(upd_store(GW)->mem, file, total);
	zassert_ok(onrp_node_update_hold(&m->node[GW].dev, total));
	zassert_ok(onrp_node_update_control(&m->node[GW].dev, &ctl));

	/* Up to 15 virtual minutes: the ones told "high load" come back. */
	for (uint32_t t = 0; t < 900000U; t += 1000U) {
		int done = 0;

		for (int i = 1; i <= LEAVES; i++) {
			done += m->node[i].upd[ONRP_OTA_EVT_COMPLETE] != 0;
		}
		if (done == LEAVES) {
			break;
		}
		upd_run(&w, 1000);
	}
	zassert_ok(onrp_node_update_status(&m->node[GW].dev, &gs));
	printf("mesh update load: the gateway served %u, said high load %u times\n",
	       (unsigned int)gs.stats.served, (unsigned int)gs.stats.high_load);
	for (int i = 1; i <= LEAVES; i++) {
		const struct mesh_node *nd = &m->node[i];

		upd_print(m, i, name[i]);
		zassert_equal(nd->upd[ONRP_OTA_EVT_COMPLETE], 1, "%s complete", name[i]);
		zassert_mem_equal(upd_store(i)->mem, file, total, "%s: the same file", name[i]);
		if (nd->high_load_at != 0U) {
			loaded++;
			printf("mesh update load: %s told high load at %llu ms, complete %llu ms "
			       "later\n",
			       name[i], (unsigned long long)(nd->high_load_at / MS(1)),
			       (unsigned long long)((nd->upd_done_at - nd->high_load_at) / MS(1)));
			/* Table 6.5-2: not before 150 s. */
			zassert_true(nd->upd_done_at - nd->high_load_at >= MS(150000), "%s", name[i]);
		}
	}
	zassert_true(gs.stats.high_load >= 2U, "two of five told high load");
	zassert_true(loaded >= 2, "two of five waited");
	zassert_equal(gs.stats.served, LEAVES);
	mesh_check(m);
	zassert_equal(onrp_sim_overflows(&w), 0);
}

ZTEST_SUITE(mesh_update_load, NULL, NULL, NULL, NULL, NULL);
