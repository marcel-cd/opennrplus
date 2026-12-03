// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * Airtime policies (plan 4.7, <onrp/mac/airtime.h>): the registry, the
 * app's selector and the policies' fields in the configuration (C2):
 * "airtime.<policy>.<field>", kept by the key's hash (FNV-1a, 32 bits).
 * Plain C, no MAC.
 */

#include <errno.h>
#include <stdio.h>
#include <string.h>

#include <onrp/mac/airtime.h>
#include <onrp/mac/config.h>

#include "airtime_priv.h"

const struct onrp_airtime_policy onrp_airtime_default = {
	.name = "default",
	.label = "Default",
	.link = {.repetition = 100, .length = ONRP_AIRTIME_LENGTH_NETWORK, .listen_every = 1},
	.tunable = ONRP_AIRTIME_ALL,
};

static const struct onrp_airtime_policy *reg[ONRP_AIRTIME_POLICIES_MAX] = {&onrp_airtime_default};
static unsigned int n_reg = 1;
static onrp_airtime_selector_t user_sel;

static const char *const field_names[ONRP_AIRTIME_FIELDS] = {
	"repetition", "length", "listen_every", "always_listen",
};
/* Repetition 0: no allocation; the Resource Allocation's is 1..255 (6.4.3.3). */
static const int32_t field_min[ONRP_AIRTIME_FIELDS] = {0, ONRP_MAC_PART_MIN, 1, 0};
static const int32_t field_max[ONRP_AIRTIME_FIELDS] = {255, ONRP_MAC_PART_MAX, 255, 1};

static int ix(unsigned int field)
{
	for (unsigned int i = 0; i < ONRP_AIRTIME_FIELDS; i++) {
		if (field == (1U << i)) {
			return (int)i;
		}
	}
	return -1;
}

const char *onrp_airtime_field_name(unsigned int field)
{
	int i = ix(field);

	return i < 0 ? NULL : field_names[i];
}

int onrp_airtime_field_range(unsigned int field, int32_t *min, int32_t *max)
{
	int i = ix(field);

	if (i < 0) {
		return -EINVAL;
	}
	*min = field_min[i];
	*max = field_max[i];
	return 0;
}

int onrp_airtime_key(const struct onrp_airtime_policy *p, unsigned int field, char *buf,
		     size_t cap)
{
	int i = ix(field);
	int n;

	if (p == NULL || i < 0) {
		return -EINVAL;
	}
	n = snprintf(buf, cap, "airtime.%s.%s", p->name, field_names[i]);
	return n < 0 || (size_t)n >= cap ? -ENOSPC : n;
}

static uint32_t hash(const char *key)
{
	uint32_t h = 2166136261U;

	for (const char *s = key; *s != '\0'; s++) {
		h ^= (uint8_t)*s;
		h *= 16777619U;
	}
	return h;
}

static uint32_t key_hash(const struct onrp_airtime_policy *p, unsigned int i)
{
	char k[ONRP_AIRTIME_KEY_MAX + 1];

	(void)onrp_airtime_key(p, 1U << i, k, sizeof(k));
	return hash(k);
}

static int32_t field_value(const struct onrp_airtime_link *l, unsigned int i)
{
	const int32_t v[ONRP_AIRTIME_FIELDS] = {l->repetition, l->length, l->listen_every,
						l->always_listen};

	return v[i];
}

static void field_set(struct onrp_airtime_link *l, unsigned int i, int32_t v)
{
	switch (i) {
	case 0:
		l->repetition = (uint8_t)v;
		break;
	case 1:
		l->length = (uint8_t)v;
		break;
	case 2:
		l->listen_every = (uint8_t)v;
		break;
	default:
		l->always_listen = v != 0;
		break;
	}
}

/* The tunable field of a registered policy with that key hash. */
static const struct onrp_airtime_policy *by_hash(uint32_t h, unsigned int *field)
{
	for (unsigned int p = 0; p < n_reg; p++) {
		for (unsigned int i = 0; i < ONRP_AIRTIME_FIELDS; i++) {
			if ((reg[p]->tunable & (1U << i)) != 0 && key_hash(reg[p], i) == h) {
				*field = i;
				return reg[p];
			}
		}
	}
	return NULL;
}

static bool name_ok(const char *s, size_t max)
{
	size_t n = s != NULL ? strlen(s) : 0;

	if (n == 0 || n > max) {
		return false;
	}
	for (size_t i = 0; i < n; i++) {
		if (!((s[i] >= 'a' && s[i] <= 'z') || (s[i] >= '0' && s[i] <= '9') || s[i] == '_')) {
			return false;
		}
	}
	return true;
}

