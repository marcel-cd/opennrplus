// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * What a router believes of its parent (rule S1) while it takes an update:
 * its uplinks in the transfer slot are answered by data blocks, which say
 * nothing of the cell. A gateway and two routers in a row, R1 in its
 * transfer.
 *  - Joining opens, the gateway's cell changes its channel: R1 knows it
 *    as fast as without a transfer; the transfer goes on.
 *  - Forged beacons change nothing and take nothing from the transfer.
 */

#include <stdio.h>

#include <zephyr/ztest.h>

#include <onrp/node_net.h>
#include <onrp/sink.h>

#include "forge.h"
#include "scenario.h"
#include "upd_file.h"

#define GW 0
#define R1 1
#define R2 2

static struct onrp_sim w;

/* R1's transfer runs. */
static struct mesh *transfer(uint64_t seed)
{
	static uint8_t file[UPD_STORE_CAP];
	struct onrp_ota_ctl ctl = {.process_id = 11, .action = ONRP_OTA_ACTION_DISTRIBUTE};
	const struct onrp_mac_pt_state *pt;
	struct mesh *m;
	uint32_t len;

	world_init(&w, seed, 0);
	m = mesh_init(&w);
	m->router_idle_s = 65535;
	m->vendor = upd_vendor_a;
	m->hw_model = 65;
	(void)mesh_gw(m, 0, 0, TEST_CHANNEL(0));
	(void)mesh_router(m, 30, 0, TEST_CHANNEL(0), TEST_CHANNEL(2));
	(void)mesh_router(m, 60, 0, TEST_CHANNEL(2), TEST_CHANNEL(4));
	upd_stores(m, false);
	forge_init(m, 31, 0);
	mesh_start(m);
	mesh_run(m, 60000, 5000);
	pt = m->node[R1].dev.pt->pt;
	zassert_equal(mesh_parent(m, R2), R1);

	len = upd_file_make(file, sizeof(file), upd_vendor_a, 65, 230000U, 5, &ctl.image_id);
	ctl.image_len = len - ONRP_OTA_FILE_HDR_UUID;
	memcpy(upd_store(GW)->mem, file, len);
	zassert_ok(onrp_node_update_hold(&m->node[GW].dev, len));
	for (int s = 0; s < 3000 && m->node[GW].upd[ONRP_OTA_EVT_COMPLETE] == 0; s++) {
		onrp_sim_run_for(&w, MS(10));
	}
	zassert_ok(onrp_sink_update_control(&m->node[GW].dev, &ctl));
	for (int s = 0; s < 6000 && pt->xfer.got < 20U; s++) {
		onrp_sim_run_for(&w, MS(10));
	}
	zassert_true(pt->xfer.got >= 20U, "the transfer runs");
	return m;
}

static bool joining(const struct mesh *m, int i)
{
	return onrp_mac_join_left_s(m->node[i].dev.ft) != 0U;
}

ZTEST(mesh_word_xfer, test_joining)
{
	uint32_t worst[2] = {0};

	for (uint64_t seed = 10; seed < 14; seed++) {
		struct mesh *m = transfer(seed);
		uint32_t at[2] = {0};

		onrp_sim_run_for(&w, MS(370 * (seed - 10)));
		zassert_ok(onrp_mac_join_open(m->node[GW].dev.ft, ONRP_MAC_JOIN_UNTIL_CLOSED));
		for (uint32_t t = 10; t <= 10000U && (at[0] == 0 || at[1] == 0); t += 10U) {
			onrp_sim_run_for(&w, MS(10));
			for (int i = 0; i < 2; i++) {
				at[i] = at[i] == 0 && joining(m, R1 + i) ? t : at[i];
			}
		}
		zassert_equal(m->node[R1].upd[ONRP_OTA_EVT_COMPLETE], 0, "during the transfer");
		zassert_equal(m->node[R1].dev.pt->stats.lost, 0);
		for (int i = 0; i < 2; i++) {
			zassert_true(at[i] != 0);
			worst[i] = MAX(worst[i], at[i]);
		}
	}
	printf("word: in a transfer: joining open at R1 after %u ms, at R2 %u ms at most\n", worst[0],
	       worst[1]);
	zassert_true(worst[0] <= 2600U && worst[1] <= 5200U, "about a beacon period a level");
}

ZTEST(mesh_word_xfer, test_channel_change)
{
	struct mesh *m = transfer(61);
	const struct onrp_mac *pt = m->node[R1].dev.pt;
	uint32_t told = 0;

	zassert_ok(onrp_mac_ft_channel_move(m->node[GW].dev.ft, TEST_CHANNEL(8)));
	for (uint32_t t = 10; t <= 40000U; t += 10U) {
		onrp_sim_run_for(&w, MS(10));
		told = told == 0 && pt->pt->mv_on ? t : told;
	}
	printf("word: in a transfer: the next channel known after %u ms, on %u (the gateway %u), "
	       "links lost %u\n", told, pt->pt->ft.carrier, m->node[GW].dev.ft->ft->carrier,
	       pt->stats.lost);
	zassert_true(told != 0 && told <= 2600U);
	zassert_equal(pt->pt->ft.carrier, TEST_CHANNEL(8));
	zassert_equal(pt->stats.lost, 0);
	zassert_equal(m->node[R1].upd[ONRP_OTA_EVT_COMPLETE], 1, "R1 has the file");
}

/* A forged beacon in place of each of the gateway's for 16 s: the blocks
 * R1 took meanwhile. */
static uint32_t forged(enum forge_what what, const char *name)
{
	struct mesh *m = transfer(70);
	const struct onrp_mac *pt = m->node[R1].dev.pt;
	uint32_t got = pt->pt->xfer.got, bad = 0, lost;

	for (int i = 0; i < 8; i++) {
		forge_beacon(m, R1, what);
		for (int t = 0; t < 10; t++) {
			onrp_sim_run_for(&w, MS(100));
			bad += joining(m, R1) || m->node[R1].dev.ft->ft->route_cost > 12U ||
			       pt->pt->ft.carrier != TEST_CHANNEL(0) || pt->pt->period != 200U;
		}
	}
	got = pt->pt->xfer.got - got;
	lost = pt->stats.lost + m->node[R2].dev.pt->stats.lost;
	printf("forged %s in a transfer: %u blocks, links lost %u, taken over %u of 80\n", name, got,
	       lost, bad);
	zassert_equal(lost, 0);
	zassert_equal(bad, 0, "%s", name);
	return got;
}

ZTEST(mesh_word_xfer, test_forged)
{
	uint32_t plain = forged(FORGE_NOTHING, "nothing");

	zassert_true(forged(FORGE_NO_ROUTE, "no route") + 20U >= plain);
	zassert_true(forged(FORGE_CHANNEL, "channel") + 20U >= plain);
	zassert_true(forged(FORGE_SHORT_ID, "short id") + 20U >= plain);
	zassert_true(forged(FORGE_JOIN_OPEN, "join open") + 20U >= plain);
	zassert_true(forged(FORGE_HARQ_DELAY, "harq delay") + 20U >= plain);
	zassert_true(forged(FORGE_PERIOD_LONG, "period 32 s") + 20U >= plain);
}

ZTEST_SUITE(mesh_word_xfer, NULL, NULL, NULL, NULL, NULL);
