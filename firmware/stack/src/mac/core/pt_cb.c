// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core, PT: the Cluster Beacon windows while synced (TS 103 636-4
 * 5.1.4, 5.2; doc/stack/mac.org "Frame sync", "T2 implementation").
 *
 *  - Not associated: an RX window around every Cluster Beacon its period
 *    field announces (pt_grid.c keeps the grid); loss.max_missed misses
 *    in a row: sync lost, search again.
 *  - Associated with CB_M = 1 (6.4.3.18): no beacon windows while T2
 *    keeps the grid (pt_t2.c). When the corrections stop for
 *    t2.fallback_after UL periods, or the association ends, the windows
 *    start again from the last Cluster Beacon received (cb_resume).
 *  - Associated with CB_M = 0 (a router): every beacon, to see that its
 *    parent's route changed (pt_word.c); missed ones count as above — not
 *    while its parent's answers keep its grid (T2 fresh): a radio busy
 *    with the update's transfer skips some of its beacons, and a router
 *    lost its parent in its transfer slot so (impl.). Its link's loss is
 *    the answers' (loss.max_missed, loss.unanswered_after).
 *  - The windows are on cb_frame's frame and those a period apart: the
 *    last Cluster Beacon received, or the next one as the parent's sealed
 *    Cluster Beacon IE named it with a new period (mac_pt_cb_told()).
 */

#include <onrp/mac/core.h>
#include <onrp/util.h>

#include "data_priv.h"

/* The window's half-width: T2's, as a data window's, while its grid is
 * T2's and fresh (a router's, CB_M 0 — the clock's worst case since the
 * last anchor would not fit the time its cell keeps free); else
 * the clock's worst case since the grid's base. */
static uint32_t guard(const struct onrp_mac *mac, uint64_t now)
{
	return mac_pt_t2_fresh(mac, now) ? mac_t2_guard(mac) : mac_pt_grid_guard(mac, mac->pt->n_next);
}

/* The window after the one at n_next. */
static void next_window(struct onrp_mac_pt_state *pt)
{
	/* The frame count wraps: differences only. */
	int32_t ahead = (int32_t)(pt->cb_frame - (pt->base_frame + pt->n_next));

	if (ahead <= 0) {
		ahead = (int32_t)(pt->period - (0U - (uint32_t)ahead) % pt->period);
	}
	pt->n_next += (uint32_t)ahead;
}

void mac_pt_cb_plan(struct onrp_mac *mac, uint64_t now)
{
	struct onrp_mac_pt_state *pt = mac->pt;
	uint64_t earliest = mac_earliest(mac, now, ONRP_PHY_OP_RX) + mac->env->margin;

	if (mac_pt_t2_follows(mac)) {
		pt->t_cb = 0; /* T2 keeps the grid (CB_M = 1) */
		pt->expect = 0;
		return;
	}

	uint64_t t = mac_pt_grid_at(mac, pt->n_next);
	uint32_t g = guard(mac, now);

	while (t < earliest + g) {
		next_window(pt);
		t = mac_pt_grid_at(mac, pt->n_next);
		g = guard(mac, now);
	}
	pt->expect = t;
	pt->got = false;
	pt->t_cb = t - g - mac_wake_ahead(mac, ONRP_PHY_OP_RX);
}

