// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core, FT: the work of a frame and the timer. The FT wakes ahead
 * of every frame that holds something of its own and hands it to the
 * radio:
 *
 *   beacon             subslot 0 (ft.c)
 *   door RX            every rach.every_frames frames from frame
 *                      door_phase (0; a router's from its plan, T3)
 *                      (ft_utx.c); the answers go out from the RX event
 *   last-minute scan   one frame two before every Cluster Beacon, and at
 *                      least every 800 ms (ft_lms.c, 5.1.3)
 *   release            in a child's DL listen occurrence (ft_utx.c)
 *   occurrences        every child's: UL window or DL occurrence (ft_data.c)
 *   broadcast window   an SDU into its block's DL part when one waits
 *                      and the block is free (ft_win_tx.c, plan 7.1b)
 *
 * plus the re-scan once scanStatusValid ran out (5.1.2 step 6).
 */

#include <onrp/mac/core.h>
#include <onrp/util.h>

#include "data_priv.h"

bool mac_ft_door_frame(const struct onrp_mac *mac, uint32_t f)
{
	return f % mac->cfg.rach.every_frames == mac->ft.door_phase;
}

uint32_t mac_ft_frame_of(const struct onrp_mac *mac, uint64_t t)
{
	const struct onrp_mac_ft_anchor *a = &mac->ft.anc;
	int64_t len = (int64_t)ONRP_PHY_FRAME_TICKS;
	int64_t d = (int64_t)(t - a->t);
	int64_t n = (int64_t)a->frame + (d >= 0 ? d / len : -((-d + len - 1) / len));

	/* The last frame starting at or before t, exactly as
	 * mac_ft_frame_time() places them: the nominal guess is off by the
	 * anchor's drift (a router's, 4.5), a few frames at most. */
	if (n < 0) {
		n = 0;
	}
	while (n > 0 && mac_ft_frame_time(mac, (uint32_t)n) > t) {
		n--;
	}
	while (mac_ft_frame_time(mac, (uint32_t)n + 1U) <= t) {
		n++;
	}
	return (uint32_t)n;
}

uint32_t mac_ft_quiet_frame(const struct onrp_mac *mac, uint64_t t)
{
	uint32_t f = mac_ft_frame_of(mac, t);

	if (mac_ft_frame_time(mac, f) < t) {
		f++;
	}
	/* Before its cell begins (a router's first scan) the frames hold only
	 * its PT's times, reserved or claimed (T3, plan 4.11). */
	if (mac->state != ONRP_MAC_STATE_BEACON) {
		while (mac_ft_resv_frame(mac, f)) {
			f++;
		}
		return f;
	}
	/* Nor a child's occurrence in it, nor a whole-frame measurement in the
	 * frame before (the radio's gap; found with 30 nodes, plan 4.5b: a
	 * re-scan refused children's windows and met the last-minute scan). */
	while (mac_ft_beacon_in(mac, f) || mac_ft_beacon_in(mac, f + 1U) ||
	       mac_ft_door_frame(mac, f) || f == mac->ft.next_lms ||
	       f == mac->ft.next_lms + 1U ||
	       (mac->ft.lms_busy_op && f == mac->ft.lms_frame + 1U) || mac_ft_data_in(mac, f) ||
	       mac_ft_resv_frame(mac, f)) {
		f++;
	}
	return f;
}

/* The next door frame at or after f. */
static uint32_t door_from(const struct onrp_mac *mac, uint32_t f)
{
	uint32_t every = mac->cfg.rach.every_frames;

	return f + (mac->ft.door_phase + every - f % every) % every;
}

static uint32_t next_work(const struct onrp_mac *mac)
{
	uint8_t kind;
	uint32_t f = mac_ft_beacon_next(mac, &kind);

	f = ONRP_MIN(f, mac->ft.next_door);
	f = ONRP_MIN(f, mac->ft.next_lms);
	f = ONRP_MIN(f, mac_ft_data_next(mac));
	f = ONRP_MIN(f, mac_ft_win_next(mac)); /* 7.1b */
	return ONRP_MIN(f, mac_ft_release_next(mac));
}

void mac_ft_arm(struct onrp_mac *mac)
{
	uint64_t t = mac_ft_frame_time(mac, next_work(mac));
	uint64_t ahead = mac_wake_ahead(mac, ONRP_PHY_OP_TX);
	uint64_t ra = mac_ft_ra_wake(mac); /* data off the allocation (4.7) */

	t = t > ahead ? t - ahead : 0;
	t = ra != 0 && ra < t ? ra : t;
	/* onrp_mac_wake_at(): the layer above's wake-up. */
	mac->env->timer_start(mac->env->ctx, mac->wake_at != 0 && mac->wake_at < t ? mac->wake_at : t);
}

void mac_ft_work_begin(struct onrp_mac *mac)
{
	struct onrp_mac_ft_state *ft = &mac->ft;

	mac_fmap_build(mac, &ft->fm);
	ft->next_door = door_from(mac, 0);
	ft->lms_busy_op = false;
	/* 5.1.3: measure before the first announcement. */
	mac_ft_lms_measure(mac,
			   ft->frame0 - (uint64_t)mac_ft_follow_pre_lms(mac) * ONRP_PHY_FRAME_TICKS,
			   UINT32_MAX);
	ft->next_lms = mac_ft_lms_next(mac, 1U);
	mac_log(mac, ONRP_MAC_LOG_INF,
		"frame map: %u blocks of %u subslots (UL %u, gap %u, DL %u), beacon area %u, "
		"door subslots %u-%u every %u frames, response block %u",
		ft->fm.blocks, ft->fm.pitch, ft->fm.ul_len, ft->fm.gap, ft->fm.dl_len,
		ft->fm.beacon_len, ft->fm.door_start, ft->fm.door_start + ft->fm.door_len - 1U,
		mac->cfg.rach.every_frames, ft->fm.resp_block);
	mac_ft_arm(mac);
}

void mac_ft_on_timer(struct onrp_mac *mac)
{
	struct onrp_mac_ft_state *ft = &mac->ft;

	if (ft->wait) {
		mac_ft_begin(mac, mac_now(mac)); /* a router: is its PT ready? */
		return;
	}
	if (mac->state != ONRP_MAC_STATE_BEACON) {
		return;
	}

	uint64_t now = mac_now(mac);
	uint64_t rx_from = mac_earliest(mac, now, ONRP_PHY_OP_RX);
	uint32_t f;

	mac_ft_ra_tick(mac, now);
	f = next_work(mac);
	mac_ft_chmove_tick(mac, f, now); /* F1 */
	/* Woken for data off the allocation only: the frame work later. */
	if (mac_ft_frame_time(mac, f) >
	    now + mac_wake_ahead(mac, ONRP_PHY_OP_TX) + mac->env->margin) {
		mac_ft_arm(mac);
		return;
	}
	mac_ft_beacon_due(mac, now, f);
	/* Door frames the radio can no longer make are skipped. */
	while (ft->next_door <= f) {
		uint64_t t = mac_ft_frame_time(mac, ft->next_door) +
			     (uint64_t)ft->fm.door_start * ONRP_PHY_SUBSLOT_TICKS;

		if (t >= rx_from + MAC_RX_GUARD_TICKS) {
			mac_ft_door_open(mac, ft->next_door);
		} else {
			mac->stats.late++;
		}
		ft->next_door = door_from(mac, ft->next_door + 1U);
	}
	if (ft->next_lms <= f) {
		if (mac_ft_frame_time(mac, ft->next_lms) >= mac_earliest(mac, now, ONRP_PHY_OP_RSSI) &&
		    mac_ft_lms_frame(mac, ft->next_lms, false)) {
			mac_ft_lms_measure(mac, mac_ft_frame_time(mac, ft->next_lms), ft->next_lms);
		} else {
			mac->stats.late++;
		}
		ft->next_lms = mac_ft_lms_next(mac, ft->next_lms + 1U);
	}
	mac_ft_release_due(mac, f);
	mac_ft_data_due(mac, now, f);
	mac_ft_win_due(mac, now, f); /* after everything else of the frame (7.1b) */
	mac_ft_win_tick(mac);
	mac_ft_child_forget(mac, now);
	mac_ft_route_tick(mac, now); /* E1 */
	mac_ft_hold_tick(mac, now);  /* H1 */
	/* 5.1.2 step 6: re-measure once scanStatusValid has run out. */
	if (ft->scanned && !ft->rescan && now >= ft->scan_valid_until &&
	    !mac_ft_xfer_any(mac) && /* whole frames: not while a child transfers (7.1c) */
	    (ft->follow == NULL ||
	     (!mac_pt_claims(ft->follow) && !mac_pt_look_busy(ft->follow) && /* T3 a */
	      !ft->follow->pt.win.on && /* whole frames: not while it listens (7.1b) */
	      !ft->follow->pt.xfer.on))) { /* ... nor transfers (7.1c) */
		mac_ft_scan_start(mac, now, true);
	}
	/* A router's clock after the frame's work: the wake-up armed next
	 * sees the frames it will find (rule T3). */
	mac_ft_follow_tick(mac, now);
	mac_ft_arm(mac);
}
