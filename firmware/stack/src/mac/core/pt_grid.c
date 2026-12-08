// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core, PT: the FT's frame grid in our clock.
 *
 *  - Frame start = the Cluster Beacon's STF (the beacon starts at slot
 *    0, no Frame Offset: cl. 6.4.2.3); SFN from the beacon.
 *  - base = the last such STF; frame n after it starts at
 *        base + n × frame × (1 + drift)
 *    with drift the FT's frame rate against our clock, measured between
 *    two Cluster Beacons and smoothed (1/4 per beacon, impl.).
 *  - RX windows: ± (frames since base × MAC_CLOCK_PPM_MAX + GUARD_MIN)
 *    around the prediction — the worst case of both clocks without the
 *    drift estimate, so the first windows after a long search still hit.
 * T2 (time sync through the ACK) replaces the beacons once associated
 * (4.2f, pt_t2.c moves base); these windows are for (re)joining and the
 * fallback. A beacon after a T2 anchor only re-anchors: a T2 anchor
 * carries both radios' chain delays, a beacon anchor not (as the pp
 * beacon mode, doc/node/pingpong.org).
 */

#include <errno.h>

#include <onrp/mac/codes.h>
#include <onrp/mac/core.h>

#include "data_priv.h"

#define GUARD_MIN_TICKS ((uint32_t)ONRP_PHY_US_TO_TICKS(MAC_RX_GUARD_US))
#define PPB             1000000000LL

static uint32_t period_frames(uint8_t code, uint32_t fallback)
{
	int32_t ms = onrp_mac_cb_period_ms(code);

	return ms >= 10 ? (uint32_t)ms / 10U : fallback;
}

uint64_t mac_pt_grid_at(const struct onrp_mac *mac, uint32_t frames)
{
	int64_t span = (int64_t)frames * ONRP_PHY_FRAME_TICKS;

	return mac->pt.base + (uint64_t)(span + span * mac->pt.drift_ppb / PPB);
}

uint32_t mac_pt_grid_guard(const struct onrp_mac *mac, uint32_t frames)
{
	uint64_t span = ((uint64_t)frames + mac->pt.age) * ONRP_PHY_FRAME_TICKS;
	uint64_t g = span * MAC_CLOCK_PPM_MAX / 1000000U + GUARD_MIN_TICKS;

	/* Never more than half a frame (a window per beacon, impl.). */
	return (uint32_t)(g < ONRP_PHY_FRAME_TICKS / 2U ? g : ONRP_PHY_FRAME_TICKS / 2U);
}

static void sync_fill(const struct onrp_mac *mac, uint8_t event, int32_t offset,
		      struct onrp_mac_sync *s)
{
	const struct onrp_mac_pt_state *pt = &mac->pt;

	*s = (struct onrp_mac_sync){
		.event = event,
		.ft_long_id = pt->ft.long_id,
		.ft_short_id = pt->ft.short_id,
		.carrier = pt->ft.carrier,
		.sfn = pt->base_sfn,
		.frame_start = pt->base,
		.offset = offset,
		.drift_ppb = pt->drift_ppb,
		.drift_valid = pt->drift_valid,
		.rssi_2 = pt->ft.rssi_2,
		.route_cost = pt->ft.route_cost,
	};
}

void mac_pt_grid_take(struct onrp_mac *mac, const struct onrp_mac_ft_seen *ft)
{
	struct onrp_mac_pt_state *pt = &mac->pt;

	pt->ft = *ft;
	pt->period = period_frames(ft->cb_period, mac->par.cluster_period_frames);
	pt->drift_ppb = 0;
	pt->drift_valid = false;
	pt->missed = 0;
	pt->cb_frame = 0;
	pt->d.anchor_t2 = false;
	/* Frame counts start again here: so does the backoff cursor; what
	 * the search heard for the association (5.3.3). */
	pt->ra.cur_frame = 0;
	pt->ra.cur_pos = 0;
	pt->ra.rach_ok = ft->has_cb && ft->has_rach;
	pt->ra.rach = ft->rach;
	pt->ra.rach_frame = 0;
	pt->ra.rach_sfn = ft->sfn;
	pt->ra.has_nonce = ft->has_nonce;
	pt->ra.nonce = ft->nonce;
	pt->ra.ft_delay = ft->harq_delay;
	if (!ft->has_cb) {
		/* Network Beacon only: its Cluster Beacon at the time it
		 * announced (Time to next), no SFN yet; the window allows for
		 * the clocks over that time. */
		pt->base = ft->next_cb;
		pt->base_frame = 0;
		pt->age = ft->next_age;
		pt->locked = false;
		pt->n_next = 0;
		mac->state = ONRP_MAC_STATE_ACQUIRE;
		return;
	}
	pt->base = ft->cb_stf;
	pt->base_frame = 0;
	pt->age = 0;
	pt->base_sfn = ft->sfn;
	pt->locked = true;
	pt->n_next = pt->period;
	mac->state = ONRP_MAC_STATE_SYNCED;
	mac->stats.syncs++;

	struct onrp_mac_ind ind = {.type = ONRP_MAC_IND_SYNC};

	sync_fill(mac, ONRP_MAC_SYNC_LOCKED, 0, &ind.sync);
	mac_indicate(mac, &ind);
}

