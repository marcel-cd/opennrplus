// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The bench of 2026-12-09: messages down while the network distributes an
 * update and after. The gateway with T1 (the file's model, a low-power
 * leaf: every 250 frames, listened to every 4th), T2 (the file's model, a
 * router) and D3 (another model); D1 and D2 (another model) behind T2.
 * The control stays at "distribute" when all have the file, as when the
 * operator has not installed yet. The backend sends each node a message
 * every 90 s (its diagnostics command), each at its own time, all along.
 *
 * The update's transfer slot moves T1's slot. On the bench the gateway
 * then counted T1's listening occurrences one apart from T1 (from its
 * pick, T1 from the answer), every message to T1 went where T1 did not
 * listen, was sent again without end (free tries for the transfer slot),
 * and every later one to T1 waited behind it until the send buffers were
 * full: from then on the gateway refused every message down. Now each
 * message arrives and the buffers stay free.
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

static struct mesh *bench(void)
{
	struct mesh *m;

	world_init(&w, 212, 0);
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
	/* T1 low-power, as the bench's (every 250 frames, listened to every 4th). */
	zassert_ok(onrp_mac_power_constrained_set(m->node[T1].dev.pt, true));
	upd_stores(m, true);
	mesh_start(m);
	mesh_run(m, 60000, 5000);
	for (int i = T1; i <= D3; i++) {
		zassert_equal(mesh_parent(m, i), GW, "%s", name[i]);
	}
	zassert_equal(mesh_parent(m, D1), T2);
	zassert_equal(mesh_parent(m, D2), T2);
	return m;
}

static void hold(struct mesh *m, struct onrp_ota_ctl *ctl)
{
	uint32_t total = upd_file_make(file, sizeof(file), upd_vendor_a, MODEL_TH,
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

/* The gateway's send buffers in use. */
static unsigned int used(const struct mesh *m)
{
	unsigned int k = 0;

	for (unsigned int i = 0; i < ONRP_NET_TX_BUFS; i++) {
		k += m->node[GW].dev.net.tx[i].used ? 1U : 0U;
	}
	return k;
}

ZTEST(mesh_update_down, test_messages_down_during_an_update)
{
	static const uint8_t cmd[] = "diagnostics on";
	struct onrp_ota_ctl ctl = {.process_id = 3, .action = ONRP_OTA_ACTION_DISTRIBUTE};
	struct mesh *m = bench();
	uint32_t sent[MESH_MAX] = {0}, was[MESH_MAX] = {0};
	unsigned int most = 0, refused = 0;

	hold(m, &ctl);
	zassert_ok(onrp_sink_update_control(&m->node[GW].dev, &ctl));
	for (uint32_t t = 0; t < 20U * 60000U; t += 10U) {
		for (int i = T1; i < m->n; i++) {
			/* Node i's turn: 10 s after the control, then every 90 s,
			 * the nodes 15 s apart (the backend tells each one when it
			 * hears from it). The last one arrived before the next. */
			if (t < 10000U || (t - 10000U) % EVERY_MS != (uint32_t)(i - T1) * 15000U) {
				continue;
			}
			zassert_true(sent[i] == 0U || m->node[i].dl_got > was[i],
				     "%u s: %s did not get message %u", t / 1000U, name[i], sent[i]);
			was[i] = m->node[i].dl_got;
			if (onrp_net_send(&m->node[GW].dev.net, m->node[GW].dev.ft, m->node[i].long_id,
					  ONRP_NODE_ENDPOINT_APP, cmd, sizeof(cmd)) > 0) {
				sent[i]++;
			} else {
				refused++;
			}
		}
		/* After the update's first messages to every child (its start). */
		most = t >= 10000U ? MAX(most, used(m)) : most;
		if (t % 60000U == 0U) {
			printf("update down %4u s: send buffers in use %u (most %u), refused %u\n",
			       t / 1000U, used(m), most, refused);
		}
		upd_run(&w, 10);
	}
	for (int i = T1; i < m->n; i++) {
		upd_print(m, i, name[i]);
	}
	zassert_equal(refused, 0U, "messages refused");
	zassert_true(most < ONRP_NET_TX_BUFS - 1U, "send buffers in use: up to %u", most);
	zassert_equal(m->node[T1].upd[ONRP_OTA_EVT_COMPLETE], 1, "T1 has the file");
	zassert_equal(m->node[T2].upd[ONRP_OTA_EVT_COMPLETE], 1, "T2 has the file");
	mesh_check(m);
}

ZTEST_SUITE(mesh_update_down, NULL, NULL, NULL, NULL, NULL);
