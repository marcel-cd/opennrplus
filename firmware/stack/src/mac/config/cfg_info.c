// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * What each runtime key may hold (plan 4.10b, <onrp/mac/config.h>): its
 * safe range (cfg_ranges.h) or the values of its TS 103 636-4 code
 * table, and for an airtime policy's field its range — for the gateway's
 * report to the cloud, which keeps no copy (doc/stack/settings.org).
 * Plain C.
 */

#include <errno.h>
#include <stdbool.h>
#include <string.h>

#include <onrp/mac/airtime.h>
#include <onrp/mac/codes.h>
#include <onrp/mac/config.h>

#include "cfg_ranges.h"

static const struct {
	const char *name;
	int32_t min, max;
	uint8_t codes; /* enum onrp_mac_code; ONRP_MAC_CODE_COUNT: a range */
} info[] = {
#define RANGE(sym, field, lo, hi) {#field, (int32_t)(lo), (int32_t)(hi), ONRP_MAC_CODE_COUNT},
	ONRP_CFG_RANGES(RANGE)
#undef RANGE
	{"beacon.cluster_period_ms", 0, 0, ONRP_MAC_CODE_CB_PERIOD_MS},
	{"beacon.network_period_ms", 0, 0, ONRP_MAC_CODE_NB_PERIOD_MS},
	{"beacon.count_to_trigger", 0, 0, ONRP_MAC_CODE_COUNT_TO_TRIGGER},
	{"beacon.rel_quality_db", 0, 0, ONRP_MAC_CODE_QUALITY_DB},
	{"beacon.min_quality_db", 0, 0, ONRP_MAC_CODE_QUALITY_DB},
	{"assoc.reject_time_s", 0, 0, ONRP_MAC_CODE_REJECT_TIMER_S},
	{"keepalive.ul_period_s", 0, 0, ONRP_MAC_CODE_UL_PERIOD_S},
	{"mesh.sr_validity_s", 0, 0, ONRP_MAC_CODE_SR_VALIDITY_S},
};

/* The lowest and highest value of a code table. */
static void code_span(uint8_t table, int32_t *lo, int32_t *hi)
{
	int32_t v;
	bool any = false;

	for (unsigned int code = 0; code < 64U; code++) {
		if (onrp_mac_code_value((enum onrp_mac_code)table, (uint8_t)code, &v) != 0) {
			continue;
		}
		*lo = any && *lo < v ? *lo : v;
		*hi = any && *hi > v ? *hi : v;
		any = true;
	}
}

static int airtime_range(const char *key, struct onrp_mac_cfg_key_range *r)
{
	const char *f = strrchr(key, '.');

	for (unsigned int i = 0; f != NULL && i < ONRP_AIRTIME_FIELDS; i++) {
		const char *name = onrp_airtime_field_name(1U << i);

		if (name != NULL && strcmp(f + 1, name) == 0) {
			r->codes = ONRP_MAC_CODE_COUNT;
			return onrp_airtime_field_range(1U << i, &r->min, &r->max);
		}
	}
	return -ENOENT;
}

int onrp_mac_cfg_key_range(const char *key, struct onrp_mac_cfg_key_range *r)
{
	int32_t v;

	if (key == NULL || r == NULL) {
		return -EINVAL;
	}
	if (strncmp(key, "airtime.", 8) == 0) {
		/* Only a registered policy's tunable field is a key. */
		struct onrp_mac_cfg c;

		onrp_mac_cfg_defaults(&c);
		return onrp_mac_cfg_key_get(&c, key, &v) != 0 ? -ENOENT : airtime_range(key, r);
	}
	for (size_t i = 0; i < sizeof(info) / sizeof(info[0]); i++) {
		if (strcmp(info[i].name, key) != 0) {
			continue;
		}
		r->min = info[i].min;
		r->max = info[i].max;
		r->codes = info[i].codes;
		if (r->codes != ONRP_MAC_CODE_COUNT) {
			code_span(r->codes, &r->min, &r->max);
		}
		return 0;
	}
	return -ENOENT;
}
