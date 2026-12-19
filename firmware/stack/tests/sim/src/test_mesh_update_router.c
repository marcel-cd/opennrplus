// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The bench's update of 2026-12-09 to the DKs: the gateway with T1 (a
 * low-power leaf of another model), T2 (a router of another model: it
 * keeps the file to pass it on) and D3 (the file's model); D1 and D2 (the
 * file's model) behind T2. Every node but T1 sends a report every 2 s,
 * about as often as a node sends its update reports while it receives.
 *
 * On the bench D1 lost T2 ("3 responses missing") while T2 passed the
 * file on. Here, over 20 seeds: nobody loses its parent, no report is
 * refused, every node has the file within a minute.
 */

#include <stdio.h>
#include <string.h>

#include <zephyr/sys/byteorder.h>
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
#define REPORT_MS 2000U /* half of a leaf's uplinks (every 100 frames) */

static struct onrp_sim w;
static uint8_t file[UPD_STORE_CAP];
static const char *const name[] = {"GW", "T1", "T2", "D3", "D1", "D2"};

static struct mesh *bench(uint64_t seed)
{
	struct mesh *m;

	world_init(&w, seed, 0);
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
	for (int i = T1; i <= D3; i++) {
		zassert_equal(mesh_parent(m, i), GW, "%s", name[i]);
	}
	zassert_equal(mesh_parent(m, D1), T2);
	zassert_equal(mesh_parent(m, D2), T2);
	return m;
}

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

static bool all_done(const struct mesh *m)
{
	for (int i = T2; i < m->n; i++) {
		if (m->node[i].upd[ONRP_OTA_EVT_COMPLETE] == 0) {
			return false;
		}
	}
	return true;
}

/* One run; the longest of all runs, in ms. */
static uint32_t one(uint64_t seed)
{
	struct onrp_ota_ctl ctl = {.process_id = 11, .action = ONRP_OTA_ACTION_DISTRIBUTE};
	struct mesh *m = bench(seed);
	uint32_t lost0[MESH_MAX], refused[MESH_MAX] = {0};
	uint32_t t;

	hold(m, &ctl);
	for (int i = T1; i < m->n; i++) {
		lost0[i] = m->node[i].dev.pt->stats.lost;
	}
	zassert_ok(onrp_sink_update_control(&m->node[GW].dev, &ctl));
	for (t = 0; t < 600000U && !all_done(m); t += 10U) {
		for (int i = T2; i < m->n && t % REPORT_MS == 0U; i++) {
			uint8_t p[8] = {0};

			if (m->node[i].assoc) {
				sys_put_le32(m->node[i].long_id, p);
				refused[i] += onrp_node_send(&m->node[i].dev, ONRP_NODE_BACKEND,
							     ONRP_NODE_ENDPOINT_APP, ONRP_NODE_QOS_0, p,
							     sizeof(p)) <= 0
						      ? 1U
						      : 0U;
			}
		}
		upd_run(&w, 10);
	}
	zassert_true(all_done(m), "seed %u: every node has the file", (unsigned int)seed);
	for (int i = T1; i < m->n; i++) {
		zassert_equal(m->node[i].dev.pt->stats.lost, lost0[i], "seed %u: %s lost its parent",
			      (unsigned int)seed, name[i]);
		zassert_equal(refused[i], 0U, "seed %u: %s: %u reports refused", (unsigned int)seed,
			      name[i], refused[i]);
	}
	mesh_check(m);
	return t;
}

/* Before: in 4 of these 20 the gateway moved T2 off the transfer region
 * while T2's uplink in its slot was on its way, took that uplink for one
 * in the new slot and served only the new one: T2 lost it, its cell
 * stopped, D1 and D2 lost T2 (all had the file after 154 s, not 40). */
ZTEST(mesh_update_router, test_children_stay)
{
	uint32_t most = 0;

	for (uint64_t seed = 213; seed < 233; seed++) {
		most = MAX(most, one(seed));
	}
	printf("update router: 20 runs, every node had the file after %u s at most\n",
	       most / 1000U);
	zassert_true(most < 60000U, "every run done within a minute: %u ms", most);
}

/* The bench after a radio restart (2026-12-09): T2 that may route kept
 * that it routed for D1 (onrp_mac_routed_for()) and joins while the update
 * distributes: it asks to route again and asks for the file. Its parent
 * made it a router in the middle of its transfer; its cell's start (a
 * scan of the channels) ended the transfer and its link, twice (here: 20
 * s of scan, the transfer slot unheard). Now its parent makes it a router
 * only after its transfer, it asks again then. Then, a router, it lost
 * its parent at 50 %: 3 of its parent's beacons missed, while its
 * parent's answers came every frame. */
ZTEST(mesh_update_router, test_router_after_its_transfer)
{
	enum { G, R, L };
	struct onrp_ota_ctl ctl = {.process_id = 12, .action = ONRP_OTA_ACTION_DISTRIBUTE};
	struct mesh *m;
	uint32_t lost0 = UINT32_MAX, scanning = 0;
	bool deaf = false, routed_deaf = false;

	world_init(&w, 241, 0);
	m = mesh_init(&w);
	m->routers_per_parent = 2;
	m->vendor = upd_vendor_a;
	m->hw_model = MODEL_TH;
	(void)mesh_gw(m, 0, 0, TEST_CHANNEL(0));
	(void)mesh_capable(m, 40, 0, 0, 0);
	m->hw_model = MODEL_DK;
	(void)mesh_leaf(m, 80, 0, 0);
	onrp_sim_link_loss_set(&w, m->node[G].ix, m->node[L].ix, ONRP_SIM_LOSS_BLOCKED);
	m->node[R].late = m->node[L].late = true;
	upd_stores(m, true);
	zassert_ok(onrp_node_routed_for_set(&m->node[R].dev, m->node[L].long_id));
	mesh_start(m);
	mesh_run(m, 10000, 5000);
	hold(m, &ctl);
	zassert_ok(onrp_sink_update_control(&m->node[G].dev, &ctl));
	zassert_ok(onrp_mac_power_constrained_set(m->node[R].dev.pt, true)); /* as the bench's */
	mesh_start_node(m, R);
	for (uint32_t t = 0; t < 600000U && m->node[L].upd[ONRP_OTA_EVT_COMPLETE] == 0; t += 10U) {
		if (lost0 == UINT32_MAX && m->node[R].assoc) {
			lost0 = m->node[R].dev.pt->stats.lost;
		}
		if (t == 20000U) {
			mesh_start_node(m, L); /* it finds R's cell once R routes */
		}
		/* The bench's radio skips a fifth of its beacons, more while it
		 * transfers: here R, a router (it follows them, CB_M 0), hears
		 * none of them from when it routes until it has the file (on
		 * the bench its transfer took twice as long) — its parent's
		 * answers keep it. */
		if ((m->node[R].dev.ft->running &&
		     m->node[R].upd[ONRP_OTA_EVT_COMPLETE] == 0) != deaf) {
			deaf = !deaf;
			onrp_sim_beacon_block(&w, m->node[G].ix, m->node[R].ix, deaf);
			routed_deaf |= deaf;
		}
		/* Its cell's channel scan while its transfer slot is on: the
		 * slot unheard (on the bench: its parent lost). */
		scanning += m->node[R].dev.pt->pt->xfer.on &&
			    m->node[R].dev.ft->state == ONRP_MAC_STATE_SCAN &&
			    m->node[R].dev.ft->ft->scan_ix < m->node[R].dev.ft->ft->n_chan;
		upd_run(&w, 10);
	}
	upd_print(m, R, "R");
	upd_print(m, L, "L");
	zassert_equal(m->node[R].upd[ONRP_OTA_EVT_COMPLETE], 1, "R has the file");
	zassert_equal(scanning, 0U, "R scanned for its cell %u ms in its transfer", scanning * 10U);
	zassert_true(routed_deaf, "R routed before it had the file");
	zassert_equal(m->node[R].dev.pt->stats.lost, lost0, "R lost its parent");
	zassert_true(m->node[R].dev.ft->running, "R routes after its transfer");
	zassert_equal(mesh_parent(m, L), R, "L under R");
	zassert_equal(m->node[L].upd[ONRP_OTA_EVT_COMPLETE], 1, "L has the file from R");
}

ZTEST_SUITE(mesh_update_router, NULL, NULL, NULL, NULL, NULL);
