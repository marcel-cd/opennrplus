// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The check of a configuration (rule C2, onrp_mac_cfg_validate()): values
 * that leave a cell no free frame or a node no way in are refused, alone
 * and in combination, with the reason named; the values next to them are
 * taken (src/mac/config/cfg_ranges.h says why each).
 */

#include <errno.h>
#include <string.h>

#include <zephyr/ztest.h>

#include <onrp/mac/config.h>

/* The defaults with one key set; 0 or -EINVAL, the reason in *why. */
static int with(const char *key, int32_t value, const char **why)
{
	struct onrp_mac_cfg c;

	onrp_mac_cfg_defaults(&c);
	zassert_ok(onrp_mac_cfg_key_set(&c, key, value), "%s", key);
	*why = "";
	return onrp_mac_cfg_validate(&c, why);
}

static void refused(const char *key, int32_t value, const char *word)
{
	const char *why = NULL;
	int err = with(key, value, &why);

	zassert_equal(err, -EINVAL, "%s = %d", key, (int)value);
	zassert_not_null(why);
	zassert_not_null(strstr(why, word), "%s = %d: \"%s\"", key, (int)value, why);
}

static void taken(const char *key, int32_t value)
{
	const char *why = NULL;
	int err = with(key, value, &why);

	zassert_ok(err, "%s = %d: %s", key, (int)value, why != NULL ? why : "");
	zassert_is_null(why);
}

ZTEST(mac_cfg, test_defaults_taken)
{
	struct onrp_mac_cfg c;
	const char *why = "";

	onrp_mac_cfg_defaults(&c);
	zassert_ok(onrp_mac_cfg_validate(&c, &why));
	zassert_is_null(why);
}

/* A Cluster Beacon in every frame leaves none for a measurement; a
 * Network Beacon every 50 ms leaves a Beacon Nonce 150 ms. */
ZTEST(mac_cfg, test_beacon_periods)
{
	refused("beacon.cluster_period_ms", 10, "beacon.cluster_period_ms");
	taken("beacon.cluster_period_ms", 50);
	taken("beacon.cluster_period_ms", 100);
	taken("beacon.cluster_period_ms", 32000);
	refused("beacon.network_period_ms", 50, "beacon.network_period_ms");
	taken("beacon.network_period_ms", 100);
	taken("beacon.network_period_ms", 4000);
	/* Not in Table 6.4.2.2-1 at all: as before. */
	refused("beacon.cluster_period_ms", 20, "no Cluster Beacon period code");
	refused("beacon.network_period_ms", 10, "no Network Beacon period code");
}

/* The door in every frame, or in every second one: no frame is left that
 * is neither a door frame nor the frame its answers go in. */
ZTEST(mac_cfg, test_door_period)
{
	refused("rach.every_frames", 0, "rach.every_frames");
	refused("rach.every_frames", 1, "rach.every_frames");
	refused("rach.every_frames", 2, "rach.every_frames");
	taken("rach.every_frames", 5);
	taken("rach.every_frames", 10);
	taken("rach.every_frames", 255);
}

/* With routers, a combination: the door's period a multiple of 5 frames.
 * Without routers every period from 3 on is taken. */
ZTEST(mac_cfg, test_door_period_with_routers)
{
	static const uint8_t off_grid[] = {3, 4, 6, 7, 8, 9, 11, 12, 16, 254};
	static const uint8_t on_grid[] = {5, 10, 15, 20, 25, 50, 100, 250, 255};
	struct onrp_mac_cfg c;
	const char *why = "";

	for (size_t i = 0; i < ARRAY_SIZE(off_grid); i++) {
		onrp_mac_cfg_defaults(&c);
		zassert_true(c.mesh.routers_per_parent > 0, "the default: a network with routers");
		c.rach.every_frames = off_grid[i];
		why = NULL;
		zassert_equal(onrp_mac_cfg_validate(&c, &why), -EINVAL, "%u", off_grid[i]);
		zassert_not_null(strstr(why, "multiple of 5"), "%u: \"%s\"", off_grid[i], why);
		/* The same period in a network without routers. */
		c.mesh.routers_per_parent = 0;
		zassert_ok(onrp_mac_cfg_validate(&c, NULL), "%u without routers", off_grid[i]);
	}
	for (size_t i = 0; i < ARRAY_SIZE(on_grid); i++) {
		onrp_mac_cfg_defaults(&c);
		c.rach.every_frames = on_grid[i];
		zassert_ok(onrp_mac_cfg_validate(&c, NULL), "%u with routers", on_grid[i]);
		c.mesh.routers_per_parent = 0;
		zassert_ok(onrp_mac_cfg_validate(&c, NULL), "%u without routers", on_grid[i]);
	}
	/* 1 and 2 never, with routers or without. */
	onrp_mac_cfg_defaults(&c);
	c.mesh.routers_per_parent = 0;
	c.rach.every_frames = 2;
	zassert_equal(onrp_mac_cfg_validate(&c, NULL), -EINVAL);
}

/* A slot every frame is a setting a cell without routers runs with (a
 * node that sends in every frame): taken. What a node with such a slot
 * does when it is asked to route: tests/sim, test_quiet_scan.c. */
ZTEST(mac_cfg, test_slot_every_frame_taken)
{
	taken("airtime.default.repetition", 1);
	taken("airtime.default.repetition", 0);
	taken("airtime.default.repetition", 255);
}

ZTEST_SUITE(mac_cfg, NULL, NULL, NULL, NULL, NULL);
