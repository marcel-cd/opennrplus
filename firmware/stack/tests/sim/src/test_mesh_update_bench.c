// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The bench's update (2026-12-08) in the simulator. The gateway
 * with four children: D1 and D3 of the file's model, T1 a leaf of another
 * model (it stays out after the first block), T2 a router of another model
 * (it keeps the file to pass it on) with D2 of the file's model behind it.
 * A file of 248 046 octets, action 2; the gateway's store is its host's
 * (each read 1.5 ms and 10 µs an octet later, as over the host link).
 *
 *  - D1 takes the file into use and restarts before its Block Transfer
 *    Completed went; 30 s later it is back with the file.
 *  - T2 pauses when its writes cross 4 KB (the bench stopped it at
 *    4 374): its event thread held up 300 ms, as by a sector erase there,
 *    its radio's queue full after 2 events — received packets dropped,
 *    every operation's end kept (the port's contract; the nrf91 backend
 *    dropped them too, and the committed update stalled here: T2 at 4 108
 *    for good, D2 behind it with nothing, D3 told "high load").
 *  - Nobody is told "high load": D3 and the others wait their turn.
 * Every node ends with the file; D1, D2 and D3 take it into use.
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
#define D3 2
#define T1 3
#define T2 4
#define D2 5

#define MODEL_DK 65
#define MODEL_TH 64
#define FILE_LEN 248046U

static struct onrp_sim w;
static uint8_t file[UPD_STORE_CAP];
static const char *const name[] = {"GW", "D1", "D3", "T1", "T2", "D2"};

static bool done(const struct mesh_node *nd)
{
	return nd->upd[ONRP_OTA_EVT_COMPLETE] != 0 || nd->upd[ONRP_OTA_EVT_SKIPPED] != 0;
}

static struct mesh *bench(void)
{
	struct mesh *m;

	world_init(&w, 211, 0);
	m = mesh_init(&w);
	m->vendor = upd_vendor_a;
	m->hw_model = MODEL_DK;
	(void)mesh_gw(m, 0, 0, TEST_CHANNEL(0));
	(void)mesh_leaf(m, 20, 0, TEST_CHANNEL(0));
	(void)mesh_leaf(m, 0, 20, TEST_CHANNEL(0));
	m->hw_model = MODEL_TH;
	(void)mesh_leaf(m, -20, 0, TEST_CHANNEL(0));
	(void)mesh_router(m, 20, 20, TEST_CHANNEL(0), TEST_CHANNEL(1));
	m->hw_model = MODEL_DK;
	(void)mesh_leaf(m, 40, 20, TEST_CHANNEL(1));
	upd_stores(m, true);
	mesh_start(m);
	mesh_run(m, 60000, 5000);
	for (int i = D1; i <= T2; i++) {
		zassert_equal(mesh_parent(m, i), GW, "%s", name[i]);
	}
	zassert_equal(mesh_parent(m, D2), T2);
	return m;
}

/* The file at the gateway, checked by reading it back from its host. */
static uint32_t hold(struct mesh *m, struct onrp_ota_ctl *ctl)
{
	uint32_t total = upd_file_make(file, sizeof(file), upd_vendor_a, MODEL_DK,
				       FILE_LEN - ONRP_OTA_FILE_HDR_UUID - ONRP_OTA_CLEAR_LEN, 5,
				       &ctl->image_id);

	zassert_equal(total, FILE_LEN);
	ctl->image_len = total - ONRP_OTA_FILE_HDR_UUID;
	memcpy(upd_store(GW)->mem, file, total);
	zassert_ok(onrp_node_update_hold(&m->node[GW].dev, total));
	for (int s = 0; s < 3000 && m->node[GW].upd[ONRP_OTA_EVT_COMPLETE] == 0; s++) {
		upd_run(&w, 10);
	}
	zassert_equal(m->node[GW].upd[ONRP_OTA_EVT_COMPLETE], 1, "the gateway's file checks");
	return total;
}

static void report(struct mesh *m, uint32_t t)
{
	struct onrp_ota_status st;

	for (int i = D1; i < m->n; i++) {
		zassert_ok(onrp_node_update_status(&m->node[i].dev, &st));
		printf("bench update %3u s: %s state %u offset %6u%s%s\n", t / 1000U, name[i], st.state,
		       (unsigned int)st.offset, st.waiting ? " (waiting)" : "",
		       st.started ? " (its turn)" : "");
	}
}

