// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC network configuration (C2): the keys by name, so shells and the
 * delivery of a configuration (C1) name values as doc/stack/mac.org does.
 * One table: name, field offset and width; plain C. After it the keys of
 * the registered airtime profiles ("airtime.*", cfg_airtime.c).
 */

#include <errno.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include <onrp/mac/config.h>

#include "airtime_priv.h"

struct key {
	const char *name;
	uint16_t off;
	uint8_t size;   /* 1, 2 or 4 octets */
	bool is_signed;
};

#define F(field)        offsetof(struct onrp_mac_cfg, field)
#define W(field)        sizeof(((struct onrp_mac_cfg *)0)->field)
#define KEY(name, field) {name, F(field), W(field), false}
static const struct key keys[] = {
	KEY("version", version),
	KEY("beacon.cluster_period_ms", beacon.cluster_period_ms),
	KEY("beacon.network_period_ms", beacon.network_period_ms),
	KEY("beacon.network_channel", beacon.network_channel),
	KEY("beacon.count_to_trigger", beacon.count_to_trigger),
	KEY("beacon.rel_quality_db", beacon.rel_quality_db),
	KEY("beacon.min_quality_db", beacon.min_quality_db),
	KEY("rach.every_frames", rach.every_frames),
	KEY("rach.cw_min_sig", rach.cw_min_sig),
	KEY("rach.cw_max_sig", rach.cw_max_sig),
	KEY("assoc.max_children", assoc.max_children),
	KEY("mesh.routers_per_parent", mesh.routers_per_parent),
	KEY("mesh.router_max_cost", mesh.router_max_cost),
	KEY("mesh.cost", mesh.cost),
	KEY("mesh.router_idle_s", mesh.router_idle_s),
	KEY("mesh.channel_lead_s", mesh.channel_lead_s),
	KEY("mesh.orphan_hold_s", mesh.orphan_hold_s),
	KEY("mesh.search_pause_max_s", mesh.search_pause_max_s),
	KEY("mesh.scan_interval_s", mesh.scan_interval_s),
	KEY("mesh.move_gain", mesh.move_gain),
	KEY("mesh.move_after_s", mesh.move_after_s),
	KEY("mesh.source_routing", mesh.source_routing),
	KEY("mesh.sr_validity_s", mesh.sr_validity_s),
	KEY("assoc.reject_time_s", assoc.reject_time_s),
	KEY("join.max_pledges", join.max_pledges),
	KEY("join.pledge_time_s", join.pledge_time_s),
	KEY("join.window_s", join.window_s),
	KEY("join.session_s", join.session_s),
	KEY("join.retry_after_s", join.retry_after_s),
	KEY("join.reply_s", join.reply_s),
	KEY("join.attempts", join.attempts),
	KEY("join.search_s", join.search_s),
	KEY("rekey.retry_s", rekey.retry_s),
	KEY("rekey.switch_s", rekey.switch_s),
	KEY("rekey.grace_s", rekey.grace_s),
	KEY("keepalive.ul_period_s", keepalive.ul_period_s),
	KEY("keepalive.forget_after", keepalive.forget_after),
	{"radio.tx_power_dbm", F(radio.tx_power_dbm), W(radio.tx_power_dbm), true},
	KEY("radio.channel", radio.channel),
	KEY("harq.max_retx", harq.max_retx),
	KEY("t2.guard_us", t2.guard_us),
	KEY("t2.fallback_after", t2.fallback_after),
	KEY("loss.max_missed", loss.max_missed),
	KEY("loss.unanswered_after", loss.unanswered_after),
};

static const struct key *find(const char *name)
{
	if (name == NULL) {
		return NULL;
	}
	for (size_t i = 0; i < sizeof(keys) / sizeof(keys[0]); i++) {
		if (strcmp(keys[i].name, name) == 0) {
			return &keys[i];
		}
	}
	return NULL;
}

static bool airtime_key(const char *key)
{
	return key != NULL && strncmp(key, "airtime.", 8) == 0;
}

int onrp_mac_cfg_key_set(struct onrp_mac_cfg *c, const char *key, int32_t value)
{
	const struct key *k = find(key);

	if (c != NULL && airtime_key(key)) {
		return mac_cfg_airtime_key_set(c, key, value);
	}
	if (c == NULL || k == NULL) {
		return -ENOENT;
	}

	uint8_t *p = (uint8_t *)c + k->off;
	int64_t lo = k->is_signed ? -(1LL << (8 * k->size - 1)) : 0;
	int64_t hi = k->is_signed ? (1LL << (8 * k->size - 1)) - 1 : (1LL << (8 * k->size)) - 1;

	if (value < lo || value > hi) {
		return -ERANGE;
	}
	if (k->size == 1) {
		uint8_t v = (uint8_t)value;

		memcpy(p, &v, 1);
	} else if (k->size == 2) {
		uint16_t v = (uint16_t)value;

		memcpy(p, &v, 2);
	} else {
		uint32_t v = (uint32_t)value;

		memcpy(p, &v, 4);
	}
	return 0;
}

int onrp_mac_cfg_key_get(const struct onrp_mac_cfg *c, const char *key, int32_t *value)
{
	const struct key *k = find(key);

	if (c != NULL && value != NULL && airtime_key(key)) {
		return mac_cfg_airtime_key_get(c, key, value);
	}
	if (c == NULL || k == NULL || value == NULL) {
		return -ENOENT;
	}

	const uint8_t *p = (const uint8_t *)c + k->off;

	if (k->size == 1) {
		uint8_t v;

		memcpy(&v, p, 1);
		*value = k->is_signed ? (int32_t)(int8_t)v : (int32_t)v;
	} else if (k->size == 2) {
		uint16_t v;

		memcpy(&v, p, 2);
		*value = (int32_t)v;
	} else {
		uint32_t v;

		memcpy(&v, p, 4);
		*value = (int32_t)v;
	}
	return 0;
}

const char *onrp_mac_cfg_key_name(unsigned int i)
{
	size_t n = sizeof(keys) / sizeof(keys[0]);

	return i < n ? keys[i].name : mac_cfg_airtime_key_name(i - (unsigned int)n);
}
