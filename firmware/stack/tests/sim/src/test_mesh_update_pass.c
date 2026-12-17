// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * Several children at once (doc/stack/update.org): the file once through
 * the parent's window, then each child's gaps in turn.
 *
 *  - Six children at the gateway, one more that starts after the update:
 *    every one ends with the file, the gateway sent one pass.
 *  - The same with a file of 248 KB and the seventh started once the pass
 *    runs: it is added, keeps the rest of the pass, fetches the start.
 *  - Losses: fading of 10 dB, and while the gateway's window is open
 *    every 500 ms one of its transmissions lost at every receiver (nearly
 *    all of them window blocks), two children low-power: each child fills
 *    its gaps after the pass; every file whole.
 * A router's own pass: test_mesh_update_pass_router.c.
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
#define LEAVES   6
#define LATE     (LEAVES + 1)
#define MODEL    65
#define FILE_LEN 61000U

static struct onrp_sim w;
static uint8_t file[UPD_STORE_CAP];

static unsigned int done(const struct mesh *m, int upto)
{
	unsigned int k = 0;

	for (int i = 1; i <= upto; i++) {
		k += m->node[i].upd[ONRP_OTA_EVT_COMPLETE] != 0;
	}
	return k;
}

/* The gateway, LEAVES + 1 children of the file's model (the last one
 * late), the file held; fading in dB. */
static struct mesh *cell(uint32_t len, uint8_t fading, struct onrp_ota_ctl *ctl, uint32_t *total)
{
	struct mesh *m;

	world_init(&w, 221 + fading, fading);
	m = mesh_init(&w);
	m->vendor = upd_vendor_a;
	m->hw_model = MODEL;
	(void)mesh_gw(m, 0, 0, TEST_CHANNEL(0));
	for (int i = 0; i <= LEAVES; i++) {
		(void)mesh_leaf(m, 15 + 5 * i, (i % 2) ? 10 : -10, TEST_CHANNEL(0));
	}
	m->node[LATE].late = true;
	upd_stores(m, true);
	mesh_start(m);
	mesh_run(m, 60000, 5000);
	for (int i = 1; i <= LEAVES; i++) {
		zassert_equal(mesh_parent(m, i), GW, "leaf %d", i);
	}
	*total = upd_file_make(file, sizeof(file), upd_vendor_a, MODEL,
			       len - ONRP_OTA_FILE_HDR_UUID - ONRP_OTA_CLEAR_LEN, 12, &ctl->image_id);
	ctl->image_len = *total - ONRP_OTA_FILE_HDR_UUID;
	memcpy(upd_store(GW)->mem, file, *total);
	zassert_ok(onrp_node_update_hold(&m->node[GW].dev, *total));
	for (int s = 0; s < 3000 && m->node[GW].upd[ONRP_OTA_EVT_COMPLETE] == 0; s++) {
		upd_run(&w, 10);
	}
	return m;
}

/* Every child has the file, the gateway one pass, every Completed heard. */
static void check(struct mesh *m, uint32_t total, const char *what)
{
	struct onrp_ota_status gs;

	upd_run(&w, 10000); /* the last Completed messages up (each at its next uplink) */
	zassert_ok(onrp_node_update_status(&m->node[GW].dev, &gs));
	for (int i = 1; i <= LATE; i++) {
		struct onrp_mac_win_status ws;

		(void)onrp_mac_win_status(m->node[i].dev.pt, &ws);
		printf("update pass, %s: leaf %d %s, %u blocks from the window\n", what, i,
		       m->node[i].upd[ONRP_OTA_EVT_COMPLETE] ? "done" : "NOT done", ws.got);
		zassert_equal(m->node[i].upd[ONRP_OTA_EVT_COMPLETE], 1, "leaf %d has the file", i);
		zassert_mem_equal(upd_store(i)->mem, file, total, "leaf %d: the same file", i);
	}
	printf("update pass, %s: %u pass(es), %u blocks into the window, %u completed\n", what,
	       gs.stats.passes, gs.stats.pass_out, gs.stats.served);
	zassert_equal(gs.stats.passes, 1U, "one pass");
	zassert_equal(gs.stats.served, LATE, "every child completed");
	mesh_check(m);
}

static uint32_t run_until_done(struct mesh *m, uint32_t ms, bool late_in_pass, uint32_t drop_every)
{
	struct onrp_ota_status gs;
	uint32_t t;

	for (t = 0; t < ms && done(m, LATE) < LATE; t += 100U) {
		upd_run(&w, 100);
		zassert_ok(onrp_node_update_status(&m->node[GW].dev, &gs));
		if (!m->node[LATE].dev.running && (late_in_pass ? gs.stats.passes != 0U : t >= 10000U)) {
			mesh_start_node(m, LATE);
		}
		if (drop_every != 0U && t % drop_every == 0U && onrp_mac_win_is_open(m->node[GW].dev.ft)) {
			onrp_sim_payload_drop(&w, m->node[GW].ix, 1); /* lost at every receiver */
		}
	}
	return t;
}

ZTEST(mesh_update_pass, test_six_children_and_one_late)
{
	struct onrp_ota_ctl ctl = {.process_id = 4, .action = ONRP_OTA_ACTION_DISTRIBUTE};
	uint32_t total;
	struct mesh *m = cell(61000U, 0, &ctl, &total);

	zassert_ok(onrp_sink_update_control(&m->node[GW].dev, &ctl));
	printf("update pass, small file: all done after %u ms\n",
	       (unsigned int)run_until_done(m, 300000U, false, 0));
	check(m, total, "small file");
}

ZTEST(mesh_update_pass, test_one_starts_during_the_pass)
{
	struct onrp_ota_ctl ctl = {.process_id = 5, .action = ONRP_OTA_ACTION_DISTRIBUTE};
	struct onrp_mac_win_status ws;
	uint32_t total;
	struct mesh *m = cell(248046U, 0, &ctl, &total);

	zassert_ok(onrp_sink_update_control(&m->node[GW].dev, &ctl));
	printf("update pass, one during it: all done after %u ms\n",
	       (unsigned int)run_until_done(m, 300000U, true, 0));
	check(m, total, "one during it");
	(void)onrp_mac_win_status(m->node[LATE].dev.pt, &ws);
	zassert_true(ws.got > 0U, "the late child kept the rest of the pass");
}

ZTEST(mesh_update_pass, test_losses)
{
	struct onrp_ota_ctl ctl = {.process_id = 6, .action = ONRP_OTA_ACTION_DISTRIBUTE};
	uint32_t total;
	struct mesh *m = cell(248046U, 10, &ctl, &total);

	/* Two low-power children: they listen in every frame of the window. */
	zassert_ok(onrp_mac_power_constrained_set(m->node[1].dev.pt, true));
	zassert_ok(onrp_mac_power_constrained_set(m->node[2].dev.pt, true));
	mesh_run(m, 30000, 5000);
	zassert_ok(onrp_sink_update_control(&m->node[GW].dev, &ctl));
	printf("update pass, losses: all done after %u ms\n",
	       (unsigned int)run_until_done(m, 600000U, false, 500U));
	check(m, total, "losses");
}

ZTEST_SUITE(mesh_update_pass, NULL, NULL, NULL, NULL, NULL);