void mac_pt_cb_open(struct onrp_mac *mac)
{
	struct onrp_mac_pt_state *pt = mac->pt;
	uint32_t g = guard(mac, mac_now(mac));
	uint64_t s = pt->expect - g, e = s + 2U * g + MAC_CB_TAIL_TICKS, t0, t1;

	/* Rule T3 a: a router's cell runs, the PT has no parent (yet) — the
	 * window whole in time its FT grants, or this beacon is not heard: not
	 * missed either. */
	/* Rule T3: a router with its parent — the window inside the time its
	 * cell keeps free for it; what does not fit is missed, never a clash. */
	/* Its cell only while it runs: a stopped one's state is stale. */
	const struct onrp_mac *cell =
		MAC_CELL(mac) != NULL && MAC_CELL(mac)->running ? MAC_CELL(mac) : NULL;

	if (cell != NULL && mac_ft_resv_room(cell, pt->expect, &t0, &t1)) {
		s = ONRP_MAX(s, t0);
		e = ONRP_MIN(e, t1);
	}
	if (e <= s || !mac_pt_claim(mac, MAC_CLAIM_WIN, s, e, e - s, &t0, &t1) ||
	    (cell != NULL && mac_ft_moving_meets(cell, s, e))) {
		mac->stats.claim_skip++;
		next_window(pt);
		mac_pt_cb_synced(mac, mac_now(mac));
		return;
	}

	int err = mac_pt_rx_open(mac, s, (uint32_t)(e - s));

	if (err != 0) {
		/* The radio did not run it: not a missed beacon, and its time is
		 * gone — the next one (retried a second later, the window was
		 * past and refused again). */
		mac->stats.data.win_err++;
		mac_log(mac, ONRP_MAC_LOG_WRN, "PT: Cluster Beacon window refused (%d)", err);
		next_window(pt);
		mac_pt_cb_synced(mac, mac_now(mac));
	}
}

/* The next window from now, counted from the grid's base (a T2 anchor may
 * have moved it). */
static void plan_from(struct onrp_mac *mac, uint64_t now)
{
	struct onrp_mac_pt_state *pt = mac->pt;

	pt->n_next = mac_pt_frame_of(mac, now) - pt->base_frame;
	next_window(pt);
	mac_pt_cb_plan(mac, now);
}

void mac_pt_cb_resume(struct onrp_mac *mac, uint64_t now)
{
	const struct onrp_mac_pt_state *pt = mac->pt;

	if (mac->state != ONRP_MAC_STATE_SYNCED || pt->t_cb != 0 || pt->cb_open ||
	    mac_pt_t2_follows(mac)) {
		return;
	}

	plan_from(mac, now);
	mac_log(mac, ONRP_MAC_LOG_INF, "PT: following the Cluster Beacons of 0x%08x again",
		(unsigned int)pt->ft.long_id);
}

void mac_pt_cb_told(struct onrp_mac *mac, const struct onrp_mac_cluster_beacon *cb, uint64_t t0)
{
	struct onrp_mac_pt_state *pt = mac->pt;

	pt->period = mac_pt_period_frames(cb->cb_period, pt->period);
	if (cb->time_to_next) {
		/* The frame that starts there, to within our grid's error. */
		pt->cb_frame = mac_pt_frame_of(mac, t0 + ONRP_PHY_FRAME_TICKS / 2U +
							    ONRP_PHY_US_TO_TICKS(cb->time_to_next_us));
	}
	if (pt->t_cb != 0 && !pt->cb_open) {
		plan_from(mac, mac_now(mac));
	} /* else after the open window, or once they start again */
}

void mac_pt_sync_lost(struct onrp_mac *mac, uint8_t missed, uint64_t now)
{
	struct onrp_mac_pt_state *pt = mac->pt;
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
	struct onrp_mac_pt_state *pt = mac->pt;

	pt->cb_open = false;
	if (pt->got) {
		pt->missed = 0;
	} else if (!mac_ran(result) && result != ONRP_PHY_ERR_CANCELED) {
		/* The radio did not run it: it says nothing about the FT. */
		mac->stats.data.win_err++;
		mac_log(mac, ONRP_MAC_LOG_WRN, "PT: Cluster Beacon window %s",
			onrp_phy_result_str(result));
	} else if (mac_pt_t2_fresh(mac, now)) {
		pt->missed = 0; /* its parent answers: the link is there */
		mac_pt_loss_beacon(mac, now); /* ... and is asked at once */
		mac->stats.missed++;
		mac_log(mac, ONRP_MAC_LOG_DBG, "PT: Cluster Beacon missed, its parent answers");
	} else {
		pt->missed++;
		mac->stats.missed++;
		mac_log(mac, ONRP_MAC_LOG_DBG, "PT: Cluster Beacon missed (%u in a row)", pt->missed);
	}
	if (pt->missed >= mac->cfg.loss.max_missed) {
		mac_pt_sync_lost(mac, pt->missed, now);
		return;
	}
	next_window(pt);
	mac_pt_cb_synced(mac, now);
}
