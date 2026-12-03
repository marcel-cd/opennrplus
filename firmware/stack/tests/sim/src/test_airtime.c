// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * Airtime policies (plan 4.7, with the part length of 4.6;
 * <onrp/mac/airtime.h>): the FT's app code chooses a node's link,
 * configuration gives the numbers, the FT sends the link and the node
 * follows. The tests' network app (airtime_app.c): every other suite.
 *  - "long5", a policy with parts of 5 subslots in its code (MCS2: 205
 *    octets): an SDU of 150 octets up and down in one PDU each, the block
 *    on the grid of that length.
 *  - "listening" (Repetition 0, always listening; the test's selector
 *    gives it to a node without Power Const): no allocation, data up by
 *    random access, DL within 0.1 s, the keep-alive by random access
 *    holds the link.
 *  - "ra_only" (Repetition 0): DL only in the answer to an uplink.
 *  - "listening" as the firmware runs (MCS3, the network's parts of 4
 *    subslots, a door of 8; plans 4.6, 4.10): 150 octets up by random
 *    access and down, one PDU each; the node at the MCS the Association
 *    Response named.
 *  - "sensor": its Repetition from the configuration, its own length;
 *    the PT knows only what the FT sent.
 *  - A policy the selector gives but nobody registered: default.
 */

#include <errno.h>
#include <string.h>

#include <zephyr/ztest.h>

#include <onrp/mac.h>

#include "scenario.h"

#define FT_ID 0x00000101U
#define PT_ID 0x00000201U

static struct onrp_sim w;
static struct onrp_mac ft, pt;
static struct ind_log ft_log, pt_log;
static uint8_t big[150];

/* The network's part length (test_fixed): 2 subslots, as the firmware 4. */
static const struct onrp_airtime_policy listening = {
	.name = "listening",
	.label = "Always listening",
	.link = {.repetition = 0,
		 .length = ONRP_AIRTIME_LENGTH_NETWORK,
		 .listen_every = 1,
		 .always_listen = true},
};

static const struct onrp_airtime_policy ra_only = {
	.name = "ra_only",
	.label = "Random access only",
	.link = {.repetition = 0, .length = ONRP_AIRTIME_LENGTH_NETWORK, .listen_every = 1},
};

static const struct onrp_airtime_policy long5 = {
	.name = "long5",
	.label = "Parts of 5 subslots",
	.link = {.repetition = 100, .length = 5, .listen_every = 1},
};

static const struct onrp_airtime_policy sensor = {
	.name = "sensor",
	.label = "Sensors",
	.link = {.repetition = 50, .length = 3, .listen_every = 1},
	.tunable = ONRP_AIRTIME_REPETITION,
};

static const struct onrp_airtime_policy nobody = {
	.name = "nobody",
	.label = "Not registered",
	.link = {.repetition = 7, .length = 2, .listen_every = 1},
};

static const struct onrp_airtime_policy *chosen;

/* The test's selection: a node without Power Const takes `chosen`, the
 * others what the tests' network app gives them. */
static const struct onrp_airtime_policy *pick(const struct onrp_airtime_who *who)
{
	return !who->power_const && !who->pledge ? chosen : test_airtime_select(who);
}

/* An FT and a PT without Power Const; the FT chooses with pick(). */
static void world(uint64_t seed, const struct onrp_mac_cfg *cfg)
{
	int ptn;

	world_init(&w, seed, 0);
	onrp_airtime_selector_set(pick); /* after the tests' app */
	mac_node_keyed(&w, node_at(&w, 0, 0), &ft, ONRP_MAC_ROLE_FT, FT_ID, cfg, &ft_log);
	onrp_sim_run_for(&w, MS(10));
	ptn = node_at(&w, 10, 0);
	mac_attach(&w, ptn, &pt, ONRP_MAC_ROLE_PT, PT_ID, cfg, &pt_log);
	zassert_ok(onrp_mac_keys_set(&pt, test_cipher_key, test_integrity_key));
	zassert_ok(onrp_mac_start(&pt));
	until_link(&w, &pt, 8000);
}

static struct onrp_mac_cfg cfg_mcs2(const struct onrp_airtime_policy *p)
{
	struct onrp_mac_cfg c = cfg_on_carrier();

	test_fixed.mcs = 2;
	if (p != NULL && p != &nobody) {
		zassert_ok(onrp_airtime_policy_register(p));
	}
	chosen = p;
	return c;
}

static void child(struct onrp_mac_child_info *ci, const char *policy)
{
	zassert_ok(onrp_mac_child_get(&ft, 0, ci));
	zassert_equal(ci->long_id, PT_ID);
	zassert_str_equal(ci->policy, policy);
}

