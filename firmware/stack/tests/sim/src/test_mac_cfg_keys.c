// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * The runtime keys by name (C2, doc/stack/mac.org "Configuration"): set,
 * read back, refused out of range or unknown, every key listed once; the
 * checks between keys (4.5: routers per parent within children per
 * parent).
 */

#include <errno.h>
#include <string.h>

#include <zephyr/ztest.h>

#include <onrp/mac/codes.h>

#include "scenario.h"

ZTEST(mac_cfg_keys, test_cfg_keys)
{
	struct onrp_mac_cfg c;
	int32_t v = 0;
	unsigned int n = 0;

	onrp_mac_cfg_defaults(&c);
	/* The names of doc/stack/mac.org, Configuration. */
	zassert_ok(onrp_mac_cfg_key_set(&c, "beacon.cluster_period_ms", 500));
	zassert_equal(c.beacon.cluster_period_ms, 500);
	zassert_ok(onrp_mac_cfg_key_set(&c, "radio.tx_power_dbm", 12));
	zassert_ok(onrp_mac_cfg_key_get(&c, "radio.tx_power_dbm", &v));
	zassert_equal(v, 12);
	zassert_ok(onrp_mac_cfg_key_get(&c, "airtime.default.listen_every", &v));
	zassert_equal(v, 1);
	/* Fixed since 4.10: no keys. */
	zassert_equal(onrp_mac_cfg_key_set(&c, "radio.mcs", 3), -ENOENT);
	zassert_equal(onrp_mac_cfg_key_set(&c, "rach.length_slots", 4), -ENOENT);
	zassert_equal(onrp_mac_cfg_key_set(&c, "security.mode", 0), -ENOENT);
	zassert_equal(onrp_mac_cfg_key_set(&c, "radio.channel", -1), -ERANGE);
	zassert_equal(onrp_mac_cfg_key_set(&c, "radio.colour", 1), -ENOENT);
	zassert_ok(onrp_mac_cfg_validate(&c, NULL));
	/* E1: routers are children too — never more of them per parent. */
	zassert_ok(onrp_mac_cfg_key_set(&c, "mesh.routers_per_parent", 4));
	zassert_ok(onrp_mac_cfg_key_set(&c, "assoc.max_children", 3));
	zassert_equal(onrp_mac_cfg_validate(&c, NULL), -EINVAL);
	zassert_ok(onrp_mac_cfg_key_set(&c, "assoc.max_children", 4));
	zassert_ok(onrp_mac_cfg_validate(&c, NULL));
	unsigned int air = 0;

	while (onrp_mac_cfg_key_name(n) != NULL) {
		zassert_ok(onrp_mac_cfg_key_get(&c, onrp_mac_cfg_key_name(n), &v));
		air += strncmp(onrp_mac_cfg_key_name(n), "airtime.", 8) == 0;
		n++;
	}
	/* 2.5 / 5.2: join.window_s .. join.attempts; 5.2c: join.search_s;
	 * 5.5: rekey.*; 4.7: the 4 alloc keys went; 4.10: radio.mcs,
	 * rach.length_slots and security.mode went; 4.5: mesh.*, 4; 4.5c-2:
	 * mesh.scan_interval_s, move_gain, move_after_s, 3; 4.5d:
	 * mesh.sr_hop_limit, sr_validity_s, 2; 4.5e: mesh.channel_lead_s, 1.
	 * Then the
	 * registered policies' tunable fields: default's 3, and those of
	 * policies other tests registered before. */
	zassert_equal(n - air, 42);
	zassert_true(air >= 3, "%u", air);
}

ZTEST_SUITE(mac_cfg_keys, NULL, NULL, NULL, NULL, NULL);
