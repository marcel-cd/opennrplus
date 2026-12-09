// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * Allocations and the frame map (R1, TS 103 636-4 5.1.3, 5.4.2;
 * doc/stack/mac.org): several PTs of two classes get blocks that never
 * meet, never use a subslot the last-minute scan found busy, never the
 * beacon area in a beacon frame nor the door in a door frame; the door
 * the beacon announces leaves a busy subslot out; a PT associates again
 * after the FT restarted; an FT's release reaches the PT in a listen
 * occurrence.
 */

#include <zephyr/ztest.h>

#include <onrp/mac.h>

#include "scenario.h"

#define FT_ID 0x00000101U
#define N_PT  6
#define S     ((uint64_t)ONRP_PHY_SUBSLOT_TICKS)

static struct onrp_sim w;
static struct onrp_mac ft, pt[N_PT];
static struct ind_log ft_log, pt_log[N_PT];
static struct rec rr;

/* The FT at 0 and an interferer at -60 dBm (busy) on `on` subslots
 * from `first` in every frame of its grid. */
static void ft_with_noise(uint64_t seed, const struct onrp_mac_cfg *cfg, uint8_t first,
			  uint8_t on)
{
	struct onrp_mac_status st;

	world_init(&w, seed, 0);
	world_log(&w);
	mac_node_keyed(&w, node_at(&w, 0, 0), &ft, ONRP_MAC_ROLE_FT, FT_ID, cfg, &ft_log);
	zassert_ok(onrp_mac_status_get(&ft, &st)); /* radio.channel: the grid is set */
	if (on > 0) {
		const struct onrp_sim_interferer i = {
			.carrier = TEST_CARRIER, .power_q1 = 2 * -60, .period = ONRP_PHY_FRAME_TICKS,
			.on = (uint32_t)(on * S), .phase = st.frame0 + first * S,
		};

		zassert_true(onrp_sim_interferer_add(&w, &i) >= 0);
	}
	onrp_sim_run_for(&w, MS(10));
}

static void pts(const struct onrp_mac_cfg *cfg, int n)
{
	for (int i = 0; i < n; i++) {
		int node = node_at(&w, 8 + 2 * i, 3 * i);

		mac_node_keyed(&w, node, &pt[i], ONRP_MAC_ROLE_PT, 0x201U + (uint32_t)i, cfg,
			       &pt_log[i]);
		zassert_ok(onrp_mac_power_constrained_set(&pt[i], i % 2 == 0));
	}
}

/* Cluster Beacons every 200 frames from 0, Network Beacons every 400
 * from 100 (the defaults); doors every 10. */
static bool beacon_frame(uint32_t f)
{
	return f % 200U == 0 || f % 400U == 100U;
}

static uint64_t mask_of(const struct onrp_mac_alloc_info *a)
{
	return (3ULL << a->ul_start) | (3ULL << a->dl_start);
}

