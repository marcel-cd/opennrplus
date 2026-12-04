// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core, PT: the Cluster Beacon windows while synced (TS 103 636-4
 * 5.1.4, 5.2; doc/stack/mac.md "Frame sync", "T2 implementation").
 *
 *  - Not associated: an RX window around every Cluster Beacon its period
 *    field announces (pt_grid.c keeps the grid); loss.max_missed misses
 *    in a row: sync lost, search again.
 *  - Associated with CB_M = 1 (6.4.3.18): no beacon windows while T2
 *    keeps the grid (pt_t2.c). When the corrections stop for
 *    t2.fallback_after UL periods, or the association ends, the windows
 *    start again from the last Cluster Beacon received (cb_resume).
 */

#include <onrp/mac/core.h>

#include "data_priv.h"

void mac_pt_cb_plan(struct onrp_mac *mac, uint64_t now)
{
	struct onrp_mac_pt_state *pt = &mac->pt;
	uint64_t earliest = mac_earliest(mac, now, ONRP_PHY_OP_RX) + mac->env->margin;

	if (mac_pt_t2_follows(mac)) {
		pt->t_cb = 0; /* T2 keeps the grid (CB_M = 1) */
		pt->expect = 0;
		return;
	}

	uint64_t t = mac_pt_grid_at(mac, pt->n_next);
	uint32_t g = mac_pt_grid_guard(mac, pt->n_next);

	while (t < earliest + g) {
		pt->n_next += pt->period;
		t = mac_pt_grid_at(mac, pt->n_next);
		g = mac_pt_grid_guard(mac, pt->n_next);
	}
	pt->expect = t;
	pt->got = false;
	pt->t_cb = t - g - mac_wake_ahead(mac, ONRP_PHY_OP_RX);
}

void mac_pt_cb_open(struct onrp_mac *mac)
{
	struct onrp_mac_pt_state *pt = &mac->pt;
	uint32_t g = mac_pt_grid_guard(mac, pt->n_next);
	uint64_t s = pt->expect - g, e = s + 2U * g + MAC_CB_TAIL_TICKS, t0, t1;

	/* Rule T3 a: a router's cell runs, the PT has no parent (yet) — the
	 * window whole in time its FT grants, or this beacon is not heard: not
	 * missed either (4.5c). */
	if (!mac_pt_claim(mac, MAC_CLAIM_WIN, s, e, e - s, &t0, &t1) ||
	    (mac->router_ft != NULL && mac_ft_moving_meets(mac->router_ft, s, e))) {
		mac->stats.claim_skip++;
		pt->n_next += pt->period;
		mac_pt_cb_synced(mac, mac_now(mac));
		return;
	}
	mac_pt_rx_open(mac, s, (uint32_t)(e - s));
}

void mac_pt_cb_resume(struct onrp_mac *mac, uint64_t now)
{
	struct onrp_mac_pt_state *pt = &mac->pt;

	if (mac->state != ONRP_MAC_STATE_SYNCED || pt->t_cb != 0 || pt->cb_open ||
	    mac_pt_t2_follows(mac)) {
		return;
	}

	/* The next Cluster Beacon after the last one received, counted from
	 * the grid's base (a T2 anchor may have moved it). */
	uint32_t next = pt->cb_frame + pt->period;
	uint32_t now_f = mac_pt_frame_of(mac, now);

	while (next <= now_f || next < pt->base_frame) {
		next += pt->period;
	}
	pt->n_next = next - pt->base_frame;
	mac_pt_cb_plan(mac, now);
	mac_log(mac, ONRP_MAC_LOG_INF, "PT: following the Cluster Beacons of 0x%08x again",
		(unsigned int)pt->ft.long_id);
}

void mac_pt_sync_lost(struct onrp_mac *mac, uint8_t missed, uint64_t now)
{
	struct onrp_mac_pt_state *pt = &mac->pt;
	struct onrp_mac_ind ind = {
		.type = ONRP_MAC_IND_SYNC,
		.sync = {
			.event = ONRP_MAC_SYNC_LOST,
			.ft_long_id = pt->ft.long_id,
			.ft_short_id = pt->ft.short_id,
			.carrier = pt->ft.carrier,
			.missed = missed,
		},
	};

	mac->stats.lost++;
	mac_indicate(mac, &ind);
	mac_pt_search(mac, now);
}

/* Synced (again): the association's turn, then the next window. */
void mac_pt_cb_synced(struct onrp_mac *mac, uint64_t now)
{
	mac_pt_assoc_synced(mac, now); /* no operation pending: may switch the profile */
	mac_pt_cb_plan(mac, now);
	mac_pt_ra_tick(mac, now);
	mac_pt_assoc_tick(mac, now);
	mac_pt_timer_arm(mac);
}

void mac_pt_cb_done(struct onrp_mac *mac, uint8_t result, uint64_t now)
{
	struct onrp_mac_pt_state *pt = &mac->pt;

	pt->cb_open = false;
	if (pt->got) {
		pt->missed = 0;
	} else if (!mac_ran(result) && result != ONRP_PHY_ERR_CANCELED) {
		/* The radio did not run it: it says nothing about the FT. */
		mac->stats.data.win_err++;
		mac_log(mac, ONRP_MAC_LOG_WRN, "PT: Cluster Beacon window %s",
			onrp_phy_result_str(result));
	} else {
		pt->missed++;
		mac->stats.missed++;
		mac_log(mac, ONRP_MAC_LOG_DBG, "PT: Cluster Beacon missed (%u in a row)", pt->missed);
	}
	if (pt->missed >= mac->cfg.loss.max_missed) {
		mac_pt_sync_lost(mac, pt->missed, now);
		return;
	}
	pt->n_next += pt->period;
	mac_pt_cb_synced(mac, now);
}
