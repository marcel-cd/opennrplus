// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The update's rate (rule O1; doc/stack/mac.org "The update's
 * airtime"). A file of 248 046 octets (the bench's), MCS3, parts of 4
 * subslots: one child at the gateway, then two hops (the gateway, a
 * router, a leaf). The gateway's store is its host's: each read done 4 ms
 * later, as over the host link (1 Mbaud, a read of 1 KB). Every file
 * identical, no octet written twice, no operation refused or late.
 * Target: at least 50 KB/s for one child.
 */

#include <stdio.h>
#include <string.h>

#include <zephyr/ztest.h>

#include "mesh_net.h"
#include "scenario.h"
#include "upd_file.h"
#include <onrp/node_adv.h>
#include <onrp/sink.h>

#define MODEL    65
#define FILE_LEN 248046U

static struct onrp_sim w;
static uint8_t file[UPD_STORE_CAP];

/* The file at the gateway, checked; the control element (action 1). */
static uint32_t start(struct mesh *m, struct onrp_ota_ctl *ctl)
{
	uint32_t total = upd_file_make(file, sizeof(file), upd_vendor_a, MODEL,
				       FILE_LEN - ONRP_OTA_FILE_HDR_UUID - ONRP_OTA_CLEAR_LEN, 3,
				       &ctl->image_id);

	ctl->image_len = total - ONRP_OTA_FILE_HDR_UUID;
	memcpy(upd_store(0)->mem, file, total);
	/* One call: the control, and the file it names read and checked. */
	zassert_ok(onrp_sink_update_control(&m->node[0].dev, ctl));
	for (int s = 0; s < 3000 && m->node[0].upd[ONRP_OTA_EVT_COMPLETE] == 0; s++) {
		upd_run(&w, 10);
	}
	zassert_equal(m->node[0].upd[ONRP_OTA_EVT_COMPLETE], 1, "the gateway's file checks");
	return total;
}

static void until_done(struct mesh *m, uint32_t max_ms)
{
	for (uint32_t t = 0; t < max_ms; t += 100U) {
		bool all = true;

		for (int i = 1; i < m->n; i++) {
			all &= m->node[i].upd[ONRP_OTA_EVT_COMPLETE] != 0;
		}
		if (all) {
			return;
		}
		upd_run(&w, 100);
	}
}

/* The FT's transfer TBs and every MAC's refused windows. */
static void print_ft(struct mesh *m, int i)
{
	struct onrp_mac_xfer_status xs;
	const struct onrp_mac *pt = m->node[i].dev.pt, *ft = m->node[i].dev.ft;

	zassert_ok(onrp_mac_xfer_status(ft, &xs));
	printf("update rate: node %d FT: region UL %u (%u), DL %u (%u); TBs %u, acked %u, again %u, "
	       "lost %u, %llu octets; windows refused FT %u PT %u\n",
	       i, xs.ul, xs.len, xs.dl, xs.dlen, (unsigned int)xs.tbs, (unsigned int)xs.acked,
	       (unsigned int)xs.retx, (unsigned int)xs.lost, (unsigned long long)xs.octets,
	       (unsigned int)ft->stats.data.win_err,
	       pt != NULL ? (unsigned int)pt->stats.data.win_err : 0U);
}

static void check_files(struct mesh *m, uint32_t total)
{
	for (int i = 1; i < m->n; i++) {
		zassert_equal(m->node[i].upd[ONRP_OTA_EVT_COMPLETE], 1, "node %d complete", i);
		zassert_mem_equal(upd_store(i)->mem, file, total, "node %d: the same file", i);
		zassert_equal(upd_store(i)->overwrites, 0, "node %d: an octet written twice", i);
	}
	mesh_check(m);
	zassert_equal(onrp_sim_overflows(&w), 0);
}

ZTEST(mesh_update_rate, test_one_child)
{
	struct onrp_ota_ctl ctl = {.process_id = 4, .action = ONRP_OTA_ACTION_DISTRIBUTE};
	struct mesh *m;
	uint32_t total, rate;
	uint64_t ms, t0;

	world_init(&w, 221, 0);
	m = mesh_init(&w);
	m->vendor = upd_vendor_a;
	m->hw_model = MODEL;
	(void)mesh_gw(m, 0, 0, TEST_CHANNEL(0));
	(void)mesh_leaf(m, 20, 0, TEST_CHANNEL(0));
	upd_stores(m, true);
	mesh_start(m);
	mesh_run(m, 30000, 5000);
	zassert_equal(mesh_parent(m, 1), 0);
	total = start(m, &ctl);
	t0 = onrp_sim_now(&w);
	until_done(m, 300000);
	upd_print(m, 1, "L ");
	ms = (m->node[1].upd_done_at - m->node[1].upd_start_at) / MS(1);
	rate = ms != 0U ? (uint32_t)(total * 1000ULL / ms) : 0U;
	printf("update rate: one child, one hop: %u octets in %llu ms, %u octets/s; %llu ms after "
	       "the control (its offer, its Start Transfer on its own slot)\n",
	       total, (unsigned long long)ms, rate,
	       (unsigned long long)((m->node[1].upd_done_at - t0) / MS(1)));
	print_ft(m, 0);
	check_files(m, total);
	zassert_true(rate >= 50000U, "at least 50 KB/s (%u)", rate);
}

ZTEST(mesh_update_rate, test_two_hops)
{
	struct onrp_ota_ctl ctl = {.process_id = 5, .action = ONRP_OTA_ACTION_DISTRIBUTE};
	struct mesh *m;
	uint32_t total;
	uint64_t t0;

	world_init(&w, 223, 0);
	m = mesh_init(&w);
	m->vendor = upd_vendor_a;
	m->hw_model = MODEL;
	(void)mesh_gw(m, 0, 0, TEST_CHANNEL(0));
	(void)mesh_router(m, 20, 0, TEST_CHANNEL(0), TEST_CHANNEL(1));
	(void)mesh_leaf(m, 40, 0, TEST_CHANNEL(1));
	upd_stores(m, true);
	mesh_start(m);
	mesh_run(m, 60000, 5000);
	zassert_equal(mesh_parent(m, 1), 0);
	zassert_equal(mesh_parent(m, 2), 1);
	t0 = onrp_sim_now(&w);
	total = start(m, &ctl);
	until_done(m, 600000);
	upd_print(m, 1, "R ");
	upd_print(m, 2, "L ");
	printf("update rate: two hops: the leaf done %llu ms after the control\n",
	       (unsigned long long)((m->node[2].upd_done_at - t0) / MS(1)));
	print_ft(m, 0);
	print_ft(m, 1);
	check_files(m, total);
}

ZTEST_SUITE(mesh_update_rate, NULL, NULL, NULL, NULL, NULL);
