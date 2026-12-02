// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core and its configuration (C2): defaults and validation, stop and
 * restart, the checks of init. (A new configuration at runtime:
 * test_beacon.c.)
 */

#include <errno.h>

#include <zephyr/ztest.h>

#include <onrp/mac/codes.h>

#include "scenario.h"

static struct onrp_sim w;
static struct onrp_mac ft, pt;
static struct ind_log ft_log, pt_log;

ZTEST(mac_core, test_cfg_defaults_valid)
{
	struct onrp_mac_cfg c;
	struct onrp_mac_params p;
	const char *why = "x";

	onrp_mac_cfg_defaults(&c);
	zassert_ok(onrp_mac_cfg_validate(&c, &why));
	zassert_is_null(why);
	zassert_ok(onrp_mac_cfg_derive(&c, &p, NULL));
	/* doc/stack/mac.md, Configuration: 2000 ms = code 6, 4000 ms =
	 * code 6, 10 dBm = PLCF code 10, MCS1. */
	zassert_equal(p.cluster_period_frames, 200);
	zassert_equal(p.network_period_frames, 400);
	zassert_equal(p.cb_period_code, ONRP_MAC_CB_PERIOD_2000MS);
	zassert_equal(p.nb_period_code, ONRP_MAC_NB_PERIOD_4000MS);
	/* Table 6.4.2.3-1: 4 times = code 3, 3 dB = code 1. */
	zassert_equal(p.count_to_trigger_code, 3);
	zassert_equal(p.rel_quality_code, 1);
	zassert_equal(p.min_quality_code, 1);
	zassert_equal(p.carrier, 0, "radio.channel 0 = scan");
	zassert_equal(p.tx_power_code, 10);
	zassert_equal(p.mcs, 2, "MCS2 since 4.3c");
	zassert_equal(c.security.mode, 1);
	zassert_equal(c.alloc.repeat_frames_battery, 250);
}

ZTEST(mac_core, test_cfg_invalid)
{
	struct onrp_mac_cfg c;
	const char *why = NULL;

	onrp_mac_cfg_defaults(&c);
	c.beacon.cluster_period_ms = 1234; /* no code in Table 6.4.2.2-1 */
	zassert_equal(onrp_mac_cfg_validate(&c, &why), -EINVAL);
	zassert_not_null(why);

	onrp_mac_cfg_defaults(&c);
	c.radio.tx_power_dbm = 30;
	zassert_equal(onrp_mac_cfg_validate(&c, NULL), -EINVAL);

	onrp_mac_cfg_defaults(&c);
	c.radio.mcs = 5;
	zassert_equal(onrp_mac_cfg_validate(&c, NULL), -EINVAL);

	onrp_mac_cfg_defaults(&c);
	c.keepalive.ul_period_s = 11; /* no ULPeriod code */
	zassert_equal(onrp_mac_cfg_validate(&c, NULL), -EINVAL);

	onrp_mac_cfg_defaults(&c);
	c.beacon.min_quality_db = 4; /* 0, 3, 6, 9 only */
	zassert_equal(onrp_mac_cfg_validate(&c, NULL), -EINVAL);

	onrp_mac_cfg_defaults(&c);
	c.beacon.count_to_trigger = 9; /* 1..8, 16, 24, … */
	zassert_equal(onrp_mac_cfg_validate(&c, NULL), -EINVAL);

	onrp_mac_cfg_defaults(&c);
	c.format = ONRP_MAC_CFG_FORMAT + 1;
	zassert_equal(onrp_mac_cfg_validate(&c, NULL), -EINVAL);
	zassert_equal(onrp_mac_cfg_validate(NULL, NULL), -EINVAL);
}

