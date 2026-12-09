// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * Airtime profiles (plan 4.7): their tunable fields in the configuration
 * (C2) — the values set, by profile number and field; a link from a profile
 * and those values; set by numbers (the configuration's MacConfig), and
 * by name for people (the shell). The registry: cfg_airtime.c.
 * Plain C, no MAC.
 */

#include <errno.h>
#include <string.h>

#include <onrp/mac/airtime.h>
#include <onrp/mac/config.h>

#include "airtime_priv.h"

void onrp_mac_cfg_airtime_link(const struct onrp_mac_cfg *c, const struct onrp_airtime_profile *p,
			       struct onrp_airtime_link *out)
{
	*out = p->link;
	for (unsigned int i = 0; i < ONRP_AIRTIME_FIELDS; i++) {
		if ((p->tunable & (1U << i)) == 0) {
			continue;
		}
		for (unsigned int k = 0; c != NULL && k < c->airtime.n; k++) {
			if (c->airtime.kv[k].profile == p->id && c->airtime.kv[k].field == (1U << i)) {
				mac_airtime_field_set(out, i, c->airtime.kv[k].value);
			}
		}
	}
}

int mac_cfg_airtime_set(struct onrp_mac_cfg *c, uint8_t profile, uint8_t field, int32_t value)
{
	const struct onrp_airtime_profile *p = onrp_airtime_profile_by_id(profile);
	int32_t lo, hi;

	if (p == NULL || (p->tunable & field) == 0 ||
	    onrp_airtime_field_range(field, &lo, &hi) != 0) {
		return -ENOENT;
	}
	if (value < lo || value > hi) {
		return -ERANGE;
	}
	for (unsigned int i = 0; i < c->airtime.n; i++) {
		if (c->airtime.kv[i].profile == profile && c->airtime.kv[i].field == field) {
			c->airtime.kv[i].value = value;
			return 0;
		}
	}
	if (c->airtime.n >= ONRP_MAC_AIRTIME_KV_MAX) {
		return -ENOSPC;
	}
	c->airtime.kv[c->airtime.n].profile = profile;
	c->airtime.kv[c->airtime.n].field = field;
	c->airtime.kv[c->airtime.n].value = value;
	c->airtime.n++;
	return 0;
}

/* "airtime.<profile>.<field>" to the profile and the field's index. */
static const struct onrp_airtime_profile *parse(const char *key, unsigned int *field)
{
	char name[ONRP_AIRTIME_NAME_MAX + 1];
	const char *s, *dot;
	size_t n;
	int f;

	if (strncmp(key, "airtime.", 8) != 0) {
		return NULL;
	}
	s = key + 8;
	dot = strchr(s, '.');
	n = dot != NULL ? (size_t)(dot - s) : 0U;
	if (n == 0U || n > ONRP_AIRTIME_NAME_MAX) {
		return NULL;
	}
	memcpy(name, s, n);
	name[n] = '\0';
	f = mac_airtime_field_by_name(dot + 1);
	if (f < 0) {
		return NULL;
	}
	*field = (unsigned int)f;
	return onrp_airtime_profile_find(name);
}

int mac_cfg_airtime_key_set(struct onrp_mac_cfg *c, const char *key, int32_t value)
{
	unsigned int f;
	const struct onrp_airtime_profile *p = parse(key, &f);

	return p == NULL ? -ENOENT : mac_cfg_airtime_set(c, p->id, (uint8_t)(1U << f), value);
}

int mac_cfg_airtime_key_get(const struct onrp_mac_cfg *c, const char *key, int32_t *value)
{
	unsigned int f;
	const struct onrp_airtime_profile *p = parse(key, &f);
	struct onrp_airtime_link l;

	if (p == NULL || (p->tunable & (1U << f)) == 0) {
		return -ENOENT;
	}
	onrp_mac_cfg_airtime_link(c, p, &l);
	*value = mac_airtime_field_value(&l, f);
	return 0;
}

const char *mac_cfg_airtime_key_name(unsigned int i)
{
	static char buf[ONRP_AIRTIME_KEY_MAX + 1];

	const struct onrp_airtime_profile *p;

	for (unsigned int k = 0; (p = onrp_airtime_profile_at(k)) != NULL; k++) {
		for (unsigned int f = 0; f < ONRP_AIRTIME_FIELDS; f++) {
			if ((p->tunable & (1U << f)) == 0 || i-- != 0) {
				continue;
			}
			return onrp_airtime_key(p, 1U << f, buf, sizeof(buf)) < 0 ? NULL : buf;
		}
	}
	return NULL;
}