void mac_pt_grid_update(struct onrp_mac *mac, const struct mac_beacon *b,
			const struct onrp_phy_rx_info *rx, struct onrp_mac_sync *s)
{
	struct onrp_mac_pt_state *pt = &mac->pt;
	uint32_t n = pt->n_next;
	int32_t offset = (int32_t)(int64_t)(rx->stf_time - pt->expect);
	bool tracked = pt->locked;

	if (tracked && n > 0 && !pt->d.anchor_t2) {
		/* (measured span - nominal) / nominal, in ppb. */
		int64_t nominal = (int64_t)n * ONRP_PHY_FRAME_TICKS;
		int64_t meas = (int64_t)(rx->stf_time - pt->base);
		int32_t ppb = (int32_t)((meas - nominal) * PPB / nominal);

		pt->drift_ppb = pt->drift_valid ? pt->drift_ppb + (ppb - pt->drift_ppb) / 4 : ppb;
		pt->drift_valid = true;
		if ((uint8_t)(pt->base_sfn + n) != b->cb.sfn) {
			mac_log(mac, ONRP_MAC_LOG_WRN, "PT: SFN %u, expected %u: taking the FT's",
				b->cb.sfn, (uint8_t)(pt->base_sfn + n));
		}
	}
	if (tracked) {
		pt->base_frame += n;
	}
	pt->d.anchor_t2 = false;
	pt->base = rx->stf_time;
	pt->age = 0;
	pt->base_sfn = b->cb.sfn;
	pt->locked = true;
	pt->n_next = 0;
	mac_pt_grid_heard(mac, b, rx);
	if (!tracked) {
		mac->state = ONRP_MAC_STATE_SYNCED;
		mac->stats.syncs++;
	}
	sync_fill(mac, tracked ? ONRP_MAC_SYNC_TRACKED : ONRP_MAC_SYNC_LOCKED, offset, s);
}

void mac_pt_grid_heard(struct onrp_mac *mac, const struct mac_beacon *b,
		       const struct onrp_phy_rx_info *rx)
{
	struct onrp_mac_pt_state *pt = &mac->pt;

	pt->cb_frame = pt->base_frame + pt->n_next;
	pt->got = true;
	pt->period = period_frames(b->cb.cb_period, pt->period);
	pt->ft.short_id = rx->plcf.transmitter_id;
	pt->ft.rssi_2 = rx->rssi_2;
	pt->ft.route_cost = b->has_route ? b->route.route_cost : ONRP_MAC_ROUTE_COST_NONE;
	pt->ft.route_sink = b->has_route ? b->route.sink_addr : 0U;
	pt->ft.app_seq = b->has_route ? b->route.app_seq : 0U; /* CDD (-5 C.2.1.2) */
	pt->ft.has_sr = b->has_sr; /* a router hears it (CB_M 0, 4.5d) */
	pt->ft.sr = b->sr;
	pt->ft.joining = b->joining;
	/* A router's cell joins while its parent's does (J2, 4.5d-2). */
	if (pt->as.state == ONRP_MAC_ASSOC_DONE) {
		mac_ft_join_follow(mac->router_ft, b->joining,
				   rx->stf_time + (2U * pt->period + 1U) * ONRP_PHY_FRAME_TICKS);
	}
}

uint32_t mac_pt_frame_of(const struct onrp_mac *mac, uint64_t t)
{
	const struct onrp_mac_pt_state *pt = &mac->pt;

	/* Drift inside a few frames is far below a frame: nominal frames. */
	return t > pt->base ? pt->base_frame + (uint32_t)((t - pt->base) / ONRP_PHY_FRAME_TICKS)
			    : pt->base_frame;
}

uint64_t mac_pt_frame_start(const struct onrp_mac *mac, uint32_t f)
{
	const struct onrp_mac_pt_state *pt = &mac->pt;

	return mac_pt_grid_at(mac, f > pt->base_frame ? f - pt->base_frame : 0);
}

uint8_t mac_pt_frame_sfn(const struct onrp_mac *mac, uint32_t f)
{
	return (uint8_t)(mac->pt.base_sfn + (f - mac->pt.base_frame));
}

int onrp_mac_pt_frame_time(const struct onrp_mac *mac, uint32_t frames, uint64_t *t)
{
	if (mac == NULL || mac->env == NULL || mac->role != ONRP_MAC_ROLE_PT ||
	    mac->state != ONRP_MAC_STATE_SYNCED || !mac->pt.locked || t == NULL) {
		return -EAGAIN;
	}
	*t = mac_pt_grid_at(mac, frames);
	return 0;
}
