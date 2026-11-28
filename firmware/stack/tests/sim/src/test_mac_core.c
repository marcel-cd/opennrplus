// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core and its configuration (C2): defaults and validation, a new
 * configuration applied at runtime, stop, and the checks of init.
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
	zassert_equal(p.cb_period_code, ONRP_MAC_CB_PERIOD_2000MS);
	zassert_equal(p.nb_period_code, ONRP_MAC_NB_PERIOD_4000MS);
	zassert_equal(p.tx_power_code, 10);
	zassert_equal(p.mcs, 1);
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
	c.format = ONRP_MAC_CFG_FORMAT + 1;
	zassert_equal(onrp_mac_cfg_validate(&c, NULL), -EINVAL);
	zassert_equal(onrp_mac_cfg_validate(NULL, NULL), -EINVAL);
}

static void two_nodes(uint16_t period_ms)
{
	struct onrp_mac_cfg cfg;

	onrp_mac_cfg_defaults(&cfg);
	cfg.beacon.cluster_period_ms = period_ms;
	world_init(&w, 5, 0);
	int a = node_at(&w, 0, 0);
	int b = node_at(&w, 10, 0);

	mac_node(&w, b, &pt, ONRP_MAC_ROLE_PT, 0x201, &cfg, &pt_log);
	mac_node(&w, a, &ft, ONRP_MAC_ROLE_FT, 0x101, &cfg, &ft_log);
}

ZTEST(mac_core, test_config_at_runtime)
{
	struct onrp_mac_cfg cfg;

	two_nodes(100);
	onrp_sim_run_for(&w, MS(1000));
	zassert_equal(pt_log.rx, 10);

	/* C2: a new configuration applies without a restart. */
	onrp_mac_cfg_defaults(&cfg);
	cfg.version = 2;
	cfg.beacon.cluster_period_ms = 500;
	zassert_ok(onrp_mac_config_set(&ft, &cfg));
	cfg.beacon.cluster_period_ms = 777;
	zassert_equal(onrp_mac_config_set(&ft, &cfg), -EINVAL);

	onrp_sim_run_for(&w, MS(3000));
	/* One more at the old period (already planned), then every 500 ms. */
	zassert_within(pt_log.rx, 10 + 6, 1, "got %d", pt_log.rx);
	zassert_equal(pt_log.rx_pdu[12].stf_time - pt_log.rx_pdu[11].stf_time,
		      50ULL * ONRP_PHY_FRAME_TICKS);
}

ZTEST(mac_core, test_stop)
{
	two_nodes(100);
	onrp_sim_run_for(&w, MS(505));
	zassert_ok(onrp_mac_stop(&ft));
	zassert_equal(onrp_mac_stop(&ft), -EALREADY);

	int got = pt_log.rx;

	onrp_sim_run_for(&w, MS(1000));
	zassert_equal(pt_log.rx, got, "broadcasts after stop");
	zassert_ok(onrp_mac_stop(&pt));
	/* Restart: a new grid, broadcasts again. */
	zassert_ok(onrp_mac_start(&ft));
	zassert_ok(onrp_mac_start(&pt));
	onrp_sim_run_for(&w, MS(1000));
	zassert_true(pt_log.rx >= got + 9, "got %d", pt_log.rx);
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
