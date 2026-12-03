// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * The runtime keys described (plan 4.10b, onrp_mac_cfg_key_range()):
 * every key but "version" has a safe range or a code table, every
 * default of the settings lies in it, and an airtime policy's tunable
 * field has its field's range — what the gateway reports to the cloud.
 */

#include <errno.h>
#include <string.h>

#include <zephyr/ztest.h>

#include <onrp/mac/codes.h>

#include "scenario.h"

ZTEST(mac_cfg_info, test_every_key)
{
	struct onrp_mac_cfg c;
	struct onrp_mac_cfg_key_range r;
	const char *k;
	int32_t v;
	unsigned int n = 0;

	onrp_mac_cfg_defaults(&c);
	for (unsigned int i = 0; (k = onrp_mac_cfg_key_name(i)) != NULL; i++) {
		if (strcmp(k, "version") == 0) {
			zassert_equal(onrp_mac_cfg_key_range(k, &r), -ENOENT);
			continue;
		}
		zassert_ok(onrp_mac_cfg_key_range(k, &r), "%s", k);
		zassert_ok(onrp_mac_cfg_key_get(&c, k, &v), "%s", k);
		zassert_true(v >= r.min && v <= r.max, "%s = %d out of %d..%d", k, v, r.min, r.max);
		if (r.codes != ONRP_MAC_CODE_COUNT) {
			zassert_true(onrp_mac_code_find((enum onrp_mac_code)r.codes, v) >= 0, "%s", k);
		}
		n++;
	}
	zassert_true(n >= 29, "%u", n);
}

ZTEST(mac_cfg_info, test_examples)
{
	struct onrp_mac_cfg_key_range r;

	zassert_ok(onrp_mac_cfg_key_range("radio.tx_power_dbm", &r));
	zassert_true(r.min == 0 && r.max == 23 && r.codes == ONRP_MAC_CODE_COUNT);
	zassert_ok(onrp_mac_cfg_key_range("beacon.cluster_period_ms", &r));
	zassert_equal(r.codes, ONRP_MAC_CODE_CB_PERIOD_MS);
	zassert_true(r.min == 10 && r.max == 32000, "%d..%d", r.min, r.max);
	zassert_ok(onrp_mac_cfg_key_range("airtime.default.repetition", &r));
	zassert_true(r.min == 0 && r.max == 255);
	zassert_equal(onrp_mac_cfg_key_range("airtime.default.length", &r), -ENOENT, "code only");
	zassert_equal(onrp_mac_cfg_key_range("radio.mcs", &r), -ENOENT, "fixed");
	zassert_equal(onrp_mac_cfg_key_range(NULL, &r), -EINVAL);
}

ZTEST_SUITE(mac_cfg_info, NULL, NULL, NULL, NULL, NULL);
