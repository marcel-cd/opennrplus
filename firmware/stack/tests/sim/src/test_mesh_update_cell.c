// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * A full cell (doc/stack/update.org). The gateway and 32 leaves
 * of the file's model (ONRP_MAC_CHILD_MAX), a file of 248 046 octets, the
 * gateway's store its host's (1.5 ms and 10 µs an octet a read). The first
 * child to ask gets the transfer slot; the others wait their turn and get
 * the file once through the gateway's window (the pass, "Several children
 * at once"), then each its gaps in turn. Nobody is told "high load". Every
 * leaf ends with the file; the cell took 192 s one child at a time.
 */

#include <stdio.h>
#include <string.h>

#include <zephyr/ztest.h>

#include "mesh_net.h"
#include "scenario.h"
#include "upd_file.h"
#include <onrp/node_adv.h>
#include <onrp/sink.h>

#define LEAVES   32
#define MODEL    65
#define FILE_LEN 248046U

static struct onrp_sim w;
static uint8_t file[UPD_STORE_CAP];

ZTEST(mesh_update_cell, test_32_children)
{
	struct onrp_ota_ctl ctl = {.process_id = 6, .action = ONRP_OTA_ACTION_DISTRIBUTE};
	struct onrp_ota_status gs;
	struct mesh *m;
	uint32_t total, done = 0, slowest = UINT32_MAX;
	uint64_t t0, last = 0;

	world_init(&w, 231, 0);
	m = mesh_init(&w);
	m->vendor = upd_vendor_a;
	m->hw_model = MODEL;
	(void)mesh_gw(m, 0, 0, TEST_CHANNEL(0));
	for (int i = 0; i < LEAVES; i++) {
		(void)mesh_leaf(m, 10 + 4 * (i % 8), -20 + 8 * (i / 8), TEST_CHANNEL(0));
	}
	upd_stores(m, true);
	mesh_start(m);
	mesh_run(m, 120000, 5000);
	for (int i = 1; i <= LEAVES; i++) {
		zassert_equal(mesh_parent(m, i), 0, "leaf %d", i);
	}
	total = upd_file_make(file, sizeof(file), upd_vendor_a, MODEL,
			      FILE_LEN - ONRP_OTA_FILE_HDR_UUID - ONRP_OTA_CLEAR_LEN, 11, &ctl.image_id);
	ctl.image_len = total - ONRP_OTA_FILE_HDR_UUID;
	memcpy(upd_store(0)->mem, file, total);
	zassert_ok(onrp_node_update_hold(&m->node[0].dev, total));
	for (int s = 0; s < 3000 && m->node[0].upd[ONRP_OTA_EVT_COMPLETE] == 0; s++) {
		upd_run(&w, 10);
	}
	t0 = onrp_sim_now(&w);
	zassert_ok(onrp_sink_update_control(&m->node[0].dev, &ctl));
	for (uint32_t t = 0; t < 900000U && done < LEAVES; t += 1000U) {
		upd_run(&w, 1000);
		done = 0;
		for (int i = 1; i <= LEAVES; i++) {
			done += m->node[i].upd[ONRP_OTA_EVT_COMPLETE] != 0;
		}
		if (t % 60000U == 0U) {
			zassert_ok(onrp_node_update_status(&m->node[0].dev, &gs));
			printf("mesh update cell: %3u s, %u of %u leaves done, 0x%08x served (%u octets "
			       "sent), %u waiting\n",
			       t / 1000U, (unsigned int)done, LEAVES, (unsigned int)gs.child,
			       (unsigned int)gs.child_offset, gs.queue_count);
		}
	}
	upd_run(&w, 10000); /* the last Completed messages up (each at its next uplink) */
	zassert_ok(onrp_node_update_status(&m->node[0].dev, &gs));
	for (int i = 1; i <= LEAVES; i++) {
		const struct mesh_node *nd = &m->node[i];
		uint64_t ms = (nd->upd_done_at - nd->upd_start_at) / MS(1);
		uint32_t rate = ms != 0U ? (uint32_t)(total * 1000ULL / ms) : 0U;

		zassert_equal(nd->upd[ONRP_OTA_EVT_COMPLETE], 1, "leaf %d complete", i);
		zassert_equal(nd->upd[ONRP_OTA_EVT_FAILED], 0, "leaf %d: no high load", i);
		zassert_mem_equal(upd_store(i)->mem, file, total, "leaf %d: the same file", i);
		slowest = rate < slowest ? rate : slowest;
		last = nd->upd_done_at > last ? nd->upd_done_at : last;
	}
	printf("mesh update cell: %u leaves, %u octets each, all done %llu ms after the control "
	       "(%llu octets/s for the cell); the slowest transfer %u octets/s; the gateway served "
	       "%u, %u waited their turn, high load %u, %u reads of its host\n",
	       LEAVES, (unsigned int)total, (unsigned long long)((last - t0) / MS(1)),
	       (unsigned long long)((uint64_t)total * LEAVES * MS(1000) / (last - t0)),
	       (unsigned int)slowest, (unsigned int)gs.stats.served, (unsigned int)gs.stats.queued,
	       (unsigned int)gs.stats.high_load, (unsigned int)gs.stats.reads);
	printf("mesh update cell: %u pass(es), %u blocks into the window\n",
	       (unsigned int)gs.stats.passes, (unsigned int)gs.stats.pass_out);
	zassert_equal(gs.stats.high_load, 0);
	zassert_equal(gs.stats.served, LEAVES);
	zassert_equal(gs.stats.passes, 1U, "one pass for the children waiting");
	zassert_true(last - t0 < MS(120000), "the cell in 2 minutes");
	mesh_check(m);
	zassert_equal(onrp_sim_overflows(&w), 0);
}

ZTEST_SUITE(mesh_update_cell, NULL, NULL, NULL, NULL, NULL);