ZTEST(mac_airtime, test_part_length)
{
	struct onrp_mac_cfg cfg = cfg_mcs2(&long5);
	struct onrp_mac_child_info ci;

	memset(big, 0xA5, sizeof(big));
	world(71, &cfg);
	child(&ci, "long5");

	int up = ft_log.data_rx, down = pt_log.data_rx;

	zassert_true(ci.alloc.valid);
	zassert_equal(ci.alloc.len, 5, "parts of 5 subslots");
	/* Its grid: UL 5 | D 2 | DL 5 | G 2 = 14, three blocks a frame. */
	zassert_equal(ci.alloc.ul_start % 14U, 0, "UL at %u", ci.alloc.ul_start);
	zassert_equal(ci.alloc.dl_start, ci.alloc.ul_start + 7U);
	zassert_true(onrp_mac_data_max(&pt) >= sizeof(big), "%u", (unsigned int)onrp_mac_data_max(&pt));
	zassert_true(onrp_mac_data_max_to(&ft, PT_ID) >= sizeof(big));

	uint32_t tbs_ft = onrp_mac_stats(&ft)->data.tbs;

	zassert_true(onrp_mac_data_send(&pt, 0, big, sizeof(big)) > 0);
	zassert_true(onrp_mac_data_send(&ft, PT_ID, big, sizeof(big)) > 0);
	onrp_sim_run_for(&w, MS(4000));
	zassert_equal(ft_log.data_rx, up + 1);
	zassert_equal(ft_log.data[up].len, sizeof(big), "one PDU up");
	zassert_equal(pt_log.data_rx, down + 1);
	zassert_equal(pt_log.data[down].len, sizeof(big), "one PDU down");
	zassert_equal(onrp_mac_stats(&ft)->data.tbs - tbs_ft, 1, "one TB down");
}

ZTEST(mac_airtime, test_listening)
{
	struct onrp_mac_cfg cfg = cfg_mcs2(&listening);
	struct onrp_mac_child_info ci;

	world(72, &cfg);
	child(&ci, "listening");
	zassert_false(ci.alloc.valid, "no allocation");
	zassert_true(ci.link.always_listen);
	zassert_equal(pt_log.assoc[ONRP_MAC_ASSOC_ACCEPTED], 1);
	/* The node knows it from the FT's airtime IE only; its status says so
	 * (the diagnostics, plan 6.2). */
	zassert_true(pt.pt.lk.always_listen, "the FT said: always listening");
	zassert_equal(pt.pt.lk.repetition, 0);

	struct onrp_mac_status st;

	zassert_ok(onrp_mac_status_get(&pt, &st));
	zassert_true(st.link.always_listen && st.link.repetition == 0);

	/* Up: by random access. */
	int up = ft_log.data_rx;

	zassert_true(onrp_mac_data_send(&pt, 0, (const uint8_t *)"up-ra", 5) > 0);
	onrp_sim_run_for(&w, MS(1000));
	zassert_equal(ft_log.data_rx, up + 1, "up by random access");
	zassert_mem_equal(ft_log.data[up].sdu, "up-ra", 5);
	zassert_true(onrp_mac_stats(&pt)->data.ra_tx > 0);
	zassert_true(onrp_mac_stats(&ft)->data.ra_rx > 0);

	/* Down: at once, it listens; its feedback by random access. */
	for (int i = 0; i < 3; i++) {
		int down = pt_log.data_rx, ok = ft_log.data_ok;
		uint64_t t0 = onrp_sim_now(&w);

		zassert_true(onrp_mac_data_send(&ft, PT_ID, (const uint8_t *)"down", 4) > 0);
		onrp_sim_run_for(&w, MS(600));
		zassert_equal(pt_log.data_rx, down + 1, "DL %d", i);
		zassert_true(pt_log.data[down].at - t0 < MS(100), "DL %d after %u ms", i,
			     (unsigned int)((pt_log.data[down].at - t0) / MS(1)));
		zassert_equal(ft_log.data_ok, ok + 1, "DL %d acknowledged", i);
		TC_PRINT("DL %d: %u ms\n", i, (unsigned int)((pt_log.data[down].at - t0) / MS(1)));
	}

	/* The keep-alive by random access holds it (forget after 3 × 10 s). */
	uint32_t tbs = onrp_mac_stats(&pt)->data.tbs;

	onrp_sim_run_for(&w, MS(40000));
	zassert_equal(pt_log.assoc[ONRP_MAC_ASSOC_LOST], 0, "PT kept the association");
	zassert_equal(ft_log.assoc[ONRP_MAC_ASSOC_LOST], 0, "FT kept the child");
	zassert_ok(onrp_mac_child_get(&ft, 0, &ci));
	zassert_true(onrp_mac_stats(&pt)->data.keepalive >= 3);
	zassert_true(onrp_mac_stats(&pt)->data.tbs - tbs <= 5, "only the keep-alive: %u",
		     onrp_mac_stats(&pt)->data.tbs - tbs);
	zassert_equal(onrp_mac_stats(&ft)->sec_err, 0);
}

