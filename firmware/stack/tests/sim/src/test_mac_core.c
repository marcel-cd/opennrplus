// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core and its configuration (C2): defaults and validation, stop and
 * restart, the checks of init. (A new configuration at runtime:
 * test_beacon.c.)
 */

#include <errno.h>

#include <string.h>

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
	/* No airtime parameter set: every policy at its defaults (4.7). */
	zassert_equal(c.airtime.n, 0);
}

/* The fixed settings (plan 4.10): what fits together. */
ZTEST(mac_core, test_fixed_check)
{
	struct onrp_mac_fixed f = {.mcs = 3, .part_len = 4, .door = 8, .security = 1};
	const char *why = NULL;

	zassert_ok(onrp_mac_fixed_check(&f, &why), "the firmware's");
	zassert_is_null(why);
	f = (struct onrp_mac_fixed){.mcs = 1, .part_len = 2, .door = 4, .security = 0};
	zassert_ok(onrp_mac_fixed_check(&f, NULL), "the MAC tests'");
	f = (struct onrp_mac_fixed){.mcs = 4, .part_len = 4, .door = 8, .security = 1};
	zassert_equal(onrp_mac_fixed_check(&f, &why), -EINVAL, "MCS4, 4 subslots: 311 octets");
	zassert_not_null(why);
	f = (struct onrp_mac_fixed){.mcs = 4, .part_len = 3, .door = 6, .security = 1};
	zassert_ok(onrp_mac_fixed_check(&f, NULL), "MCS4, 3 subslots: 217 octets");
	f.door = 5;
	zassert_equal(onrp_mac_fixed_check(&f, NULL), -EINVAL, "a door of fewer than two parts");
	f = (struct onrp_mac_fixed){.mcs = 5, .part_len = 2, .door = 4, .security = 1};
	zassert_equal(onrp_mac_fixed_check(&f, NULL), -EINVAL, "MCS5");
	f = (struct onrp_mac_fixed){.mcs = 3, .part_len = 1, .door = 4, .security = 1};
	zassert_equal(onrp_mac_fixed_check(&f, NULL), -EINVAL, "1 subslot");
	f = (struct onrp_mac_fixed){.mcs = 3, .part_len = 4, .door = 8, .security = 2};
	zassert_equal(onrp_mac_fixed_check(&f, NULL), -EINVAL, "security 2");
	zassert_equal(onrp_mac_fixed_check(NULL, NULL), -EINVAL);
}

