// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * Settings that leave a cell no free frame (rule C2; which and why:
 * src/mac/config/cfg_ranges.h) change nothing:
 *  - a running cell refuses them (onrp_mac_config_set()), keeps the
 *    settings it has, and its child's link and data go on;
 *  - no MAC is set up with them.
 * Before, each was taken: a Cluster Beacon every 10 ms and a door in
 * every frame let no node in and no scan end, a door every second frame
 * left no slot.
 *
 * And a slot whose period divides the door's (ft_alloc.c): no child gets
 * one in a door frame or the frame after — it could not ask through the
 * door while it keeps that slot (a node that is to route).
 */

#include <errno.h>
#include <string.h>

#include <zephyr/ztest.h>

#include <onrp/mac.h>

#include "scenario.h"

#define N_PT 8

static struct onrp_sim w;
static struct onrp_mac ft, pt[N_PT], other;
static struct ind_log ft_log, pt_log[N_PT];

static const struct {
	const char *key;
	int32_t value;
} bad[] = {
	{"beacon.cluster_period_ms", 10}, /* a beacon in every frame */
	{"beacon.network_period_ms", 50}, /* a Beacon Nonce counts 150 ms */
	{"rach.every_frames", 1},         /* the door in every frame */
	{"rach.every_frames", 2},         /* ... or the frame after it */
	{"rach.every_frames", 4},         /* with routers: no multiple of 5 */
};

ZTEST(cfg_refused, test_running_cell_keeps_its_settings)
{
	struct onrp_mac_cfg cfg = cfg_on_carrier(), was;
	struct onrp_mac_params par;
	struct onrp_mac_status st;
	uint8_t sdu[4] = {1, 2, 3, 4};

	world_init(&w, 71, 0);
	mac_node_keyed(&w, node_at(&w, 0, 0), &ft, ONRP_MAC_ROLE_FT, 0x101, &cfg, &ft_log);
	mac_node_keyed(&w, node_at(&w, 8, 0), &pt[0], ONRP_MAC_ROLE_PT, 0x201, &cfg, &pt_log[0]);
	until_link(&w, &pt[0], 10000);
	was = ft.cfg;
	par = ft.par;
	test_mac_mem(&other);
	zassert_ok(onrp_mac_init(&other, ft.env, ONRP_MAC_ROLE_FT, 0x102, &cfg), "as built: set up");

	for (size_t i = 0; i < ARRAY_SIZE(bad); i++) {
		struct onrp_mac_cfg c = cfg;
		int beacons = ft_log.tx_ok, got = ft_log.data_rx;

		zassert_ok(onrp_mac_cfg_key_set(&c, bad[i].key, bad[i].value));
		zassert_equal(onrp_mac_config_set(&ft, &c), -EINVAL, "%s = %d", bad[i].key,
			      (int)bad[i].value);
		zassert_mem_equal(&ft.cfg, &was, sizeof(was), "its settings as they were");
		zassert_mem_equal(&ft.par, &par, sizeof(par));
		/* Nor is a MAC set up with them. */
		test_mac_mem(&other);
		zassert_equal(onrp_mac_init(&other, ft.env, ONRP_MAC_ROLE_FT, 0x102, &c), -EINVAL,
			      "%s = %d", bad[i].key, (int)bad[i].value);

		/* The cell runs on: its beacons, its child's uplink. */
		zassert_true(onrp_mac_data_send(&pt[0], 0, sdu, sizeof(sdu)) > 0);
		onrp_sim_run_for(&w, MS(5000));
		zassert_true(ft_log.tx_ok > beacons, "beacons after %s", bad[i].key);
		zassert_equal(ft_log.data_rx, got + 1, "the child's SDU after %s", bad[i].key);
		zassert_ok(onrp_mac_status_get(&pt[0], &st));
		zassert_equal(st.assoc, ONRP_MAC_ASSOC_DONE);
	}
	/* The same door period where nobody routes is a setting it takes. */
	cfg.mesh.routers_per_parent = 0;
	cfg.rach.every_frames = 4;
	zassert_ok(onrp_mac_config_set(&ft, &cfg));
}

ZTEST(cfg_refused, test_slot_keeps_off_the_door)
{
	struct onrp_mac_cfg cfg = cfg_on_carrier();
	struct onrp_mac_child_info c;
	struct onrp_mac_status st;

	/* A slot every 5 frames, the door every 10. */
	zassert_ok(onrp_mac_cfg_key_set(&cfg, "airtime.default.repetition", 5));
	zassert_equal(cfg.rach.every_frames, 10);
	world_init(&w, 72, 0);
	mac_node_keyed(&w, node_at(&w, 0, 0), &ft, ONRP_MAC_ROLE_FT, 0x101, &cfg, &ft_log);
	onrp_sim_run_for(&w, MS(10));
	for (int i = 0; i < N_PT; i++) {
		mac_node_keyed(&w, node_at(&w, 8, 2 * i), &pt[i], ONRP_MAC_ROLE_PT,
			       0x201U + (uint32_t)i, &cfg, &pt_log[i]);
	}
	for (int i = 0; i < N_PT; i++) {
		until_link(&w, &pt[i], 30000);
	}
	zassert_ok(onrp_mac_status_get(&ft, &st));
	zassert_equal(st.children, N_PT);
	for (unsigned int i = 0; i < N_PT; i++) {
		zassert_ok(onrp_mac_child_get(&ft, i, &c));
		zassert_equal(c.alloc.repeat, 5);

		uint32_t after = (c.alloc.first_frame + 5U - st.door_phase % 5U) % 5U;

		/* 0: in every door frame; 1: in every frame after one. */
		zassert_true(after >= 2U, "0x%08x: its slot %u frame(s) after the door's",
			     (unsigned int)c.long_id, (unsigned int)after);
	}
}

ZTEST_SUITE(cfg_refused, NULL, NULL, NULL, NULL, NULL);