ZTEST(mac_airtime, test_random_access)
{
	struct onrp_mac_cfg cfg = cfg_mcs2(&ra_only);
	struct onrp_mac_child_info ci;

	world(73, &cfg);
	child(&ci, "ra_only");
	zassert_false(ci.alloc.valid);
	zassert_false(pt.pt.lk.always_listen);

	int down = pt_log.data_rx, up = ft_log.data_rx;

	/* Queued down: it does not listen, so nothing yet... */
	zassert_true(onrp_mac_data_send(&ft, PT_ID, (const uint8_t *)"later", 5) > 0);
	onrp_sim_run_for(&w, MS(1500));
	zassert_equal(pt_log.data_rx, down, "no DL without an uplink");

	/* ... until it sends: the answer carries it. */
	zassert_true(onrp_mac_data_send(&pt, 0, (const uint8_t *)"hello", 5) > 0);
	onrp_sim_run_for(&w, MS(1500));
	zassert_equal(ft_log.data_rx, up + 1);
	zassert_equal(pt_log.data_rx, down + 1, "DL in the answer");
	zassert_mem_equal(pt_log.data[down].sdu, "later", 5);
}

ZTEST(mac_airtime, test_firmware_defaults)
{
	struct onrp_mac_cfg cfg = cfg_firmware();
	struct onrp_mac_child_info ci;

	zassert_ok(onrp_airtime_policy_register(&listening));
	chosen = &listening;
	memset(big, 0x5A, sizeof(big));
	world(76, &cfg);
	child(&ci, "listening");
	zassert_equal(ci.link.length, 4, "the network's");
	zassert_equal(pt.par.mcs, 3, "the link's MCS from the Association Response");
	/* Half the door of 8: 4 subslots at MCS3, 209 - 10. */
	zassert_equal(onrp_mac_data_max(&pt), 199, "%u", (unsigned int)onrp_mac_data_max(&pt));

	int up = ft_log.data_rx, down = pt_log.data_rx;

	zassert_true(onrp_mac_data_send(&pt, 0, big, sizeof(big)) > 0);
	onrp_sim_run_for(&w, MS(1500));
	zassert_equal(ft_log.data_rx, up + 1, "up by random access");
	zassert_equal(ft_log.data[up].len, sizeof(big), "one PDU up");
	zassert_true(onrp_mac_data_send(&ft, PT_ID, big, sizeof(big)) > 0);
	onrp_sim_run_for(&w, MS(600));
	zassert_equal(pt_log.data_rx, down + 1, "down at once");
	zassert_equal(pt_log.data[down].len, sizeof(big), "one PDU down");
	zassert_equal(onrp_mac_stats(&ft)->sec_err, 0);
}

ZTEST(mac_airtime, test_own_policy)
{
	struct onrp_mac_cfg cfg = cfg_mcs2(&sensor);
	struct onrp_mac_child_info ci;

	zassert_ok(onrp_mac_cfg_key_set(&cfg, "airtime.sensor.repetition", 20));
	zassert_equal(onrp_mac_cfg_key_set(&cfg, "airtime.sensor.length", 4), -ENOENT,
		      "not tunable");
	world(74, &cfg);
	child(&ci, "sensor");
	zassert_true(ci.alloc.valid);
	zassert_equal(ci.alloc.repeat, 20, "its Repetition from the configuration");
	zassert_equal(ci.alloc.len, 3, "its own length");
	zassert_equal(pt.pt.lk.repetition, 20, "the node got it from the FT");
	zassert_equal(pt.pt.lk.length, 3);

	int up = ft_log.data_rx, down = pt_log.data_rx;

	zassert_true(onrp_mac_data_send(&pt, 0, (const uint8_t *)"own", 3) > 0);
	zassert_true(onrp_mac_data_send(&ft, PT_ID, (const uint8_t *)"pol", 3) > 0);
	onrp_sim_run_for(&w, MS(1500));
	zassert_equal(ft_log.data_rx, up + 1);
	zassert_equal(pt_log.data_rx, down + 1);
}

ZTEST(mac_airtime, test_not_registered)
{
	struct onrp_mac_cfg cfg = cfg_mcs2(&nobody);
	struct onrp_mac_child_info ci;

	world(75, &cfg);
	child(&ci, "default");
	zassert_equal(ci.alloc.repeat, 100);
}

static void after(void *f)
{
	(void)f;
	onrp_airtime_selector_set(test_airtime_select); /* the tests' app for the others */
}

ZTEST_SUITE(mac_airtime, NULL, NULL, NULL, after, NULL);
