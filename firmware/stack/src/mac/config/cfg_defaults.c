// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC network configuration (C2): the initial values and the check of a
 * configuration. The initial values are the settings file's
 * (firmware/conf/, through Kconfig.conf, where the defaults are); the
 * safe ranges are cfg_ranges.h's; the field codings TS 103 636-4's.
 */

#include <errno.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include <onrp/mac/assoc.h>
#include <onrp/mac/codes.h>
#include <onrp/mac/config.h>

#include "cfg_ranges.h"

void onrp_mac_cfg_defaults(struct onrp_mac_cfg *c)
{
	memset(c, 0, sizeof(*c));
	c->format = ONRP_MAC_CFG_FORMAT;
	c->version = 0;
	c->beacon.cluster_period_ms = CONFIG_ONRP_CFG_BEACON_CLUSTER_PERIOD_MS;
	c->beacon.network_period_ms = CONFIG_ONRP_CFG_BEACON_NETWORK_PERIOD_MS;
	c->beacon.network_channel = CONFIG_ONRP_CFG_BEACON_NETWORK_CHANNEL;
	c->beacon.count_to_trigger = CONFIG_ONRP_CFG_BEACON_COUNT_TO_TRIGGER;
	c->beacon.rel_quality_db = CONFIG_ONRP_CFG_BEACON_REL_QUALITY_DB;
	c->beacon.min_quality_db = CONFIG_ONRP_CFG_BEACON_MIN_QUALITY_DB;
	c->assoc.reject_time_s = CONFIG_ONRP_CFG_ASSOC_REJECT_TIME_S;
	c->keepalive.ul_period_s = CONFIG_ONRP_CFG_KEEPALIVE_UL_PERIOD_S;
	c->mesh.sr_validity_s = CONFIG_ONRP_CFG_MESH_SR_VALIDITY_S;
#define INIT(sym, field, lo, hi) c->field = CONFIG_ONRP_CFG_##sym;
	ONRP_CFG_RANGES(INIT)
#undef INIT
}

/* NULL if fine, else the reason. */
static const char *check(const struct onrp_mac_cfg *c)
{
	if (c->format != ONRP_MAC_CFG_FORMAT) {
		return "unknown configuration format";
	}
	/* Both periods must have a code (Table 6.4.2.2-1). */
	if (onrp_mac_cb_period_code(c->beacon.cluster_period_ms) < 0) {
		return "beacon.cluster_period_ms has no Cluster Beacon period code";
	}
	if (onrp_mac_nb_period_code(c->beacon.network_period_ms) < 0) {
		return "beacon.network_period_ms has no Network Beacon period code";
	}
	/* ... and leave frames without a beacon, and a Beacon Nonce its
	 * time (cfg_ranges.h). */
	if (c->beacon.cluster_period_ms < ONRP_CFG_CB_PERIOD_MIN_MS) {
		return "beacon.cluster_period_ms below 50: every frame would carry a beacon";
	}
	if (c->beacon.network_period_ms < ONRP_CFG_NB_PERIOD_MIN_MS) {
		return "beacon.network_period_ms below 100: a Beacon Nonce would count too short";
	}
	/* Table 6.4.2.3-1: countToTrigger 1..8, 16, … 256 times; RelQuality
	 * and MinQuality 0, 3, 6, 9 dB. */
	if (onrp_mac_code_find(ONRP_MAC_CODE_COUNT_TO_TRIGGER, c->beacon.count_to_trigger) < 0) {
		return "beacon.count_to_trigger has no countToTrigger code";
	}
	if (onrp_mac_code_find(ONRP_MAC_CODE_QUALITY_DB, c->beacon.rel_quality_db) < 0 ||
	    onrp_mac_code_find(ONRP_MAC_CODE_QUALITY_DB, c->beacon.min_quality_db) < 0) {
		return "beacon.rel_quality_db / min_quality_db must be 0, 3, 6 or 9";
	}
	/* Table 6.4.2.5-2: rejectTime 0, 5, 10, 30, 60, 120, 180, 300, 600 s;
	 * ULPeriod must have a code (Table 6.4.3.18-1). */
	if (onrp_mac_code_find(ONRP_MAC_CODE_REJECT_TIMER_S, c->assoc.reject_time_s) < 0) {
		return "assoc.reject_time_s has no Reject Timer code";
	}
	if (onrp_mac_code_find(ONRP_MAC_CODE_UL_PERIOD_S, c->keepalive.ul_period_s) < 0) {
		return "keepalive.ul_period_s has no ULPeriod code";
	}
	if (onrp_mac_code_find(ONRP_MAC_CODE_SR_VALIDITY_S, (int32_t)c->mesh.sr_validity_s) < 0) {
		return "mesh.sr_validity_s is no value of Table 6.4.3.16-1";
	}
	/* The safe ranges (cfg_ranges.h). */
#define RANGE(sym, field, lo, hi)                                                                  \
	if ((int32_t)c->field < (int32_t)(lo) || (int32_t)c->field > (int32_t)(hi)) {              \
		return #field " out of its safe range " #lo ".." #hi;                              \
	}
	ONRP_CFG_RANGES(RANGE)
#undef RANGE
	/* Routers are children too (rule E1). */
	if (c->mesh.routers_per_parent > c->assoc.max_children) {
		return "mesh.routers_per_parent above assoc.max_children";
	}
	/* A router's door needs a frame phase free of its PT's slot and of
	 * its parent's Cluster Beacon (cfg_ranges.h). */
	if (c->mesh.routers_per_parent != 0 && c->rach.every_frames % ONRP_CFG_DOOR_GRID != 0) {
		return "rach.every_frames no multiple of 5 in a network with routers "
		       "(mesh.routers_per_parent)";
	}
	/* RACH IE (6.4.3.4): CW Min sig <= CW Max sig. */
	if (c->rach.cw_min_sig > c->rach.cw_max_sig) {
		return "rach.cw_min_sig above rach.cw_max_sig";
	}
	if (c->airtime.n > ONRP_MAC_AIRTIME_KV_MAX) {
		return "airtime: too many parameters set";
	}
	return NULL;
}

int onrp_mac_cfg_validate(const struct onrp_mac_cfg *c, const char **why)
{
	const char *w = c != NULL ? check(c) : "no configuration";

	if (why != NULL) {
		*why = w;
	}
	return w != NULL ? -EINVAL : 0;
}