ZTEST(mesh_update_bench, test_bench)
{
	struct onrp_ota_ctl ctl = {.process_id = 9, .action = ONRP_OTA_ACTION_USE};
	struct onrp_ota_status gs, st;
	struct mesh *m = bench();
	uint32_t total = hold(m, &ctl);
	uint64_t t0 = onrp_sim_now(&w), off_at = 0;
	bool restarted = false, paused = false;
	uint32_t t, dropped, dropped_done;

	zassert_ok(onrp_sink_update_control(&m->node[GW].dev, &ctl));
	for (t = 0; t < 900000U; t += 10U) {
		bool all = restarted;

		for (int i = D1; i < m->n; i++) {
			all &= done(&m->node[i]);
		}
		if (all) {
			break;
		}
		/* D1 restarts with the new image before its Completed went (its
		 * take: decrypt, unpack, MCUboot's swap); back after 30 s with the
		 * file its record names. */
		if (m->node[D1].upd[ONRP_OTA_EVT_TAKE] != 0 && off_at == 0U) {
			mesh_stop_node(m, D1);
			off_at = onrp_sim_now(&w);
		}
		if (off_at != 0U && !restarted && onrp_sim_now(&w) - off_at >= MS(30000)) {
			zassert_ok(onrp_node_update_store(&m->node[D1].dev,
							  onrp_sim_store_ops(upd_store(D1))));
			mesh_start_node(m, D1);
			zassert_ok(onrp_node_update_hold(&m->node[D1].dev, total));
			restarted = true;
		}
		/* T2's writes cross 4 KB: a sector erase holds its thread. */
		zassert_ok(onrp_node_update_status(&m->node[T2].dev, &st));
		if (!paused && st.offset > 4096U) {
			onrp_sim_node_stall(&w, m->node[T2].ix, 300, 2, true);
			paused = true;
		}
		if (t % 30000U == 0U) {
			report(m, t);
		}
		upd_run(&w, 10);
	}
	dropped = onrp_sim_stall_dropped(&w, &dropped_done);
	zassert_ok(onrp_node_update_status(&m->node[GW].dev, &gs));
	printf("bench update: all done %u ms after the control; the gateway served %u, %u waited "
	       "their turn, high load %u; T2's stall dropped %u events (%u operation ends)\n",
	       (unsigned int)((onrp_sim_now(&w) - t0) / MS(1)), (unsigned int)gs.stats.served,
	       (unsigned int)gs.stats.queued, (unsigned int)gs.stats.high_load,
	       (unsigned int)dropped, (unsigned int)dropped_done);
	for (int i = D1; i < m->n; i++) {
		upd_print(m, i, name[i]);
	}
	zassert_true(paused, "T2 paused");
	zassert_true(restarted, "D1 restarted");
	for (int i = D1; i < m->n; i++) {
		zassert_true(done(&m->node[i]), "%s done", name[i]);
		zassert_equal(m->node[i].upd[ONRP_OTA_EVT_FAILED], 0, "%s: no failure (high load)",
			      name[i]);
	}
	for (int i = D3; i < m->n; i++) {
		bool mine = i == D3 || i == D2;

		if (i != T1) {
			zassert_mem_equal(upd_store(i)->mem, file, total, "%s: the same file", name[i]);
		}
		zassert_equal(m->node[i].upd[ONRP_OTA_EVT_TAKE], mine ? 1 : 0, "%s: take", name[i]);
	}
	zassert_equal(m->node[T1].upd[ONRP_OTA_EVT_SKIPPED], 1, "T1: not its file");
	zassert_equal(gs.stats.high_load, 0, "nobody told high load");
	zassert_true(t < 300000U, "the bench done in 5 minutes");
	/* T2's held-up thread: what it planned before ran late or was refused
	 * after; the rest as always (T3). */
	m->node[T2].dev.pt->stats.late = m->node[T2].dev.pt->stats.data.win_err = 0;
	m->node[T2].dev.ft->stats.late = m->node[T2].dev.ft->stats.data.win_err = 0;
	mesh_check(m);
}

ZTEST_SUITE(mesh_update_bench, NULL, NULL, NULL, NULL, NULL);
