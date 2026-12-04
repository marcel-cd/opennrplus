// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * Data on adjacent blocks (4.2f; doc/stack/mac.org "Frame map"): with an
 * allocation every frame (airtime.default.repetition 1: PTs without
 * Power Const get default) three PTs get the blocks 2, 3, 4 (0 meets beacon frames, 1 and 5 door frames).
 * All of them send in every occurrence: the FT answers a block's UL in
 * its DL and opens the next block's UL window after its guard of 2
 * subslots — the radio's 26 956-tick gap fits, no window is refused,
 * nothing is lost, every SDU arrives once. (The last-minute scan then
 * finds no quiet frame and costs an answer per child: open point.)
 */

#include <zephyr/ztest.h>

#include <onrp/mac.h>

#include "scenario.h"

#define FT_ID 0x00000101U
#define N_PT  3

static struct onrp_sim w;
static struct onrp_mac ft, pt[N_PT];
static struct ind_log ft_log, pt_log[N_PT];

ZTEST(mac_data_load, test_adjacent_blocks_every_frame)
{
	struct onrp_mac_cfg cfg = cfg_on_carrier();
	struct onrp_mac_child_info c;
	uint8_t blocks = 0;
	int sent = 0;

	zassert_ok(onrp_mac_cfg_key_set(&cfg, "airtime.default.repetition", 1));
	world_init(&w, 81, 0);
	mac_node_keyed(&w, node_at(&w, 0, 0), &ft, ONRP_MAC_ROLE_FT, FT_ID, &cfg, &ft_log);
	onrp_sim_run_for(&w, MS(10));
	for (int i = 0; i < N_PT; i++) {
		mac_node_keyed(&w, node_at(&w, 8, 3 * i), &pt[i], ONRP_MAC_ROLE_PT,
			       0x201U + (uint32_t)i, &cfg, &pt_log[i]);
	}
	for (int i = 0; i < N_PT; i++) {
		until_link(&w, &pt[i], 10000);
	}
	for (int i = 0; i < N_PT; i++) {
		zassert_ok(onrp_mac_child_get(&ft, (unsigned int)i, &c));
		zassert_equal(c.alloc.repeat, 1);
		blocks |= (uint8_t)(1U << c.alloc.block);
	}
	zassert_equal(blocks, 0x1C, "blocks 2, 3, 4 (0x%02x)", blocks);

	/* Each keeps its queue full for 2 s: one TB per frame and PT. */
	for (int k = 0; k < 200; k++) {
		for (int i = 0; i < N_PT; i++) {
			uint8_t sdu[2] = {(uint8_t)i, (uint8_t)k};

			sent += onrp_mac_data_send(&pt[i], 0, sdu, sizeof(sdu)) > 0;
		}
		onrp_sim_run_for(&w, MS(10));
	}
	onrp_sim_run_for(&w, MS(200));
	zassert_equal(onrp_sim_overflows(&w), 0);
	zassert_equal(ft_log.data_rx, sent, "sent %d, got %d", sent, ft_log.data_rx);
	zassert_equal(onrp_mac_stats(&ft)->data.win_err, 0, "FT windows refused");
	zassert_equal(onrp_mac_stats(&ft)->data.late, 0);
	zassert_equal(onrp_mac_stats(&ft)->data.dup, 0);
	uint32_t miss = 0;

	for (int i = 0; i < N_PT; i++) {
		zassert_equal(pt_log[i].data_ok, pt_log[i].data_tx, "PT %d lost one", i);
		zassert_equal(onrp_mac_stats(&pt[i])->data.win_err, 0);
		miss += onrp_mac_stats(&pt[i])->data.miss;
	}
	/* Every frame taken: the last-minute scan (5.1.3, every <= 80
	 * frames) finds no quiet frame and costs each child one answer
	 * there (doc/stack/mac.org, open points); HARQ sends again. */
	zassert_true(miss <= 3U * N_PT, "%u answers missing", miss);
	TC_PRINT("adjacent blocks every frame: %d SDUs in 2 s, all delivered once, FT answers %u, "
		 "answers missed (last-minute scan frames) %u\n", sent,
		 onrp_mac_stats(&ft)->data.resp, miss);
}

ZTEST_SUITE(mac_data_load, NULL, NULL, NULL, NULL, NULL);
