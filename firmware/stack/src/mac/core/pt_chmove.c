// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core, PT: its parent's cell changes the channel (rule F1; TS 103
 * 636-4 6.4.2.3). The Cluster Beacon IE of its FT — by unicast in an
 * answer, or in a beacon while no sealed answer vouches for the link (S1,
 * pt_word.c) — names the Next Cluster Channel and the Time to next: the
 * start of the first Cluster Beacon period there, "relative to the start
 * of the transmission of the physical layer packet containing this field"
 * (Table 6.4.2.2-1). Kept as a frame of the FT's in our count, so T2's
 * corrections move it with the grid; every later announcement renews it.
 * From that frame every operation is on the new channel
 * (mac_pt_carrier()): its slot, its random access, its listening, the
 * Cluster Beacon windows. Link, keys, HARQ and queue go on. A PT that
 * heard no announcement loses its parent as ever and searches (its
 * parent's old channel first, then all).
 */

#include <onrp/mac/core.h>
#include <onrp/util.h>

#include "data_priv.h"
#include "mesh_priv.h"

/* An operation this close before the change is the new period's (a
 * window opens early by its guard). */
#define EARLY_TICKS (2U * ONRP_PHY_SUBSLOT_TICKS)

void mac_pt_chmove_take(struct onrp_mac *mac, const struct onrp_mac_cluster_beacon *cb,
			uint64_t t0)
{
	struct onrp_mac_pt_state *pt = mac->pt;
	uint64_t at;
	uint32_t f;

	if (mac->state != ONRP_MAC_STATE_SYNCED || !cb->next_channel || !cb->time_to_next ||
	    cb->next_cluster_channel == 0U || cb->next_cluster_channel == pt->ft.carrier) {
		return;
	}
	at = t0 + ONRP_PHY_US_TO_TICKS(cb->time_to_next_us);
	/* The frame that starts there (its STF to within our grid's error). */
	f = mac_pt_frame_of(mac, at + ONRP_PHY_FRAME_TICKS / 2U);
	if (!pt->mv_on || pt->mv_carrier != cb->next_cluster_channel) {
		mac_log(mac, ONRP_MAC_LOG_INF,
			"PT: the cell of 0x%08x changes from channel %u to %u in %u ms",
			(unsigned int)pt->ft.long_id, pt->ft.carrier, cb->next_cluster_channel,
			(unsigned int)(cb->time_to_next_us / 1000U));
	}
	pt->mv_on = true;
	pt->mv_carrier = cb->next_cluster_channel;
	pt->mv_frame = f;
}

uint16_t mac_pt_carrier(const struct onrp_mac *mac, uint64_t t)
{
	const struct onrp_mac_pt_state *pt = mac->pt;

	return pt->mv_on && t + EARLY_TICKS >= mac_pt_frame_start(mac, pt->mv_frame)
		       ? pt->mv_carrier
		       : pt->ft.carrier;
}

void mac_pt_chmove_tick(struct onrp_mac *mac, uint64_t now)
{
	struct onrp_mac_pt_state *pt = mac->pt;
	uint16_t was = pt->ft.carrier;

	if (!pt->mv_on) {
		return;
	}
	if (mac->state != ONRP_MAC_STATE_SYNCED) {
		pt->mv_on = false; /* it lost that parent first */
		return;
	}
	/* A frame later: nothing of the frame before is planned any more. */
	if (now < mac_pt_frame_start(mac, pt->mv_frame + 1U)) {
		return;
	}
	pt->ft.carrier = pt->mv_carrier;
	pt->parent_carrier = pt->mv_carrier;
	pt->mv_on = false;
	for (uint8_t i = 0; i < pt->n_cand; i++) {
		if (pt->cand[i].long_id == pt->ft.long_id) {
			pt->cand[i].carrier = pt->ft.carrier;
		}
	}
	mac->stats.ch_moves++;
	mac_log(mac, ONRP_MAC_LOG_INF, "PT: with 0x%08x on channel %u now (was %u)",
		(unsigned int)pt->ft.long_id, pt->ft.carrier, was);
}