ZTEST(mac_core, test_cfg_airtime)
{
	static const struct onrp_airtime_policy mine = {
		.name = "mine",
		.label = "Mine",
		.link = {.repetition = 0, .length = 4, .listen_every = 1, .always_listen = true},
		.tunable = ONRP_AIRTIME_REPETITION | ONRP_AIRTIME_ALWAYS_LISTEN,
	};
	struct onrp_airtime_policy bad = mine;
	struct onrp_mac_cfg c;
	struct onrp_airtime_link l;
	char key[ONRP_AIRTIME_KEY_MAX + 1];
	int32_t v = 0, lo, hi;

	onrp_mac_cfg_defaults(&c);
	/* default: always there, every field but the length tunable (4.10). */
	zassert_equal_ptr(onrp_airtime_policy_at(0), &onrp_airtime_default);
	zassert_ok(onrp_mac_cfg_key_get(&c, "airtime.default.repetition", &v));
	zassert_equal(v, 100);
	zassert_ok(onrp_mac_cfg_key_get(&c, "airtime.default.always_listen", &v));
	zassert_equal(v, 0);
	zassert_equal(onrp_mac_cfg_key_get(&c, "airtime.default.length", &v), -ENOENT);
	/* The keys and ranges come from the fields. */
	zassert_equal(onrp_airtime_key(&mine, ONRP_AIRTIME_LENGTH, key, sizeof(key)), 19);
	zassert_str_equal(key, "airtime.mine.length");
	zassert_ok(onrp_airtime_field_range(ONRP_AIRTIME_REPETITION, &lo, &hi));
	zassert_true(lo == 0 && hi == 255);
	zassert_ok(onrp_airtime_field_range(ONRP_AIRTIME_LENGTH, &lo, &hi));
	zassert_true(lo == 2 && hi == 8);
	zassert_equal(onrp_airtime_field_range(3, &lo, &hi), -EINVAL, "not one field");
	/* An app's: its tunable fields only, in range. */
	zassert_ok(onrp_airtime_policy_register(&mine));
	zassert_ok(onrp_airtime_policy_register(&mine), "again: 0");
	zassert_ok(onrp_mac_cfg_key_set(&c, "airtime.mine.repetition", 6));
	zassert_equal(onrp_mac_cfg_key_set(&c, "airtime.mine.repetition", 300), -ERANGE);
	zassert_equal(onrp_mac_cfg_key_set(&c, "airtime.mine.length", 6), -ENOENT, "code only");
	zassert_equal(onrp_mac_cfg_key_set(&c, "airtime.mine.listen_every", 5), -ENOENT);
	zassert_equal(onrp_mac_cfg_key_set(&c, "airtime.nope.repetition", 3), -ENOENT);
	zassert_ok(onrp_mac_cfg_key_set(&c, "airtime.default.repetition", 50));
	zassert_equal(c.airtime.n, 2);
	onrp_mac_cfg_airtime_link(&c, &mine, &l);
	zassert_true(l.length == 4 && l.always_listen && l.repetition == 6);
	onrp_mac_cfg_airtime_link(&c, &onrp_airtime_default, &l);
	zassert_equal(l.repetition, 50);
	zassert_ok(onrp_mac_cfg_validate(&c, NULL));
	zassert_equal_ptr(onrp_airtime_policy_find("mine"), &mine);
	/* Bad: a name taken, a bad name, a long label, a value out of range. */
	zassert_equal(onrp_airtime_policy_register(&bad), -EINVAL, "name taken");
	bad.name = "Mine";
	zassert_equal(onrp_airtime_policy_register(&bad), -EINVAL, "upper case");
	bad.name = "mine2";
	bad.label = "a label longer than thirty-one characters";
	zassert_equal(onrp_airtime_policy_register(&bad), -EINVAL);
	bad.label = "Mine 2";
	bad.link.length = 1;
	zassert_equal(onrp_airtime_policy_register(&bad), -EINVAL, "length 1");
	bad.link.length = ONRP_AIRTIME_LENGTH_NETWORK;
	bad.tunable = ONRP_AIRTIME_LENGTH;
	zassert_equal(onrp_airtime_policy_register(&bad), -EINVAL, "a tunable length (4.10)");
	zassert_is_null(onrp_airtime_policy_find("mine2"));
	/* No selector, or one that gives NULL: default. */
	struct onrp_airtime_who w = {.power_const = true};

	onrp_airtime_selector_set(NULL);
	zassert_equal_ptr(onrp_airtime_select(&w), &onrp_airtime_default);
	onrp_airtime_selector_set(test_airtime_select);
	w.pledge = true;
	zassert_equal_ptr(onrp_airtime_select(&w), &onrp_airtime_default, "the app's: a pledge");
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

	/* Safe ranges (plan 4.10). */
	onrp_mac_cfg_defaults(&c);
	c.radio.tx_power_dbm = -10;
	zassert_equal(onrp_mac_cfg_validate(&c, NULL), -EINVAL);

	onrp_mac_cfg_defaults(&c);
	c.keepalive.forget_after = 2;
	zassert_equal(onrp_mac_cfg_validate(&c, NULL), -EINVAL);

	onrp_mac_cfg_defaults(&c);
	c.loss.max_missed = 1;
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
	unsigned int air = 0;

	while (onrp_mac_cfg_key_name(n) != NULL) {
		zassert_ok(onrp_mac_cfg_key_get(&c, onrp_mac_cfg_key_name(n), &v));
		air += strncmp(onrp_mac_cfg_key_name(n), "airtime.", 8) == 0;
		n++;
	}
	/* 2.5 / 5.2: join.window_s .. join.attempts; 5.2c: join.search_s;
	 * 5.5: rekey.*; 4.7: the 4 alloc keys went; 4.10: radio.mcs,
	 * rach.length_slots and security.mode went. Then the registered
	 * policies' tunable fields: default's 3, and those of policies other
	 * tests registered before. */
	zassert_equal(n - air, 30);
	zassert_true(air >= 3, "%u", air);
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

	/* Fixed settings that do not fit (4.10): refused. */
	struct onrp_sim_mac_cfg mf = mc;

	mf.long_id = 0x101;
	mf.fixed = (struct onrp_mac_fixed){.mcs = 4, .part_len = 4, .door = 8, .security = 1};
	zassert_equal(onrp_sim_mac_attach(&w, node_at(&w, 10, 0), &m, &mf), -EINVAL);
	mf.fixed.part_len = 3;
	zassert_ok(onrp_sim_mac_attach(&w, node_at(&w, 20, 0), &m, &mf));
}

ZTEST_SUITE(mac_core, NULL, NULL, NULL, NULL, NULL);
