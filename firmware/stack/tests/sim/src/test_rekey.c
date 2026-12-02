// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * Rekey by Key Index (K2; TS 103 636-4 6.4.3.1, plan 5.5): the FT gets
 * the next pair (opens with it), the PT gets it and seals with it at
 * once, then the FT seals with it too, then the old pair goes — data
 * flows both ways at every step. A PT late with it still hears its FT in
 * the grace. A PT that holds only the old pair no longer associates once
 * the FT dropped it.
 */

#include <string.h>

#include <zephyr/ztest.h>

#include <onrp/mac.h>

#include "scenario.h"

#define FT_ID  0x00000101U
#define PT_ID  0x00000201U
#define OLD_ID 0x00000202U

static struct onrp_sim w;
static struct onrp_mac ft, pt, old;
static struct ind_log ft_log, pt_log, old_log;

static const uint8_t next_cipher[16] = {0xc1, 0xc2, 0xc3, 0xc4, 0xc5, 0xc6, 0xc7, 0xc8,
					0xc9, 0xca, 0xcb, 0xcc, 0xcd, 0xce, 0xcf, 0xc0};
static const uint8_t next_integrity[16] = {0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88,
					   0x99, 0xaa, 0xbb, 0xcc, 0xdd, 0xee, 0xff, 0x01};

static void world(uint64_t seed)
{
	struct onrp_mac_cfg cfg = cfg_on_carrier();
	int ptn;

	world_init(&w, seed, 0);
	mac_node_keyed(&w, node_at(&w, 0, 0), &ft, ONRP_MAC_ROLE_FT, FT_ID, &cfg, &ft_log);
	onrp_sim_run_for(&w, MS(10));
	ptn = node_at(&w, 10, 0);
	mac_attach(&w, ptn, &pt, ONRP_MAC_ROLE_PT, PT_ID, &cfg, &pt_log);
	zassert_ok(onrp_mac_keys_set(&pt, test_cipher_key, test_integrity_key));
	zassert_ok(onrp_mac_start(&pt));
	until_link(&w, &pt, 6000);
}

/* One SDU up and one down; both delivered. */
static void round_trip(const char *up, const char *down)
{
	int up_before = ft_log.data_rx;
	int down_before = pt_log.data_rx;

	zassert_true(onrp_mac_data_send(&pt, 0, (const uint8_t *)up, strlen(up)) > 0);
	zassert_true(onrp_mac_data_send(&ft, PT_ID, (const uint8_t *)down, strlen(down)) > 0);
	onrp_sim_run_for(&w, MS(3000));
	zassert_equal(ft_log.data_rx, up_before + 1, "%s: up %d", up, ft_log.data_rx);
	zassert_mem_equal(ft_log.data[ft_log.data_rx - 1].sdu, up, strlen(up));
	zassert_equal(pt_log.data_rx, down_before + 1, "%s: down %d", down, pt_log.data_rx);
	zassert_mem_equal(pt_log.data[pt_log.data_rx - 1].sdu, down, strlen(down));
}

ZTEST(mac_rekey, test_key_index_api)
{
	world(61);
	zassert_equal(onrp_mac_keys_index(&pt), 0);
	zassert_equal(onrp_mac_keys_add(&pt, 4, next_cipher, next_integrity), -EINVAL);
	zassert_equal(onrp_mac_keys_use(&pt, 1), -ENOENT);
	zassert_ok(onrp_mac_keys_add(&pt, 1, next_cipher, next_integrity));
	zassert_equal(onrp_mac_keys_drop(&pt, 0), -EBUSY, "the sealing pair stays");
	zassert_ok(onrp_mac_keys_use(&pt, 1));
	zassert_equal(onrp_mac_keys_index(&pt), 1);
	zassert_ok(onrp_mac_keys_drop(&pt, 0));
	zassert_equal(onrp_mac_keys_drop(&pt, 0), -ENOENT);
}

ZTEST(mac_rekey, test_rekey_keeps_the_link)
{
	world(62);
	round_trip("before", "down0");

	/* Handed out: the FT opens with the next pair, the PT seals with it. */
	zassert_ok(onrp_mac_keys_add(&ft, 1, next_cipher, next_integrity));
	zassert_ok(onrp_mac_keys_add(&pt, 1, next_cipher, next_integrity));
	zassert_ok(onrp_mac_keys_use(&pt, 1));
	round_trip("handed", "down1");

	/* Switched: the FT seals with it too. */
	zassert_ok(onrp_mac_keys_use(&ft, 1));
	round_trip("switch", "down2");

	/* Done: the old pair goes at both. */
	zassert_ok(onrp_mac_keys_drop(&ft, 0));
	zassert_ok(onrp_mac_keys_drop(&pt, 0));
	round_trip("after", "down3");

	zassert_equal(onrp_mac_stats(&ft)->sec_err, 0);
	zassert_equal(onrp_mac_stats(&pt)->sec_err, 0);
	zassert_equal(pt_log.assoc[ONRP_MAC_ASSOC_LOST], 0, "no association lost");
}

/* The bench case (plan 5.5): the FT switched before the node got the next
 * pair. In the grace it seals to the node with the pair the node uses, so
 * the node still hears it (its Parameter Update); then it takes the next
 * pair and all goes on. */
ZTEST(mac_rekey, test_late_node_hears_its_gateway)
{
	world(64);
	round_trip("before", "down0");
	zassert_ok(onrp_mac_keys_add(&ft, 1, next_cipher, next_integrity));
	zassert_ok(onrp_mac_keys_use(&ft, 1)); /* switched; the PT holds only 0 */
	round_trip("late", "grace");
	zassert_equal(onrp_mac_stats(&pt)->sec_err, 0, "the PT opened everything");

	/* Its update arrives: it seals with 1 from now on, the FT follows it. */
	zassert_ok(onrp_mac_keys_add(&pt, 1, next_cipher, next_integrity));
	zassert_ok(onrp_mac_keys_use(&pt, 1));
	round_trip("caught", "up");
	zassert_ok(onrp_mac_keys_drop(&ft, 0));
	round_trip("after", "done");
	zassert_equal(pt_log.assoc[ONRP_MAC_ASSOC_LOST], 0, "no association lost");
}

ZTEST(mac_rekey, test_old_pair_shut_out)
{
	struct onrp_mac_cfg cfg = cfg_on_carrier();
	struct onrp_mac_status st;

	world(63);
	zassert_ok(onrp_mac_keys_add(&ft, 1, next_cipher, next_integrity));
	zassert_ok(onrp_mac_keys_use(&ft, 1));
	zassert_ok(onrp_mac_keys_drop(&ft, 0));

	/* A node that kept only the old pair (missed or removed, K2). */
	mac_attach(&w, node_at(&w, 0, 10), &old, ONRP_MAC_ROLE_PT, OLD_ID, &cfg, &old_log);
	zassert_ok(onrp_mac_keys_set(&old, test_cipher_key, test_integrity_key));
	zassert_ok(onrp_mac_start(&old));
	onrp_sim_run_for(&w, MS(8000));

	zassert_ok(onrp_mac_status_get(&old, &st));
	zassert_not_equal(st.assoc, ONRP_MAC_ASSOC_DONE, "the old pair does not associate");
	zassert_equal(ft_log.assoc[ONRP_MAC_ASSOC_ACCEPTED], 1, "only the first PT");
}

ZTEST_SUITE(mac_rekey, NULL, NULL, NULL, NULL, NULL);