ZTEST(mac_assoc_alloc, test_never_overlap_or_busy)
{
	struct onrp_mac_cfg cfg = cfg_on_carrier();
	struct onrp_mac_child_info c[N_PT];
	struct onrp_mac_status st;

	ft_with_noise(31, &cfg, 20, 3); /* subslots 20-22 busy */
	pts(&cfg, N_PT);
	onrp_sim_run_for(&w, MS(9000));
	zassert_equal(onrp_sim_overflows(&w), 0);
	zassert_ok(onrp_mac_status_get(&ft, &st));
	zassert_equal(st.children, N_PT, "children %u", st.children);
	zassert_true(st.fmap.busy_valid);
	zassert_equal((st.fmap.busy >> 20) & 7U, 7U, "the scan saw the interferer");

	for (int i = 0; i < N_PT; i++) {
		struct onrp_mac_status ps;

		zassert_ok(onrp_mac_child_get(&ft, (unsigned int)i, &c[i]));
		zassert_ok(onrp_mac_status_get(&pt[c[i].long_id - 0x201U], &ps));
		zassert_equal(ps.assoc, ONRP_MAC_ASSOC_DONE);
		zassert_equal(ps.alloc.ul_start, c[i].alloc.ul_start, "PT and FT agree");
		zassert_equal(ps.alloc.next_sfn, c[i].alloc.next_sfn);
		/* 5.1.2 step 8: no busy subslot. */
		zassert_equal(mask_of(&c[i].alloc) & st.fmap.busy, 0, "child %d on busy", i);
		/* Beacon area / door: only in frames without beacon / door. */
		for (uint32_t k = 0; k < 4000U / c[i].alloc.repeat; k++) {
			uint32_t f = c[i].alloc.first_frame + k * c[i].alloc.repeat;

			zassert_false(c[i].alloc.ul_start < st.fmap.beacon_len && beacon_frame(f),
				      "child %d in beacon frame %u", i, f);
			zassert_false(f % 10U == 0 && (c[i].alloc.block == st.fmap.resp_block ||
						     c[i].alloc.ul_start == st.fmap.door_start),
				      "child %d in the door of frame %u", i, f);
		}
		for (int j = 0; j < i; j++) {
			uint32_t g = c[i].alloc.repeat;

			for (uint32_t r = c[j].alloc.repeat; r != 0;) {
				uint32_t t = g % r;

				g = r;
				r = t;
			}
			zassert_false(c[i].alloc.block == c[j].alloc.block &&
					      c[i].alloc.first_frame % g == c[j].alloc.first_frame % g,
				      "children %d and %d meet", i, j);
		}
		TC_PRINT("%s block %u, every %u, first frame %u\n",
			 c[i].profile, c[i].alloc.block, c[i].alloc.repeat,
			 c[i].alloc.first_frame);
	}
}

ZTEST(mac_assoc_alloc, test_door_leaves_busy_out)
{
	struct onrp_mac_cfg cfg = cfg_on_carrier();
	struct onrp_mac_ie_iter it;
	struct onrp_mac_ie ie;
	struct onrp_mac_ie_val v;
	struct onrp_mac_hdr h;
	bool seen = false;

	ft_with_noise(32, &cfg, 11, 1); /* the last door subslot busy */
	struct onrp_phy *p = raw_radio(&w, node_at(&w, 10, 5), &rr);
	const struct onrp_phy_rx rx = {
		.start_time = onrp_sim_now(&w) + MS(1), .handle = 1, .duration = (uint32_t)MS(2100),
		.mode = ONRP_PHY_RX_CONTINUOUS,
	};

	zassert_ok(onrp_phy_rx(p, &rx));
	pts(&cfg, 1);
	onrp_sim_run_for(&w, MS(5000));

	/* 5.3.2: the Cluster Beacon's RACH IE: subslots 8-10 only. */
	for (int i = 0; i < rr.n && !seen; i++) {
		const struct onrp_phy_evt *e = &rr.ev[i];

		if (e->type != ONRP_PHY_EVT_RX || e->rx.plcf.type != ONRP_PHY_PLCF_TYPE_1) {
			continue;
		}
		zassert_true(onrp_mac_pdu_parse(e->rx.data, e->rx.len, &h, &it) > 0);
		while (onrp_mac_ie_next(&it, &ie) > 0) {
			if (onrp_mac_ie_parse(&ie, &v) == 0 && v.type == ONRP_MAC_IE_RACH) {
				zassert_equal(v.rach.res.start_subslot, 8);
				zassert_false(v.rach.res.len_slots);
				zassert_equal(v.rach.res.length, 3);
				seen = true;
			}
		}
	}
	zassert_true(seen, "no Cluster Beacon heard");
	/* A 3-subslot request still fits at start position 0. */
	zassert_equal(pt_log[0].assoc[ONRP_MAC_ASSOC_ACCEPTED], 1);
}