ZTEST(mac_core, test_cfg_keys)
{
	struct onrp_mac_cfg c;
	int32_t v = 0;
	unsigned int n = 0;

	onrp_mac_cfg_defaults(&c);
	/* The names of doc/stack/mac.md, Configuration. */
	zassert_ok(onrp_mac_cfg_key_set(&c, "beacon.cluster_period_ms", 500));
	zassert_equal(c.beacon.cluster_period_ms, 500);
	zassert_ok(onrp_mac_cfg_key_set(&c, "radio.tx_power_dbm", -12));
	zassert_ok(onrp_mac_cfg_key_get(&c, "radio.tx_power_dbm", &v));
	zassert_equal(v, -12);
	zassert_ok(onrp_mac_cfg_key_get(&c, "alloc.repeat_frames.battery", &v));
	zassert_equal(v, 250);
	zassert_equal(onrp_mac_cfg_key_set(&c, "radio.mcs", 256), -ERANGE);
	zassert_equal(onrp_mac_cfg_key_set(&c, "radio.channel", -1), -ERANGE);
	zassert_equal(onrp_mac_cfg_key_set(&c, "radio.colour", 1), -ENOENT);
	zassert_ok(onrp_mac_cfg_validate(&c, NULL));
	while (onrp_mac_cfg_key_name(n) != NULL) {
		zassert_ok(onrp_mac_cfg_key_get(&c, onrp_mac_cfg_key_name(n), &v));
		n++;
	}
	zassert_equal(n, 37); /* 2.5 / 5.2: join.window_s .. join.attempts; 5.2c: join.search_s; 5.5: rekey.* */
}

static void two_nodes(uint16_t period_ms)
{
	struct onrp_mac_cfg cfg = cfg_on_carrier();

	cfg.beacon.cluster_period_ms = period_ms;
	world_init(&w, 5, 0);
	int a = node_at(&w, 0, 0);
	int b = node_at(&w, 10, 0);

	mac_node(&w, b, &pt, ONRP_MAC_ROLE_PT, 0x201, &cfg, &pt_log);
	mac_node(&w, a, &ft, ONRP_MAC_ROLE_FT, 0x101, &cfg, &ft_log);
}

ZTEST(mac_core, test_stop)
{
	struct onrp_mac_status st;

	two_nodes(100);
	onrp_sim_run_for(&w, MS(505));
	zassert_equal(pt_log.locked, 1);
	zassert_ok(onrp_mac_stop(&ft));
	zassert_equal(onrp_mac_stop(&ft), -EALREADY);
	zassert_ok(onrp_mac_status_get(&ft, &st));
	zassert_equal(st.state, ONRP_MAC_STATE_IDLE);

	int sent = ft_log.tx_done;
	int got = pt_log.rx;

	onrp_sim_run_for(&w, MS(1000));
	zassert_equal(ft_log.tx_done, sent, "beacons after stop");
	zassert_equal(pt_log.rx, got);
	/* loss.max_missed (3) Cluster Beacons missed: searching again. */
	zassert_equal(pt_log.lost, 1);
	zassert_ok(onrp_mac_stop(&pt));
	/* Restart: a new grid, beacons again, the PT syncs again. */
	zassert_ok(onrp_mac_start(&ft));
	zassert_ok(onrp_mac_start(&pt));
	onrp_sim_run_for(&w, MS(1000));
	zassert_true(ft_log.tx_done >= sent + 10, "sent %d", ft_log.tx_done);
	zassert_equal(pt_log.locked, 2);
	zassert_equal(onrp_mac_start(&ft), -EALREADY);
}

ZTEST(mac_core, test_init_checks)
{
	struct onrp_mac m;
	const struct onrp_mac_env bad = {0};

	world_init(&w, 1, 0);
	(void)node_at(&w, 0, 0);
	zassert_equal(onrp_mac_init(&m, &bad, ONRP_MAC_ROLE_FT, 0x101, NULL), -EINVAL);

	const struct onrp_sim_mac_cfg mc = {
		.role = ONRP_MAC_ROLE_FT,
		.long_id = ONRP_MAC_LONG_ID_BROADCAST, /* 4.2.3.2: not a device */
		.phy = test_phy_cfg(),
	};

	zassert_equal(onrp_sim_mac_attach(&w, 0, &m, &mc), -EINVAL);
}

ZTEST_SUITE(mac_core, NULL, NULL, NULL, NULL, NULL);
