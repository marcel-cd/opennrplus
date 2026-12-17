// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * An update's whole life on the bench of 2026-12-09, one after the other:
 * the gateway with T1 (the file's model, a low-power leaf: every 250
 * frames, listened to every 4th), T2 (the file's model, a router) and D3
 * (another model); D1 and D2 (another model) behind T2. The backend sends
 * each node a message every 90 s all along (its diagnostics command).
 *
 *  1. Process 3, file A, distribute: T1 and T2 get it.
 *  2. Stopped (action 0) for a minute.
 *  3. Process 4, file B, distribute: T1 and T2 get it — on the bench the
 *     gateway's answer with the new control element never reached T1.
 *     Stopped and started again as a new process with the same file:
 *     both say again that they have it, and nothing is transferred. (On
 *     the bench of 2026-12-14 they stayed silent and the backend waited.)
 *  4. Install: T1 and T2 take it into use, restart 30 s later with it.
 *  5. Process 5, file B again: they run it — neither takes it again.
 *
 * In every step each message reaches its node (one sent while its path
 * was down excepted: lost after its lifetime), none is refused, and the
 * gateway's send buffers come back. Before, T1 dropped the gateway's first
 * messages after it joined again: the gateway's sequence numbers for it
 * started where they had started before (now they count on).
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
#define T1 1
#define T2 2
#define D3 3
#define D1 4
#define D2 5

#define MODEL_DK 65
#define MODEL_TH 64
#define FILE_LEN 248046U
#define EVERY_MS 90000U

static struct onrp_sim w;
static uint8_t file[UPD_STORE_CAP];
static const char *const name[] = {"GW", "T1", "T2", "D3", "D1", "D2"};
static uint32_t t_ms, sent[MESH_MAX], was[MESH_MAX];
static bool cut[MESH_MAX]; /* its last one went while its path was down */
static unsigned int most;

static struct mesh *bench(void)
{
	struct mesh *m;

	world_init(&w, 213, 0);
	m = mesh_init(&w);
	m->vendor = upd_vendor_a;
	m->hw_model = MODEL_TH;
	(void)mesh_gw(m, 0, 0, TEST_CHANNEL(0));
	(void)mesh_leaf(m, 20, 0, TEST_CHANNEL(0));
	(void)mesh_router(m, 20, 20, TEST_CHANNEL(0), TEST_CHANNEL(1));
	m->hw_model = MODEL_DK;
	(void)mesh_leaf(m, 0, 20, TEST_CHANNEL(0));
	(void)mesh_leaf(m, 40, 20, TEST_CHANNEL(1));
	(void)mesh_leaf(m, 20, 40, TEST_CHANNEL(1));
	zassert_ok(onrp_mac_power_constrained_set(m->node[T1].dev.pt, true));
	upd_stores(m, true);
	mesh_start(m);
	mesh_run(m, 60000, 5000);
	zassert_equal(mesh_parent(m, D1), T2);
	zassert_equal(mesh_parent(m, D2), T2);
	t_ms = 0;
	most = 0;
	memset(sent, 0, sizeof(sent));
	memset(was, 0, sizeof(was));
	memset(cut, 0, sizeof(cut));
	return m;
}

/* The gateway holds a file (seed: its bytes), checked by reading it back. */
static void hold(struct mesh *m, uint32_t seed, struct onrp_ota_ctl *ctl)
{
	uint32_t n0 = m->node[GW].upd[ONRP_OTA_EVT_COMPLETE];
	uint32_t total = upd_file_make(file, sizeof(file), upd_vendor_a, MODEL_TH,
				       FILE_LEN - ONRP_OTA_FILE_HDR_UUID - ONRP_OTA_CLEAR_LEN, seed,
				       &ctl->image_id);

	ctl->image_len = total - ONRP_OTA_FILE_HDR_UUID;
	memcpy(upd_store(GW)->mem, file, total);
	zassert_ok(onrp_node_update_hold(&m->node[GW].dev, total));
	for (int s = 0; s < 3000 && m->node[GW].upd[ONRP_OTA_EVT_COMPLETE] == n0; s++) {
		upd_run(&w, 10);
	}
	zassert_equal(m->node[GW].upd[ONRP_OTA_EVT_COMPLETE], n0 + 1U, "the gateway's file");
}

static unsigned int used(const struct mesh *m)
{
	unsigned int k = 0;

	for (unsigned int i = 0; i < ONRP_NET_TX_BUFS; i++) {
		k += m->node[GW].dev.net.tx[i].used ? 1U : 0U;
	}
	return k;
}

/* Its way from the gateway runs: it and every router up to the gateway. */
static bool path_up(const struct mesh *m, int i)
{
	for (int k = 0; i != GW && k < MESH_MAX; k++) {
		int p = mesh_parent(m, i);

		if (p < 0 || !m->node[i].dev.running) {
			return false;
		}
		i = p;
	}
	return i == GW;
}

/* ms of the bench: the backend's message to each node every 90 s (the
 * nodes 15 s apart), each arrived before the next — but one that went
 * while its path was down (a router restarting: lost after its lifetime,
 * 60 s); until done() or ms. */
static void run(struct mesh *m, uint32_t ms, bool (*done)(const struct mesh *m),
		const char *step)
{
	static const uint8_t cmd[] = "diagnostics on";

	for (uint32_t t = 0; t < ms && !(done != NULL && done(m)); t += 10U, t_ms += 10U) {
		for (int i = T1; i < m->n; i++) {
			if (t_ms < 10000U || (t_ms - 10000U) % EVERY_MS != (uint32_t)(i - T1) * 15000U ||
			    !m->node[i].dev.running) {
				continue;
			}
			zassert_true(sent[i] == 0U || cut[i] || m->node[i].dl_got > was[i],
				     "%s, %u s: %s did not get message %u", step, t_ms / 1000U,
				     name[i], sent[i]);
			was[i] = m->node[i].dl_got;
			cut[i] = !path_up(m, i);
			zassert_true(onrp_net_send(&m->node[GW].dev.net, m->node[GW].dev.ft,
						   m->node[i].long_id, ONRP_NODE_ENDPOINT_APP, cmd,
						   sizeof(cmd)) > 0,
				     "%s, %u s: the gateway refused a message to %s", step,
				     t_ms / 1000U, name[i]);
			sent[i]++;
		}
		most = MAX(most, used(m));
		upd_run(&w, 10);
	}
	printf("update life: %s by %u s, send buffers in use %u (most %u)\n", step, t_ms / 1000U,
	       used(m), most);
}

static uint32_t want;

static bool both(const struct mesh *m)
{
	return m->node[T1].upd[ONRP_OTA_EVT_COMPLETE] >= want &&
	       m->node[T2].upd[ONRP_OTA_EVT_COMPLETE] >= want;
}

static bool taken(const struct mesh *m)
{
	return m->node[T1].upd[ONRP_OTA_EVT_TAKE] >= 1U && m->node[T2].upd[ONRP_OTA_EVT_TAKE] >= 1U;
}

ZTEST(mesh_update_life, test_one_update_after_the_other)
{
	struct onrp_ota_ctl ctl = {.process_id = 3, .action = ONRP_OTA_ACTION_DISTRIBUTE};
	struct mesh *m = bench();

	/* 1. File A to the nodes of its model. */
	hold(m, 5, &ctl);
	zassert_ok(onrp_sink_update_control(&m->node[GW].dev, &ctl));
	want = 1;
	run(m, 300000, both, "1 file A");
	zassert_true(both(m), "T1 and T2 have file A");

	/* 2. Stopped. */
	ctl.action = ONRP_OTA_ACTION_NONE;
	zassert_ok(onrp_sink_update_control(&m->node[GW].dev, &ctl));
	run(m, 60000, NULL, "2 stopped");

	/* 3. File B, a new process. */
	ctl = (struct onrp_ota_ctl){.process_id = 4, .action = ONRP_OTA_ACTION_DISTRIBUTE};
	hold(m, 9, &ctl);
	zassert_ok(onrp_sink_update_control(&m->node[GW].dev, &ctl));
	want = 2;
	run(m, 300000, both, "3 file B");
	zassert_true(both(m), "T1 and T2 have file B");

	/* ... stopped, then the same file under a new process: they say again
	 * that they have it. */
	ctl.action = ONRP_OTA_ACTION_NONE;
	zassert_ok(onrp_sink_update_control(&m->node[GW].dev, &ctl));
	run(m, 30000, NULL, "3 stopped");
	ctl.process_id = 44;
	ctl.action = ONRP_OTA_ACTION_DISTRIBUTE;
	zassert_ok(onrp_sink_update_control(&m->node[GW].dev, &ctl));
	want = 3;
	/* 90 s with the stop: the backend's messages keep their turn. */
	run(m, 60000, NULL, "3 file B, a new process");
	zassert_true(both(m), "T1 and T2 say again that they have file B");

	/* 4. Installed: both take it, restart 30 s later with it. */
	ctl.action = ONRP_OTA_ACTION_USE;
	zassert_ok(onrp_sink_update_control(&m->node[GW].dev, &ctl));
	run(m, 120000, taken, "4 install");
	zassert_true(taken(m), "T1 and T2 take file B");
	mesh_stop_node(m, T1);
	mesh_stop_node(m, T2);
	run(m, 30000, NULL, "4 restarting");
	for (int i = T1; i <= T2; i++) {
		struct onrp_ota *o = &m->node[i].dev.ota;

		/* Back with file B's version (upd_file_make(): 0.2.0+7). */
		o->cfg.has_runs = true;
		o->cfg.runs = (struct onrp_ota_version){.major = 0, .minor = 2, .build = 7};
		mesh_start_node(m, i);
		/* At its start a node holds the file its store has again. */
		zassert_ok(onrp_node_update_hold(&m->node[i].dev, FILE_LEN));
	}
	run(m, 120000, NULL, "4 back");

	/* 5. File B again: they run it. */
	ctl = (struct onrp_ota_ctl){.process_id = 5, .action = ONRP_OTA_ACTION_USE};
	hold(m, 9, &ctl);
	zassert_ok(onrp_sink_update_control(&m->node[GW].dev, &ctl));
	run(m, 180000, NULL, "5 file B again");
	zassert_equal(m->node[T1].upd[ONRP_OTA_EVT_TAKE], 1, "T1 does not take it again");
	zassert_equal(m->node[T2].upd[ONRP_OTA_EVT_TAKE], 1, "T2 does not take it again");
	/* Never a message refused (run()); the buffers come back. */
	zassert_true(used(m) <= 2U, "send buffers still in use: %u", used(m));
	mesh_check(m);
}

ZTEST_SUITE(mesh_update_life, NULL, NULL, NULL, NULL, NULL);
