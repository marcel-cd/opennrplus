// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core, PT: its copy of the FT's grid by the time correction (rule
 * T2, doc/architecture.org; doc/stack/mac.org "T2 implementation").
 *
 *  - Every UL it sends is remembered (MAC SN, RV, frame, the time it went
 *    out, the anchor and drift it was planned on). The FT's answer
 *    carries the correction of an earlier uplink, tagged with its SN and
 *    RV (it is sealed before the uplink it answers): STF minus the FT's
 *    block start, > 0 = we were late.
 *  - The algorithm of the pp beacon mode (doc/node/pingpong.org,
 *    pingpong_anchor.c): anchor — the FT's frame of that uplink started
 *    `corr` ticks before we planned — and drift — the residual over the
 *    span the uplink was planned across, gain 1/2, on the drift that
 *    plan used. No rate update when that plan's anchor was a Cluster
 *    Beacon: a beacon anchor lacks the chain delays a T2 anchor holds.
 *  - Associated (CB_M = 1) it follows no Cluster Beacons once the first
 *    correction came, while T2 is fresh; without a correction for
 *    t2.fallback_after UL periods it follows them again (pt_cb.c) until
 *    the next one. A router (CB_M 0, 4.5c) follows them all along for
 *    what they carry (its parent's cost, -4 6.4.3.2); while T2 is fresh
 *    the grid stays T2's (mac_pt_t2_fresh()), their windows with T2's
 *    guard.
 */

#include <stdlib.h>

#include <onrp/mac/core.h>
#include <onrp/util.h>

#include "data_priv.h"

#define PPB           1000000000LL
#define DRIFT_MAX_PPB 1000000 /* 1000 ppm: sanity limit */

void mac_pt_t2_record(struct onrp_mac *mac, uint16_t sn, uint8_t rv, uint32_t frame, uint8_t ul,
		      uint64_t t)
{
	struct onrp_mac_pt_state *pt = &mac->pt;
	struct onrp_mac_ul_hist *h = &pt->d.hist[pt->d.hist_ix++ % ONRP_MAC_UL_HIST];

	*h = (struct onrp_mac_ul_hist){
		.valid = true, .sn = sn, .rv = rv, .frame = frame, .ul = ul, .t = t,
		.anchor_frame = pt->base_frame, .anchor_t2 = pt->d.anchor_t2,
		.drift_ppb = pt->drift_ppb,
	};
}

/* The latest uplink with that SN and RV. */
static const struct onrp_mac_ul_hist *find(const struct onrp_mac_pt_data *d, uint16_t sn,
					   uint8_t rv)
{
	const struct onrp_mac_ul_hist *best = NULL;

	for (unsigned int i = 0; i < ONRP_MAC_UL_HIST; i++) {
		const struct onrp_mac_ul_hist *h = &d->hist[i];

		if (h->valid && h->sn == sn && h->rv == rv && (best == NULL || h->frame > best->frame)) {
			best = h;
		}
	}
	return best;
}

void mac_pt_t2_apply(struct onrp_mac *mac, const struct onrp_mac_time_corr *tc, uint64_t now)
{
	struct onrp_mac_pt_state *pt = &mac->pt;
	struct onrp_mac_pt_data *d = &pt->d;
	const struct onrp_mac_ul_hist *h = find(d, tc->ref_sn, tc->ref_rv);
	int32_t corr = tc->ticks;

	/* Applied already. One older than a beacon anchor still counts: it
	 * holds the chain delays the uplinks need (impl.). */
	if (h == NULL || (d->t2_valid && h->frame <= d->t2_frame)) {
		return;
	}
	if (h->anchor_t2 && h->frame > h->anchor_frame) {
		int64_t span = (int64_t)(h->frame - h->anchor_frame) * ONRP_PHY_FRAME_TICKS +
			       (int64_t)h->ul * ONRP_PHY_SUBSLOT_TICKS;
		int64_t residual = -(int64_t)corr * PPB / span;

		pt->drift_ppb = (int32_t)ONRP_CLAMP(h->drift_ppb + residual / 2, -DRIFT_MAX_PPB,
						    DRIFT_MAX_PPB);
		pt->drift_valid = true;
	}

	/* The FT's frame of that uplink started corr earlier than planned
	 * (FT ticks; the drift's share of corr is far below a tick). */
	uint32_t next_cb = pt->base_frame + pt->n_next;

	pt->base_sfn = mac_pt_frame_sfn(mac, h->frame);
	pt->base = (uint64_t)((int64_t)h->t - corr) - (uint64_t)h->ul * ONRP_PHY_SUBSLOT_TICKS;
	pt->base_frame = h->frame;
	pt->n_next = next_cb > h->frame ? next_cb - h->frame : 0U;
	pt->age = 0;
	d->anchor_t2 = true;
	d->t2_valid = true;
	d->t2_frame = h->frame;
	d->t2_at = now;
	d->t2_corr = corr;
	d->t2_max = ONRP_MAX(d->t2_max, abs(corr));
	mac->stats.data.t2++;
	mac_log(mac, ONRP_MAC_LOG_DBG, "PT: T2 %d ticks (SN %u RV %u), drift %d ppb", (int)corr,
		tc->ref_sn, tc->ref_rv, (int)pt->drift_ppb);
	if (!d->t2_only && mac->pt.as.cb_skip) {
		d->t2_only = true; /* CB_M = 1: no more beacon windows */
		if (!pt->cb_open) {
			pt->t_cb = 0;
			pt->expect = 0;
		}
		mac_log(mac, ONRP_MAC_LOG_INF, "PT: grid by T2, Cluster Beacons not followed");
	} else if (pt->t_cb != 0 && !pt->cb_open) {
		/* A Cluster Beacon window planned on the old anchor (it still
		 * follows them: a router, CB_M 0, or a mode change, 4.5b): its
		 * time and guard from the new one — opened with the old plan's
		 * wake-up and the new anchor's guard it came 0.4 ms too late
		 * (simulator, 4.5c). */
		mac_pt_cb_plan(mac, now);
	}
}

bool mac_pt_t2_follows(const struct onrp_mac *mac)
{
	/* Not while it changes its operating mode: the beacons for a fresh
	 * nonce (pt_route.c). */
	return mac->state == ONRP_MAC_STATE_SYNCED && mac->pt.as.state == ONRP_MAC_ASSOC_DONE &&
	       mac->pt.d.t2_only && mac->pt.as.mode_change == MAC_MODE_NONE;
}

bool mac_pt_t2_fresh(const struct onrp_mac *mac, uint64_t now)
{
	const struct onrp_mac_pt_data *d = &mac->pt.d;

	return mac->pt.as.state == ONRP_MAC_ASSOC_DONE && d->anchor_t2 &&
	       now - d->t2_at < (uint64_t)mac->cfg.t2.fallback_after * mac_ul_period_ticks(mac);
}

uint64_t mac_pt_t2_deadline(const struct onrp_mac *mac)
{
	return mac_pt_t2_follows(mac) ? mac->pt.d.t2_at + (uint64_t)mac->cfg.t2.fallback_after *
								  mac_ul_period_ticks(mac)
				      : 0;
}

void mac_pt_t2_tick(struct onrp_mac *mac, uint64_t now)
{
	uint64_t at = mac_pt_t2_deadline(mac);

	if (!mac_due(mac, at, now)) {
		return;
	}
	mac->pt.d.t2_only = false;
	mac_log(mac, ONRP_MAC_LOG_WRN, "PT: no T2 correction for %u UL periods",
		mac->cfg.t2.fallback_after);
	mac_pt_cb_resume(mac, now);
}
