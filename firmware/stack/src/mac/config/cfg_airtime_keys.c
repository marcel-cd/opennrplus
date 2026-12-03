// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * Airtime policies (plan 4.7): their tunable fields in the configuration
 * (C2) — the values set, kept by the key's hash; a link from a policy and
 * those values; set, get and list by name. The registry: cfg_airtime.c.
 * Plain C, no MAC.
 */

#include <errno.h>

#include <onrp/mac/airtime.h>
#include <onrp/mac/config.h>

#include "airtime_priv.h"

void onrp_mac_cfg_airtime_link(const struct onrp_mac_cfg *c, const struct onrp_airtime_policy *p,
			       struct onrp_airtime_link *out)
{
	*out = p->link;
	for (unsigned int i = 0; i < ONRP_AIRTIME_FIELDS; i++) {
		uint32_t h;

		if ((p->tunable & (1U << i)) == 0) {
			continue;
		}
		h = mac_airtime_key_hash(p, i);
		for (unsigned int k = 0; c != NULL && k < c->airtime.n; k++) {
			if (c->airtime.kv[k].key == h) {
				mac_airtime_field_set(out, i, c->airtime.kv[k].value);
			}
		}
	}
}

int mac_cfg_airtime_key_set(struct onrp_mac_cfg *c, const char *key, int32_t value)
{
	uint32_t h = mac_airtime_hash(key);
	unsigned int f;

	if (mac_airtime_by_hash(h, &f) == NULL) {
		return -ENOENT;
	}
	int32_t lo, hi;

	(void)onrp_airtime_field_range(1U << f, &lo, &hi);
	if (value < lo || value > hi) {
		return -ERANGE;
	}
	for (unsigned int i = 0; i < c->airtime.n; i++) {
		if (c->airtime.kv[i].key == h) {
			c->airtime.kv[i].value = value;
			return 0;
		}
	}
	if (c->airtime.n >= ONRP_MAC_AIRTIME_KV_MAX) {
		return -ENOSPC;
	}
	c->airtime.kv[c->airtime.n].key = h;
	c->airtime.kv[c->airtime.n].value = value;
	c->airtime.n++;
	return 0;
}

int mac_cfg_airtime_key_get(const struct onrp_mac_cfg *c, const char *key, int32_t *value)
{
	unsigned int f;
	const struct onrp_airtime_policy *p = mac_airtime_by_hash(mac_airtime_hash(key), &f);
	struct onrp_airtime_link l;

	if (p == NULL) {
		return -ENOENT;
	}
	onrp_mac_cfg_airtime_link(c, p, &l);
	*value = mac_airtime_field_value(&l, f);
	return 0;
}

const char *mac_cfg_airtime_key_name(unsigned int i)
{
	static char buf[ONRP_AIRTIME_KEY_MAX + 1];

	const struct onrp_airtime_policy *p;

	for (unsigned int k = 0; (p = onrp_airtime_policy_at(k)) != NULL; k++) {
		for (unsigned int f = 0; f < ONRP_AIRTIME_FIELDS; f++) {
			if ((p->tunable & (1U << f)) == 0 || i-- != 0) {
				continue;
			}
			return onrp_airtime_key(p, 1U << f, buf, sizeof(buf)) < 0 ? NULL : buf;
		}
	}
	return NULL;
}