ZTEST(mac_assoc_alloc, test_reassociates_after_ft_restart)
{
	struct onrp_mac_cfg cfg = cfg_on_carrier();

	cfg.mesh.search_pause_max_s = 0; /* searching on, no pauses (4.5c) */

	ft_with_noise(33, &cfg, 0, 0);
	pts(&cfg, 1);
	onrp_sim_run_for(&w, MS(3000));
	zassert_equal(pt_log[0].assoc[ONRP_MAC_ASSOC_ACCEPTED], 1);

	zassert_ok(onrp_mac_stop(&ft));
	/* 4.2f: associated, the PT follows no beacons (T2); it misses the
	 * FT at its next uplink — the keep-alive (10 s) — and after
	 * loss.max_missed answers in a row (2.5 s apart) it is lost. */
	onrp_sim_run_for(&w, MS(20000));
	zassert_equal(pt_log[0].lost, 1, "sync lost");
	zassert_equal(pt_log[0].assoc[ONRP_MAC_ASSOC_LOST], 1, "association lost with it");
	/* A new grid, new Short RD ID, an empty child table. */
	zassert_ok(onrp_mac_keys_set(&ft, test_cipher_key, test_integrity_key));
	zassert_ok(onrp_mac_start(&ft));
	onrp_sim_run_for(&w, MS(8000));
	zassert_equal(pt_log[0].assoc[ONRP_MAC_ASSOC_ACCEPTED], 2);
	zassert_equal(ft_log.assoc[ONRP_MAC_ASSOC_ACCEPTED], 2);
}

ZTEST(mac_assoc_alloc, test_pt_restart_keeps_place)
{
	struct onrp_mac_cfg cfg = cfg_on_carrier();
	struct onrp_mac_child_info c0, c1;
	struct onrp_mac_status ps;

	ft_with_noise(35, &cfg, 0, 0);
	pts(&cfg, 1);
	onrp_sim_run_for(&w, MS(3000));
	zassert_ok(onrp_mac_child_get(&ft, 0, &c0));
	/* The PT starts again; the FT still has it (no keep-alive yet). */
	zassert_ok(onrp_mac_stop(&pt[0]));
	zassert_ok(onrp_mac_start(&pt[0]));
	onrp_sim_run_for(&w, MS(5000));
	zassert_equal(pt_log[0].assoc[ONRP_MAC_ASSOC_ACCEPTED], 2);
	zassert_ok(onrp_mac_child_get(&ft, 0, &c1));
	zassert_equal(onrp_mac_child_get(&ft, 1, &c1), -ENOENT, "one child");
	zassert_ok(onrp_mac_child_get(&ft, 0, &c1));
	zassert_equal(c1.alloc.block, c0.alloc.block, "the same place");
	zassert_equal(c1.alloc.first_frame % c1.alloc.repeat, c0.alloc.first_frame % c0.alloc.repeat);
	zassert_ok(onrp_mac_status_get(&pt[0], &ps));
	zassert_equal(ps.alloc.next_sfn, c1.alloc.next_sfn, "PT and FT agree");
	zassert_equal(ps.alloc.ul_start, c1.alloc.ul_start);
}

ZTEST(mac_assoc_alloc, test_ft_release_reaches_pt)
{
	struct onrp_mac_cfg cfg = cfg_on_carrier();
	struct onrp_mac_status st;

	cfg.assoc.reject_time_s = 5;
	ft_with_noise(34, &cfg, 0, 0);
	pts(&cfg, 2); /* PT 0 battery (listens every 4th), PT 1 mains */
	onrp_sim_run_for(&w, MS(4000));
	zassert_equal(ft_log.assoc[ONRP_MAC_ASSOC_ACCEPTED], 2);

	zassert_ok(onrp_mac_ft_release(&ft, 0x202U, ONRP_MAC_RELEASE_TERMINATION));
	zassert_ok(onrp_mac_ft_release(&ft, 0x201U, ONRP_MAC_RELEASE_TERMINATION));
	zassert_equal(onrp_mac_ft_release(&ft, 0x2FFU, 0), -ENOENT);
	/* Mains: the next occurrence (1 s); battery: the next listen one. */
	onrp_sim_run_for(&w, MS(1100));
	zassert_equal(pt_log[1].assoc[ONRP_MAC_ASSOC_RELEASED], 1);
	zassert_true(pt_log[1].assoc_last[ONRP_MAC_ASSOC_RELEASED].by_peer);
	onrp_sim_run_for(&w, MS(10000));
	zassert_equal(pt_log[0].assoc[ONRP_MAC_ASSOC_RELEASED], 1);
	zassert_equal(ft_log.assoc[ONRP_MAC_ASSOC_RELEASED], 2);
	/* 5 s later both are back. */
	onrp_sim_run_for(&w, MS(8000));
	zassert_ok(onrp_mac_status_get(&ft, &st));
	zassert_equal(st.children, 2);
}

ZTEST_SUITE(mac_assoc_alloc, NULL, NULL, NULL, NULL, NULL);
