// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core, PT: its parent's broadcast window (rules R2, M1).
 *
 *  - Taken from a Resource Allocation IE in a DL TB of its parent (TS
 *    103 636-4 6.4.3.3): Allocation Type DL, Add 1, Repeat 001 with
 *    Repetition 1 — every frame from the one its SFN names after the
 *    frame it came in; its DL part, start and length. Anything else with
 *    Add 1 is not a window of ours (impl.).
 *  - Ends: on an IE with Add 0 (it replaces all allocations, 6.4.3.3; the
 *    parent restates the slot, or sends Release all for a child without
 *    one) — while the window is on, such an IE ends it and leaves the
 *    slot as it is (impl.: a move the parent repeats in every answer
 *    takes effect with the next); when the association goes (5.8.6); and
 *    by itself after MAC_WIN_IDLE_S without a broadcast (impl.: a lost
 *    end must not keep a low-power node listening). After that the next
 *    IE that restates its slot is that end, not a move.
 *  - What comes in it (pt_win_rx.c): PLCF type 1, its parent's Short RD
 *    ID; the RD Broadcasting header with its parent's Long RD ID, opened
 *    against the window's own counter (replays refused, 5.9.1.3); its SDU
 *    up as ONRP_MAC_IND_DATA with broadcast set.
 *  - A router: its cell keeps the window's time free (ft_win.c, T3).
 */

#include <errno.h>

#include <onrp/mac/core.h>
#include <onrp/util.h>

#include "data_priv.h"

static void router(struct onrp_mac *mac)
{
	if (MAC_CELL(mac) != NULL) {
		mac_ft_win_parent(MAC_CELL(mac)); /* T3: its cell keeps it free */
	}
}

void mac_pt_win_take(struct onrp_mac *mac, const struct onrp_mac_res_alloc *r, uint32_t f,
		     uint64_t now)
{
	struct onrp_mac_pt_win *w = &mac->pt->win;
	uint8_t len = (uint8_t)(r->res[0].len_slots ? 2U * r->res[0].length : r->res[0].length);
	uint8_t d = (uint8_t)(r->sfn_value - mac_pt_frame_sfn(mac, f));
	bool was = w->on;

	if (r->alloc_type != ONRP_MAC_ALLOC_DL || r->repeat != ONRP_MAC_REPEAT_FRAMES ||
	    r->repetition != 1U || !r->sfn || r->id || len == 0U ||
	    (uint32_t)r->res[0].start_subslot + len > ONRP_PHY_SUBSLOTS_PER_FRAME) {
		return;
	}
	if (was && w->start == r->res[0].start_subslot && w->len == len) {
		w->heard_at = now; /* told again */
		return;
	}
	mac_pt_win_before(mac, 0); /* an RX for the old place goes */
	w->on = true;
	w->stale = false;
	w->start = r->res[0].start_subslot;
	w->len = len;
	w->first = f + (d != 0U ? d : 256U);
	w->next = w->first;
	w->heard_at = now;
	w->wake = 0;
	if (!was) {
		onrp_sec_rx_init(&w->rx); /* a new window: its counter from the first */
	}
	mac_log(mac, ONRP_MAC_LOG_INF,
		"PT: 0x%08x's broadcast window: subslots %u-%u every frame from frame %u",
		(unsigned int)mac->pt->ft.long_id, w->start, w->start + w->len - 1U,
		(unsigned int)w->first);
	router(mac);
}

/* r restates the slot the PT has (its DL / UL parts and Repetition). */
bool mac_pt_own_slot(const struct onrp_mac *mac, const struct onrp_mac_res_alloc *r)
{
	const struct onrp_mac_pt_assoc *as = &mac->pt->as;

	if (r->alloc_type == ONRP_MAC_ALLOC_RELEASE_ALL) {
		return !as->alloc.valid;
	}
	return r->alloc_type == ONRP_MAC_ALLOC_DL_UL && as->alloc.valid &&
	       r->res[0].start_subslot == as->dl_start && r->res[1].start_subslot == as->ul_start &&
	       r->res[1].length == as->len && r->repetition == as->alloc.repeat;
}

bool mac_pt_win_end(struct onrp_mac *mac, const struct onrp_mac_res_alloc *r)
{
	struct onrp_mac_pt_win *w = &mac->pt->win;

	if (w->on) {
		mac_pt_win_drop(mac, "its parent ended it");
		w->stale = false;
		return true;
	}
	if (w->stale && mac_pt_own_slot(mac, r)) {
		w->stale = false; /* the end it had not heard */
		return true;
	}
	return false;
}

void mac_pt_win_drop(struct onrp_mac *mac, const char *why)
{
	struct onrp_mac_pt_win *w = &mac->pt->win;

	if (!w->on) {
		return;
	}
	mac_pt_win_before(mac, 0); /* its RX goes */
	w->on = false;
	w->wake = 0;
	mac_log(mac, ONRP_MAC_LOG_INF, "PT: broadcast window of 0x%08x ends: %s",
		(unsigned int)mac->pt->ft.long_id, why);
	router(mac);
}

void mac_pt_win_rx(struct onrp_mac *mac, const struct onrp_phy_rx_info *rx, uint64_t now)
{
	struct onrp_mac_pt_win *w = &mac->pt->win;
	struct mac_dpdu_rx dp;
	int err;

	if (!w->on || rx->truncated || rx->plcf.type != ONRP_PHY_PLCF_TYPE_1 ||
	    rx->plcf.transmitter_id != mac->pt->ft.short_id) {
		return;
	}
	err = mac_dpdu_open(mac, &w->rx, mac->pt->ft.long_id, !mac_sec_on(mac), rx->data, rx->len,
			    &dp);
	if (err == -EALREADY) {
		mac->stats.replay++;
		return;
	}
	if (err != 0 || dp.hdr.type != ONRP_MAC_HDR_RD_BROADCAST) {
		mac->stats.sec_err += err != 0 && err != -ENOMSG;
		return; /* a beacon (the always-listening RX), or not its */
	}
	if (dp.secured) {
		onrp_sec_rx_accept(&w->rx, dp.hpc, dp.hdr.sn);
	}
	w->heard_at = now;
	w->got++;
	mac->stats.rx++;
	if (dp.sdu == NULL) {
		return;
	}

	const struct onrp_mac_ind ind = {
		.type = ONRP_MAC_IND_DATA,
		.data = {
			.peer_long_id = mac->pt->ft.long_id,
			.peer_short_id = mac->pt->ft.short_id,
			.flow = ONRP_MAC_IE_UP_FLOW1,
			.rssi_2 = rx->rssi_2,
			.snr = rx->snr,
			.tx_power_dbm = (int8_t)onrp_phy_tx_power_dbm(rx->plcf.tx_power),
			.broadcast = true,
			.sdu = dp.sdu,
			.len = dp.sdu_len,
		},
	};

	mac->stats.data.rx++;
	mac_indicate(mac, &ind);
}
