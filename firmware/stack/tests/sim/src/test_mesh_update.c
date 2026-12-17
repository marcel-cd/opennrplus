// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The update over the mesh (rule O1; TS 103 874-4 controlled by
 * CDD, TS 103 636-5 Annex C). The gateway; a router R of another model
 * under it with two leaves of the file's model; a leaf L0 of the file's
 * model at the gateway; a leaf LX of another vendor and model there too.
 * The gateway holds the file (its host's, read later as over the host
 * link) and sets the control element: action 1. CDD reaches every node;
 * every node of the file's model and the router end with the file, its
 * image ID checked, identical; the router serves its leaves only once it
 * is complete; LX aborts after the first block. Nothing is taken into use
 * with action 1; action 2: only L0, L1, L2. Every run: no overlap, nothing
 * late, no octet of a store written twice.
 */

#include <stdio.h>
#include <string.h>

#include <zephyr/ztest.h>

#include <onrp/cvg/ep.h>
#include <onrp/node_adv.h>
#include <onrp/sink.h>

#include "mesh_net.h"
#include "scenario.h"
#include "upd_file.h"

#define GW 0
#define R  1
#define L1 2
#define L2 3
#define L0 4
#define LX 5

#define MODEL_A 65
#define MODEL_B 64
#define PAYLOAD (60U * 1024U)

static struct onrp_sim w;
static uint8_t file[UPD_STORE_CAP];

static bool done(const struct mesh_node *nd)
{
	return nd->upd[ONRP_OTA_EVT_COMPLETE] != 0 || nd->upd[ONRP_OTA_EVT_SKIPPED] != 0;
}

/* Run until every member has item ep of number seq (≤ 60 s): ms. */
static uint32_t until_cdd(struct mesh *m, uint8_t seq)
{
	uint8_t buf[ONRP_OTA_CTL_MAX], s;

	for (uint32_t t = 0; t < 60000U; t += 10U) {
		int have = 0;

		for (int i = 1; i < m->n; i++) {
			have += onrp_node_config_data_get(&m->node[i].dev, ONRP_CVG_EP_OTA, buf, sizeof(buf),
						  &s) > 0 &&
				s == seq;
		}
		if (have == m->n - 1) {
			return t;
		}
		upd_run(&w, 10);
	}
	zassert_unreachable("CDD did not reach every node");
	return 0;
}

void upd_print(const struct mesh *m, int i, const char *name)
{
	const struct mesh_node *nd = &m->node[i];
	struct onrp_ota_status st;
	struct onrp_mac_xfer_status xs = {0};
	struct onrp_mac *pt = onrp_node_pt((struct onrp_node *)&nd->dev);
	uint64_t ms = (nd->upd_done_at - nd->upd_start_at) / MS(1);

	zassert_ok(onrp_node_update_status((struct onrp_node *)&nd->dev, &st));
	if (pt != NULL) {
		(void)onrp_mac_xfer_status(pt, &xs);
	}
	if (nd->upd_done_at == 0U || ms == 0U) {
		printf("mesh update: %s %u of %u octets, %u blocks in, %u out, events "
		       "%u/%u/%u/%u/%u/%u\n",
		       name, (unsigned int)st.offset, (unsigned int)st.total,
		       (unsigned int)st.stats.blocks_in, (unsigned int)st.stats.blocks_out, nd->upd[0],
		       nd->upd[1], nd->upd[2], nd->upd[3], nd->upd[4], nd->upd[5]);
		return;
	}
	printf("mesh update: %s %u octets in %llu ms (%llu octets/s, %llu blocks/s), %u blocks in, "
	       "%u out; transfer slot %u of %u answered\n",
	       name, (unsigned int)st.total, (unsigned long long)ms,
	       (unsigned long long)(st.total * 1000ULL / ms),
	       (unsigned long long)(st.stats.blocks_in * 1000ULL / ms),
	       (unsigned int)st.stats.blocks_in, (unsigned int)st.stats.blocks_out,
	       (unsigned int)xs.answered, (unsigned int)xs.sent);
}

