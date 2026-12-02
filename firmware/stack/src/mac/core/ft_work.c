// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core, FT: the work of a frame and the timer. The FT wakes ahead
 * of every frame that holds something of its own and hands it to the
 * radio:
 *
 *   beacon             subslot 0 (ft.c)
 *   door RX            every rach.every_frames frames from frame 0
 *                      (ft_utx.c); the answers go out from the RX event
 *   last-minute scan   one frame two before every Cluster Beacon, and at
 *                      least every 800 ms (ft_lms.c, 5.1.3)
 *   release            in a child's DL listen occurrence (ft_utx.c)
 *   occurrences        every child's: UL window or DL occurrence (ft_data.c)
 *
 * plus the re-scan once scanStatusValid ran out (5.1.2 step 6).
 */

#include <onrp/mac/core.h>
#include <onrp/util.h>

#include "data_priv.h"

bool mac_ft_door_frame(const struct onrp_mac *mac, uint32_t f)
{
	return f % mac->cfg.rach.every_frames == 0U;
}

uint32_t mac_ft_frame_of(const struct onrp_mac *mac, uint64_t t)
{
	return t > mac->ft.frame0 ? (uint32_t)((t - mac->ft.frame0) / ONRP_PHY_FRAME_TICKS) : 0;
}

uint32_t mac_ft_quiet_frame(const struct onrp_mac *mac, uint64_t t)
{
	uint64_t d = t > mac->ft.frame0 ? t - mac->ft.frame0 : 0;
	uint32_t f = (uint32_t)((d + ONRP_PHY_FRAME_TICKS - 1U) / ONRP_PHY_FRAME_TICKS);

	while (mac_ft_beacon_in(mac, f) || mac_ft_beacon_in(mac, f + 1U) ||
	       mac_ft_door_frame(mac, f) || f == mac->ft.next_lms) {
		f++;
	}
	return f;
}

/* The next door frame at or after f. */
static uint32_t door_from(const struct onrp_mac *mac, uint32_t f)
{
	uint32_t every = mac->cfg.rach.every_frames;

	return ((f + every - 1U) / every) * every;
}

static uint32_t next_work(const struct onrp_mac *mac)
{
	uint8_t kind;
	uint32_t f = mac_ft_beacon_next(mac, &kind);

	f = ONRP_MIN(f, mac->ft.next_door);
	f = ONRP_MIN(f, mac->ft.next_lms);
	f = ONRP_MIN(f, mac_ft_data_next(mac));
	return ONRP_MIN(f, mac_ft_release_next(mac));
}

void mac_ft_arm(struct onrp_mac *mac)
{
	uint64_t t = mac_ft_frame_time(mac, next_work(mac));
	uint64_t ahead = mac_wake_ahead(mac, ONRP_PHY_OP_TX);
	uint64_t ra = mac_ft_ra_wake(mac); /* data off the allocation (4.7) */

	t = t > ahead ? t - ahead : 0;
	mac->env->timer_start(mac->env->ctx, ra != 0 && ra < t ? ra : t);
}

void mac_ft_work_begin(struct onrp_mac *mac)
{
	struct onrp_mac_ft_state *ft = &mac->ft;

	mac_fmap_build(mac, &ft->fm);
	ft->next_door = 0;
	ft->lms_busy_op = false;
	/* 5.1.3: measure before the first announcement. */
	mac_ft_lms_measure(mac, ft->frame0 - 2U * ONRP_PHY_FRAME_TICKS, UINT32_MAX);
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

	if (mac->state != ONRP_MAC_STATE_BEACON) {
		return;
	}

	uint64_t now = mac_now(mac);
	uint64_t rx_from = mac_earliest(mac, now, ONRP_PHY_OP_RX);
	uint32_t f;

	mac_ft_ra_tick(mac, now);
	f = next_work(mac);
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
		if (mac_ft_frame_time(mac, ft->next_lms) >= mac_earliest(mac, now, ONRP_PHY_OP_RSSI)) {
			mac_ft_lms_measure(mac, mac_ft_frame_time(mac, ft->next_lms), ft->next_lms);
		} else {
			mac->stats.late++;
		}
		ft->next_lms = mac_ft_lms_next(mac, ft->next_lms + 1U);
	}
	mac_ft_release_due(mac, f);
	mac_ft_data_due(mac, now, f);
	mac_ft_child_forget(mac, now);
	/* 5.1.2 step 6: re-measure once scanStatusValid has run out. */
	if (ft->scanned && !ft->rescan && now >= ft->scan_valid_until) {
		mac_ft_scan_start(mac, now, true);
	}
	mac_ft_arm(mac);
}
