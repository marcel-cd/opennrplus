// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The runtime keys by name (C2, doc/stack/mac.org "Configuration"): set,
 * read back, refused out of range or unknown, every key listed once; the
 * checks between keys (E1: routers per parent within children per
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
	/* Fixed (C2): no keys. */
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
	/* The join: join.window_s .. join.attempts: join.search_s; the
	 * key change (K2): rekey.*; the airtime profiles: the 4 alloc keys
	 * went; fixed (C2): radio.mcs, rach.length_slots and security.mode
	 * went; the mesh (E1): mesh.*, 4:
	 * mesh.scan_interval_s, move_gain, move_after_s, 3:
	 * mesh.source_routing, sr_validity_s, 2: mesh.channel_lead_s, 1.
	 * Then the
	 * registered profiles' tunable fields: default's 3, and those of
	 * profiles other tests registered before. */
	zassert_equal(n - air, 44);
	zassert_true(air >= 3, "%u", air);
}

ZTEST_SUITE(mac_cfg_keys, NULL, NULL, NULL, NULL, NULL);