ZTEST(mesh_update, test_two_hops)
{
	static const char *const name[] = {"GW", "R ", "L1", "L2", "L0", "LX"};
	struct mesh *m;
	struct onrp_ota_ctl ctl = {.process_id = 7, .action = ONRP_OTA_ACTION_DISTRIBUTE};
	uint32_t total, ms;
	uint64_t t0;

	world_init(&w, 181, 0);
	m = mesh_init(&w);
	m->vendor = upd_vendor_a;
	(void)mesh_gw(m, 0, 0, TEST_CHANNEL(0));
	m->hw_model = MODEL_B; /* a router of another model: it keeps and passes the file */
	(void)mesh_router(m, 20, 0, TEST_CHANNEL(0), TEST_CHANNEL(1));
	m->hw_model = MODEL_A;
	(void)mesh_leaf(m, 40, 0, TEST_CHANNEL(1));
	(void)mesh_leaf(m, 40, 10, TEST_CHANNEL(1));
	(void)mesh_leaf(m, 0, 20, TEST_CHANNEL(0));
	m->vendor = upd_vendor_b;
	m->hw_model = MODEL_B;
	(void)mesh_leaf(m, -20, 0, TEST_CHANNEL(0));
	upd_stores(m, true);
	mesh_start(m);
	mesh_run(m, 60000, 5000);
	zassert_equal(mesh_parent(m, R), GW);
	zassert_equal(mesh_parent(m, L1), R);
	zassert_equal(mesh_parent(m, L2), R);
	zassert_equal(mesh_parent(m, L0), GW);
	zassert_equal(mesh_parent(m, LX), GW);

	/* The gateway's host has the file; its radio checks it. */
	total = upd_file_make(file, sizeof(file), upd_vendor_a, MODEL_A, PAYLOAD, 42, &ctl.image_id);
	ctl.image_len = total - ONRP_OTA_FILE_HDR_UUID;
	memcpy(upd_store(GW)->mem, file, total);
	zassert_ok(onrp_node_update_hold(&m->node[GW].dev, total));
	for (int s = 0; s < 1000 && m->node[GW].upd[ONRP_OTA_EVT_COMPLETE] == 0; s++) {
		upd_run(&w, 10); /* a read of the host's per 10 ms */
	}
	zassert_equal(m->node[GW].upd[ONRP_OTA_EVT_COMPLETE], 1, "the gateway's file checks");

	/* Action 1: CDD to every node, then the file hop by hop. */
	t0 = onrp_sim_now(&w);
	zassert_ok(onrp_sink_update_control(&m->node[GW].dev, &ctl));
	ms = until_cdd(m, 1);
	printf("mesh update: the control element reached every node in %u ms\n", ms);
	for (uint32_t t = 0; t < 900000U; t += 1000U) {
		bool all = true;

		for (int i = R; i < m->n; i++) {
			all &= done(&m->node[i]);
		}
		if (all) {
			break;
		}
		upd_run(&w, 1000);
	}
	printf("mesh update: %u octets (%u of payload), all done %llu ms after the control\n",
	       (unsigned int)total, (unsigned int)PAYLOAD,
	       (unsigned long long)((onrp_sim_now(&w) - t0) / MS(1)));
	for (int i = R; i < m->n; i++) {
		upd_print(m, i, name[i]);
	}
	for (int i = R; i <= L0; i++) {
		zassert_equal(m->node[i].upd[ONRP_OTA_EVT_COMPLETE], 1, "%s complete", name[i]);
		zassert_mem_equal(upd_store(i)->mem, file, total, "%s: the same file", name[i]);
		zassert_equal(upd_store(i)->overwrites, 0, "%s: an octet written twice", name[i]);
	}
	zassert_equal(m->node[LX].upd[ONRP_OTA_EVT_SKIPPED], 1, "LX: not its file");
	zassert_equal(m->node[LX].upd[ONRP_OTA_EVT_COMPLETE], 0);
	zassert_true(m->node[L1].upd_start_at >= m->node[R].upd_done_at, "R served once complete");
	zassert_true(m->node[L2].upd_start_at >= m->node[R].upd_done_at, "R served once complete");
	for (int i = GW; i < m->n; i++) {
		zassert_equal(m->node[i].upd[ONRP_OTA_EVT_TAKE], 0, "%s: action 1", name[i]);
	}

	/* Action 2: taken into use where the file is the device's. */
	ctl.action = ONRP_OTA_ACTION_USE;
	zassert_ok(onrp_sink_update_control(&m->node[GW].dev, &ctl));
	ms = until_cdd(m, 2);
	upd_run(&w, 1000);
	printf("mesh update: action 2 reached every node in %u ms\n", ms);
	for (int i = GW; i < m->n; i++) {
		bool mine = i == L0 || i == L1 || i == L2;

		zassert_equal(m->node[i].upd[ONRP_OTA_EVT_TAKE], mine ? 1 : 0, "%s: take", name[i]);
	}
	mesh_check(m);
	zassert_equal(onrp_sim_overflows(&w), 0);
}

ZTEST_SUITE(mesh_update, NULL, NULL, NULL, NULL, NULL);
