// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * A parent with more children than it serves at once (TS 103
 * 874-4 5.3, 6.5; doc/stack/update.org). The gateway and three leaves of
 * the file's model — too few for a pass to carry more (OTA_PASS_WORTH;
 * more: test_mesh_update_pass.c): it serves one at a time with the transfer
 * slot, the others wait their turn in the order they asked — no "FT side
 * high load" (which would send them away for 150 to 450 s). Every leaf
 * ends with the file within a minute; each transfer at least 40 KB/s.
 */

#include <stdio.h>
#include <string.h>

#include <zephyr/ztest.h>

#include "mesh_net.h"
#include "scenario.h"
#include "upd_file.h"
#include <onrp/node_adv.h>
#include <onrp/sink.h>

#define GW      0
#define LEAVES  3
#define PAYLOAD (64U * 1024U)

static struct onrp_sim w;
static uint8_t file[UPD_STORE_CAP];

ZTEST(mesh_update_load, test_three_children)
{
	static const char *const name[] = {"GW", "L1", "L2", "L3"};
	struct onrp_ota_ctl ctl = {.process_id = 3, .action = ONRP_OTA_ACTION_DISTRIBUTE};
	struct onrp_ota_status gs;
	struct mesh *m;
	uint32_t total;
	uint64_t t0, last = 0;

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
	total = upd_file_make(file, sizeof(file), upd_vendor_a, 65, PAYLOAD, 7, &ctl.image_id);
	ctl.image_len = total - ONRP_OTA_FILE_HDR_UUID;
	memcpy(upd_store(GW)->mem, file, total);
	zassert_ok(onrp_node_update_hold(&m->node[GW].dev, total));
	t0 = onrp_sim_now(&w);
	zassert_ok(onrp_sink_update_control(&m->node[GW].dev, &ctl));

	for (uint32_t t = 0; t < 300000U; t += 100U) {
		int done = 0;

		for (int i = 1; i <= LEAVES; i++) {
			done += m->node[i].upd[ONRP_OTA_EVT_COMPLETE] != 0;
		}
		if (done == LEAVES) {
			break;
		}
		upd_run(&w, 100);
	}
	upd_run(&w, 10000); /* the last Completed message up (at its next uplink) */
	zassert_ok(onrp_node_update_status(&m->node[GW].dev, &gs));
	for (int i = 1; i <= LEAVES; i++) {
		const struct mesh_node *nd = &m->node[i];
		uint64_t ms = (nd->upd_done_at - nd->upd_start_at) / MS(1);

		upd_print(m, i, name[i]);
		zassert_equal(nd->upd[ONRP_OTA_EVT_COMPLETE], 1, "%s complete", name[i]);
		zassert_equal(nd->upd[ONRP_OTA_EVT_FAILED], 0, "%s: no high load", name[i]);
		zassert_mem_equal(upd_store(i)->mem, file, total, "%s: the same file", name[i]);
		zassert_true(ms != 0U && total * 1000ULL / ms >= 40000U, "%s: 40 KB/s", name[i]);
		last = nd->upd_done_at > last ? nd->upd_done_at : last;
	}
	printf("mesh update load: three leaves, %u octets each, all done %llu ms after the control; "
	       "the gateway served %u, %u waited their turn, high load %u\n",
	       (unsigned int)total, (unsigned long long)((last - t0) / MS(1)),
	       (unsigned int)gs.stats.served, (unsigned int)gs.stats.queued,
	       (unsigned int)gs.stats.high_load);
	zassert_equal(gs.stats.high_load, 0);
	zassert_true(gs.stats.queued >= 2U, "the others waited their turn");
	zassert_equal(gs.stats.served, LEAVES);
	zassert_equal(gs.stats.passes, 0U, "fewer than a pass takes: one at a time");
	zassert_true(last - t0 < MS(60000), "all within a minute");
	mesh_check(m);
	zassert_equal(onrp_sim_overflows(&w), 0);
}

ZTEST_SUITE(mesh_update_load, NULL, NULL, NULL, NULL, NULL);
