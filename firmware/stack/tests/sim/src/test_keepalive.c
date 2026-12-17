// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * Keep-alive and loss (TS 103 636-4 5.8.7, 5.4.3; doc/stack/mac.org,
 * keepalive.ul_period_s / forget_after, loss.max_missed): an idle PT
 * sends a Keep alive IE every UL_PERIOD and skips the other
 * occurrences; the FT forgets a child silent for forget_after UL
 * periods; a PT whose FT disappears misses loss.max_missed answers in a
 * row, searches, and associates again when the FT is back.
 */

#include <zephyr/ztest.h>

#include <onrp/mac.h>

#include "scenario.h"

#define FT_ID 0x00000101U
#define PT_ID 0x00000201U

static struct onrp_sim w;
static struct onrp_mac ft, pt;
static struct ind_log ft_log, pt_log;

static void world(uint64_t seed, const struct onrp_mac_cfg *cfg)
{
	world_init(&w, seed, 0);
	world_log(&w);
	mac_node_keyed(&w, node_at(&w, 0, 0), &ft, ONRP_MAC_ROLE_FT, FT_ID, cfg, &ft_log);
	onrp_sim_run_for(&w, MS(10));
	mac_attach(&w, node_at(&w, 10, 0), &pt, ONRP_MAC_ROLE_PT, PT_ID, cfg, &pt_log);
	zassert_ok(onrp_mac_keys_set(&pt, test_cipher_key, test_integrity_key));
	zassert_ok(onrp_mac_power_constrained_set(&pt, true)); /* battery: 2.5 s */
	zassert_ok(onrp_mac_start(&pt));
	until_link(&w, &pt, 8000);
}

ZTEST(mac_keepalive, test_every_ul_period_when_idle)
{
	struct onrp_mac_cfg cfg = cfg_on_carrier();
	uint64_t at[12];
	int n = 0;

	world(61, &cfg);

	uint32_t ka = onrp_mac_stats(&pt)->data.keepalive;
	uint32_t tbs = onrp_mac_stats(&pt)->data.tbs;

	/* 100 ms steps over 65 s: when each keep-alive went. */
	for (int i = 0; i < 650; i++) {
		onrp_sim_run_for(&w, MS(100));
		if (onrp_mac_stats(&pt)->data.keepalive != ka + (uint32_t)n && n < 12) {
			at[n++] = onrp_sim_now(&w);
		}
	}
	zassert_true(n >= 6 && n <= 7, "%d keep-alives in 65 s", n);
	for (int i = 1; i < n; i++) {
		uint64_t d = at[i] - at[i - 1];

		/* UL_PERIOD 10 s = 4 occurrences of 2.5 s. */
		zassert_within(d, MS(10000), MS(100), "interval %u ms",
			       (unsigned int)(d / ONRP_PHY_TICKS_PER_MS));
	}
	/* 5.4.3: nothing else to send, every other occurrence skipped. */
	zassert_equal(onrp_mac_stats(&pt)->data.tbs - tbs, (uint32_t)n);
	zassert_equal(onrp_mac_stats(&ft)->data.keepalive, onrp_mac_stats(&pt)->data.keepalive);
	zassert_equal(onrp_mac_stats(&pt)->data.miss, 0);
	TC_PRINT("%d keep-alives, %u TBs in 65 s; FT counted %u\n", n,
		 onrp_mac_stats(&pt)->data.tbs - tbs, onrp_mac_stats(&ft)->data.keepalive);
}

ZTEST(mac_keepalive, test_ft_forgets_silent_child)
{
	struct onrp_mac_cfg cfg = cfg_on_carrier();
	struct onrp_mac_child_info c;
	struct onrp_mac_status st;

	world(62, &cfg);
	onrp_sim_run_for(&w, MS(3000));
	zassert_ok(onrp_mac_child_get(&ft, 0, &c));

	uint64_t last = onrp_sim_now(&w) - MS(c.last_seen_ms);

	zassert_ok(onrp_mac_stop(&pt)); /* gone without a release */
	/* forget_after 3 × UL_PERIOD 10 s after its last uplink. */
	onrp_sim_run_until(&w, last + MS(29900));
	zassert_ok(onrp_mac_status_get(&ft, &st));
	zassert_equal(st.children, 1, "too early");
	onrp_sim_run_until(&w, last + MS(30200));
	zassert_ok(onrp_mac_status_get(&ft, &st));
	zassert_equal(st.children, 0);
	zassert_equal(ft_log.assoc[ONRP_MAC_ASSOC_LOST], 1);
	zassert_equal(ft_log.assoc_last[ONRP_MAC_ASSOC_LOST].peer_long_id, PT_ID);
	zassert_equal(onrp_mac_stats(&ft)->data.forgotten, 1);
	TC_PRINT("forgotten %u ms after its last uplink\n",
		 (unsigned int)((ft_log.assoc_at[ONRP_MAC_ASSOC_LOST] - last) / ONRP_PHY_TICKS_PER_MS));
}

ZTEST(mac_keepalive, test_pt_reassociates_when_ft_returns)
{
	struct onrp_mac_cfg cfg = cfg_on_carrier();
	const struct onrp_mac_sync *s;
	struct onrp_mac_status st = {0};

	world(63, &cfg);
	/* Once T2 keeps its grid it follows no beacon: only the missing
	 * answers can tell it the FT is gone. */
	for (int i = 0; i < 200 && !st.data.t2_only; i++) {
		onrp_sim_run_for(&w, MS(100));
		zassert_ok(onrp_mac_status_get(&pt, &st));
	}
	zassert_true(st.data.t2_only);
	zassert_ok(onrp_mac_stop(&ft));
	/* The next uplink (keep-alive, <= 10 s) and its retransmissions
	 * 2.5 s apart go unanswered: loss.max_missed = 3 of them, and for
	 * as many Cluster Beacon periods (6 s) — the fourth, 7.5 s after
	 * the first. */
	onrp_sim_run_for(&w, MS(16000));
	zassert_equal(pt_log.lost, 0, "three answers missing within 5 s: not yet");
	onrp_sim_run_for(&w, MS(2500));
	zassert_equal(pt_log.lost, 1, "sync lost");
	s = &pt_log.syncs[MIN(pt_log.sync, IND_MAX) - 1];
	zassert_equal(s->event, ONRP_MAC_SYNC_LOST);
	zassert_equal(s->missed, cfg.loss.max_missed + 1);
	zassert_equal(pt_log.assoc[ONRP_MAC_ASSOC_LOST], 1);
	zassert_equal(onrp_mac_stats(&pt)->data.miss, cfg.loss.max_missed + 1);

	zassert_ok(onrp_mac_keys_set(&ft, test_cipher_key, test_integrity_key));
	zassert_ok(onrp_mac_start(&ft));
	onrp_sim_run_for(&w, MS(8000));
	zassert_equal(pt_log.assoc[ONRP_MAC_ASSOC_ACCEPTED], 2, "associated again");
	until_link(&w, &pt, 6000);
	zassert_true(onrp_mac_data_send(&pt, 0, (const uint8_t *)"back", 4) > 0);
	onrp_sim_run_for(&w, MS(3000));
	zassert_equal(ft_log.data_rx, 1);
	zassert_mem_equal(ft_log.data[0].sdu, "back", 4);
}

ZTEST_SUITE(mac_keepalive, NULL, NULL, NULL, NULL, NULL);