static bool policy_ok(const struct onrp_airtime_policy *p)
{
	unsigned int f;

	if (!name_ok(p->name, ONRP_AIRTIME_NAME_MAX) || p->label == NULL ||
	    strlen(p->label) > ONRP_AIRTIME_LABEL_MAX || (p->tunable & ~ONRP_AIRTIME_ALL) != 0 ||
	    onrp_airtime_policy_find(p->name) != NULL) {
		return false;
	}
	for (unsigned int i = 0; i < ONRP_AIRTIME_FIELDS; i++) {
		int32_t v = field_value(&p->link, i);

		if (i == 1U && v == (int32_t)ONRP_AIRTIME_LENGTH_NETWORK) {
			continue; /* the network's length */
		}
		if (v < field_min[i] || v > field_max[i] ||
		    ((p->tunable & (1U << i)) != 0 && by_hash(key_hash(p, i), &f) != NULL)) {
			return false;
		}
	}
	return true;
}

int onrp_airtime_policy_register(const struct onrp_airtime_policy *p)
{
	if (p == NULL) {
		return -EINVAL;
	}
	for (unsigned int i = 0; i < n_reg; i++) {
		if (reg[i] == p) {
			return 0;
		}
	}
	if (!policy_ok(p)) {
		return -EINVAL;
	}
	if (n_reg >= ONRP_AIRTIME_POLICIES_MAX) {
		return -ENOSPC;
	}
	reg[n_reg++] = p;
	return 0;
}

const struct onrp_airtime_policy *onrp_airtime_policy_find(const char *name)
{
	for (unsigned int i = 0; name != NULL && i < n_reg; i++) {
		if (strcmp(reg[i]->name, name) == 0) {
			return reg[i];
		}
	}
	return NULL;
}

const struct onrp_airtime_policy *onrp_airtime_policy_at(unsigned int i)
{
	return i < n_reg ? reg[i] : NULL;
}

void onrp_airtime_selector_set(onrp_airtime_selector_t sel)
{
	user_sel = sel;
}

const struct onrp_airtime_policy *onrp_airtime_select(const struct onrp_airtime_who *who)
{
	const struct onrp_airtime_policy *p = user_sel != NULL ? user_sel(who) : NULL;

	for (unsigned int i = 0; p != NULL && i < n_reg; i++) {
		if (reg[i] == p) {
			return p;
		}
	}
	return &onrp_airtime_default;
}

/* ---- The fields in the configuration ------------------------------------------- */

void onrp_mac_cfg_airtime_link(const struct onrp_mac_cfg *c, const struct onrp_airtime_policy *p,
			       struct onrp_airtime_link *out)
{
	*out = p->link;
	for (unsigned int i = 0; i < ONRP_AIRTIME_FIELDS; i++) {
		uint32_t h;

		if ((p->tunable & (1U << i)) == 0) {
			continue;
		}
		h = key_hash(p, i);
		for (unsigned int k = 0; c != NULL && k < c->airtime.n; k++) {
			if (c->airtime.kv[k].key == h) {
				field_set(out, i, c->airtime.kv[k].value);
			}
		}
	}
}

int mac_cfg_airtime_key_set(struct onrp_mac_cfg *c, const char *key, int32_t value)
{
	uint32_t h = hash(key);
	unsigned int f;

	if (by_hash(h, &f) == NULL) {
		return -ENOENT;
	}
	if (value < field_min[f] || value > field_max[f]) {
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
	const struct onrp_airtime_policy *p = by_hash(hash(key), &f);
	struct onrp_airtime_link l;

	if (p == NULL) {
		return -ENOENT;
	}
	onrp_mac_cfg_airtime_link(c, p, &l);
	*value = field_value(&l, f);
	return 0;
}

const char *mac_cfg_airtime_key_name(unsigned int i)
{
	static char buf[ONRP_AIRTIME_KEY_MAX + 1];

	for (unsigned int p = 0; p < n_reg; p++) {
		for (unsigned int f = 0; f < ONRP_AIRTIME_FIELDS; f++) {
			if ((reg[p]->tunable & (1U << f)) == 0) {
				continue;
			}
			if (i-- == 0) {
				return onrp_airtime_key(reg[p], 1U << f, buf, sizeof(buf)) < 0 ? NULL
												: buf;
			}
		}
	}
	return NULL;
}
