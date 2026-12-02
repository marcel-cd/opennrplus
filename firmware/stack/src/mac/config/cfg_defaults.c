// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC network configuration (C2): the firmware defaults and the check
 * of a configuration a node received. Defaults and ranges: doc/stack/
 * mac.md "Configuration"; the field codings are TS 103 636-4's.
 */

#include <errno.h>
#include <stddef.h>
#include <string.h>

#include <onrp/mac/assoc.h>
#include <onrp/mac/codes.h>
#include <onrp/mac/config.h>

void onrp_mac_cfg_defaults(struct onrp_mac_cfg *c)
{
	memset(c, 0, sizeof(*c));
	c->format = ONRP_MAC_CFG_FORMAT;
	c->version = 0;
	c->beacon.cluster_period_ms = 2000;
	c->beacon.network_period_ms = 4000;
	c->beacon.count_to_trigger = 4;
	c->beacon.rel_quality_db = 3;
	c->beacon.min_quality_db = 3;
	c->rach.every_frames = 10;
	c->rach.length_slots = 2;
	c->rach.cw_min_sig = 1;
	c->rach.cw_max_sig = 1;
	c->alloc.repeat_frames_battery = 250;
	c->alloc.listen_every_battery = 4;
	c->alloc.repeat_frames_mains = 100;
	c->alloc.repeat_frames_router_parent = 10;
	c->assoc.max_children = (uint8_t)ONRP_MAC_CHILD_MAX;
	c->assoc.reject_time_s = 60;
	c->join.max_pledges = 2;
	c->join.pledge_time_s = 120;
	c->join.window_s = 120;
	c->join.session_s = 180;
	c->join.retry_after_s = 30;
	c->join.reply_s = 60;
	c->join.attempts = 3;
	c->join.search_s = 180;
	c->rekey.retry_s = 30;
	c->rekey.switch_s = 300;
	c->rekey.grace_s = 600;
	c->keepalive.ul_period_s = 10;
	c->keepalive.forget_after = 3;
	c->radio.tx_power_dbm = 10;
	c->radio.mcs = 2;
	c->radio.channel = 0;
	c->harq.max_retx = 3;
	c->t2.guard_us = 50;
	c->t2.fallback_after = 3;
	c->loss.max_missed = 3;
	c->security.mode = 1;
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
	/* Table 6.4.2.3-1: countToTrigger 1..8, 16, … 256 times; RelQuality
	 * and MinQuality 0, 3, 6, 9 dB. */
	if (onrp_mac_code_find(ONRP_MAC_CODE_COUNT_TO_TRIGGER, c->beacon.count_to_trigger) < 0) {
		return "beacon.count_to_trigger has no countToTrigger code";
	}
	if (onrp_mac_code_find(ONRP_MAC_CODE_QUALITY_DB, c->beacon.rel_quality_db) < 0 ||
	    onrp_mac_code_find(ONRP_MAC_CODE_QUALITY_DB, c->beacon.min_quality_db) < 0) {
		return "beacon.rel_quality_db / min_quality_db must be 0, 3, 6 or 9";
	}
	/* RACH IE (6.4.3.4): repetition 1..255 frames, length 1..127
	 * slots, CW codes 0..7 with min <= max. */
	if (c->rach.every_frames == 0 || c->rach.length_slots == 0 ||
	    c->rach.length_slots > 127) {
		return "rach.every_frames / length_slots out of range";
	}
	if (c->rach.cw_min_sig > 7 || c->rach.cw_max_sig > 7 ||
	    c->rach.cw_min_sig > c->rach.cw_max_sig) {
		return "rach.cw_min_sig / cw_max_sig out of range";
	}
	/* Resource Allocation Repetition (6.4.3.3): 1..255 frames. */
	if (c->alloc.repeat_frames_battery == 0 || c->alloc.repeat_frames_mains == 0 ||
	    c->alloc.repeat_frames_router_parent == 0 || c->alloc.listen_every_battery == 0) {
		return "alloc.* must be at least 1";
	}
	/* The child table; Table 6.4.2.5-2: rejectTime 0, 5, 10, 30, 60,
	 * 120, 180, 300, 600 s. */
	if (c->assoc.max_children == 0 || c->assoc.max_children > ONRP_MAC_CHILD_MAX) {
		return "assoc.max_children out of 1..ONRP_MAC_CHILD_MAX";
	}
	if (onrp_mac_code_find(ONRP_MAC_CODE_REJECT_TIMER_S, c->assoc.reject_time_s) < 0) {
		return "assoc.reject_time_s has no Reject Timer code";
	}
	if (c->join.max_pledges != 0 && c->join.pledge_time_s == 0) {
		return "join.pledge_time_s must be at least 1 with join.max_pledges";
	}
	if (c->join.window_s == 0 || c->join.session_s == 0 || c->join.retry_after_s == 0 ||
	    c->join.reply_s == 0 || c->join.attempts == 0 || c->join.search_s == 0) {
		return "join.window_s / session_s / retry_after_s / reply_s / attempts / search_s "
		       "must be at least 1";
	}
	if (c->rekey.retry_s == 0 || c->rekey.switch_s == 0 || c->rekey.grace_s == 0) {
		return "rekey.retry_s / switch_s / grace_s must be at least 1";
	}
	/* ULPeriod must have a code (Table 6.4.3.18-1). */
	if (onrp_mac_code_find(ONRP_MAC_CODE_UL_PERIOD_S, c->keepalive.ul_period_s) < 0) {
		return "keepalive.ul_period_s has no ULPeriod code";
	}
	if (c->keepalive.forget_after == 0 || c->loss.max_missed == 0) {
		return "keepalive.forget_after / loss.max_missed must be at least 1";
	}
	/* Table 6.2.1-3a spans -40..23 dBm; the PHY sizes MCS 0..4. */
	if (c->radio.tx_power_dbm < -40 || c->radio.tx_power_dbm > 23) {
		return "radio.tx_power_dbm out of -40..23";
	}
	if (c->radio.mcs > 4) {
		return "radio.mcs out of 0..4";
	}
	/* 13-bit absolute carrier number (TS 103 636-2). */
	if (c->radio.channel > 0x1FFF) {
		return "radio.channel out of range";
	}
	if (c->harq.max_retx > 15) {
		return "harq.max_retx out of 0..15";
	}
	/* T2 windows: at least 5 µs (the STF timestamp resolution is
	 * ~0.3 µs), at most 500 µs (impl.). */
	if (c->t2.guard_us < 5 || c->t2.guard_us > 500 || c->t2.fallback_after == 0) {
		return "t2.guard_us out of 5..500 or t2.fallback_after 0";
	}
	if (c->security.mode > 1) {
		return "security.mode must be 0 or 1";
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
