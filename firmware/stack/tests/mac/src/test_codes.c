// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* Code ↔ value tables (onrp/mac/codes.h). */

#include "util.h"

static int32_t val(enum onrp_mac_code t, uint8_t code)
{
	int32_t v = 0x7FFFFFFF;

	zassert_equal(onrp_mac_code_value(t, code, &v), 0, "table %d code %u", t, code);
	return v;
}

static void reserved(enum onrp_mac_code t, uint8_t code)
{
	int32_t v;

	zassert_equal(onrp_mac_code_value(t, code, &v), -EINVAL, "table %d code %u", t, code);
}

ZTEST(mac_codes, test_beacon_periods)
{
	/* doc/stack/mac.org: Cluster Beacon 2000 ms and Network Beacon
	 * 4000 ms are code 6 each. */
	zassert_equal(onrp_mac_cb_period_code(2000), ONRP_MAC_CB_PERIOD_2000MS);
	zassert_equal(onrp_mac_cb_period_code(2000), 6);
	zassert_equal(onrp_mac_nb_period_code(4000), 6);
	zassert_equal(onrp_mac_cb_period_ms(0), 10);
	zassert_equal(onrp_mac_cb_period_ms(10), 32000);
	zassert_equal(onrp_mac_cb_period_ms(11), -EINVAL);
	zassert_equal(onrp_mac_nb_period_ms(6), 4000);
	zassert_equal(onrp_mac_nb_period_ms(7), -EINVAL);
	zassert_equal(onrp_mac_cb_period_code(3000), -EINVAL);
}

ZTEST(mac_codes, test_tables)
{
	zassert_equal(val(ONRP_MAC_CODE_COUNT_TO_TRIGGER, 15), 256);
	zassert_equal(val(ONRP_MAC_CODE_QUALITY_DB, 3), 9);
	zassert_equal(val(ONRP_MAC_CODE_HARQ_RETX_DELAY_US, 0), 105);
	zassert_equal(val(ONRP_MAC_CODE_HARQ_RETX_DELAY_US, 30), 500000);
	reserved(ONRP_MAC_CODE_HARQ_RETX_DELAY_US, 31);
	zassert_equal(val(ONRP_MAC_CODE_REJECT_TIMER_S, 8), 600);
	reserved(ONRP_MAC_CODE_REJECT_TIMER_S, 9);
	reserved(ONRP_MAC_CODE_SCHED_RES_FAILURE_MS, 1);
	zassert_equal(val(ONRP_MAC_CODE_SCHED_RES_FAILURE_MS, 2), 20);
	zassert_equal(val(ONRP_MAC_CODE_SCHED_RES_FAILURE_MS, 11), 5000);
	reserved(ONRP_MAC_CODE_SCHED_RES_FAILURE_MS, 12);
	zassert_equal(val(ONRP_MAC_CODE_DL_DATA_RX_MS, 5), 80);
	reserved(ONRP_MAC_CODE_DL_DATA_RX_MS, 6);
	zassert_equal(val(ONRP_MAC_CODE_UL_PERIOD_S, 0), 10);
	zassert_equal(val(ONRP_MAC_CODE_UL_PERIOD_S, 11), 172800);
	reserved(ONRP_MAC_CODE_UL_PERIOD_S, 12);
	zassert_equal(val(ONRP_MAC_CODE_RD_STATUS_DURATION_MS, 11), -1);
	reserved(ONRP_MAC_CODE_CLUSTER_TX_POWER_DBM, 3);
	zassert_equal(val(ONRP_MAC_CODE_CLUSTER_TX_POWER_DBM, 4), -12);
	zassert_equal(val(ONRP_MAC_CODE_CLUSTER_TX_POWER_DBM, 10), 10);
	zassert_equal(val(ONRP_MAC_CODE_CLUSTER_TX_POWER_DBM, 15), 23);
	zassert_equal(onrp_mac_code_find(ONRP_MAC_CODE_UL_PERIOD_S, 48), 2);
	zassert_equal(onrp_mac_code_find(ONRP_MAC_CODE_SCHED_RES_FAILURE_MS, 3000), 9);
	zassert_equal(onrp_mac_code_find(ONRP_MAC_CODE_UL_PERIOD_S, 11), -EINVAL);
	reserved(ONRP_MAC_CODE_COUNT, 0);
}

ZTEST_SUITE(mac_codes, NULL, NULL, NULL, NULL, NULL);
