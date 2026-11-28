// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core, PT: while associated it listens in the DL part of its listen
 * occurrences (impl.: every alloc.listen_every.battery-th occurrence for
 * the battery class, every one otherwise; doc/stack/mac.md
 * "Appointments longer than 2.55 s") — where the FT can reach it, e.g.
 * with an Association Release (5.8.6). Also the end of a rejectTime and
 * the one timer of the PT: the earliest of its deadlines.
 */

#include <onrp/mac/core.h>
#include <onrp/util.h>

#include "assoc_priv.h"

#define S ((uint64_t)ONRP_PHY_SUBSLOT_TICKS)

/* Listen occurrences (impl.): the DL part of every listen_every-th one. */
static void listen_plan(struct onrp_mac *mac, uint64_t now)
{
	struct onrp_mac_pt_assoc *as = &mac->pt.as;
	uint64_t earliest = mac_earliest(mac, now, ONRP_PHY_OP_RX) + mac->env->margin;
	uint32_t f = mac_alloc_next(&as->alloc, mac_pt_frame_of(mac, earliest) + 1U);
	uint64_t clo, chi;
	bool cb = mac_pt_cb_window(mac, &clo, &chi);

	for (int i = 0; i < 64; i++, f = mac_alloc_next(&as->alloc, f + 1U)) {
		uint64_t t = mac_pt_frame_start(mac, f) + as->dl_start * S - MAC_RX_GUARD_TICKS;

		if (mac_alloc_listen(&as->alloc, f) && t > earliest &&
		    (!cb || t + 4U * S < clo || t > chi)) {
			as->listen_frame = f;
			as->listen_wake = t - mac_wake_ahead(mac, ONRP_PHY_OP_RX);
			return;
		}
	}
	as->listen_wake = 0;
}

void mac_pt_assoc_tick(struct onrp_mac *mac, uint64_t now)
{
	struct onrp_mac_pt_assoc *as = &mac->pt.as;

	if (as->state == ONRP_MAC_ASSOC_HOLD && mac_due(mac, as->hold_until, now)) {
		mac_pt_assoc_hold_over(mac, now);
		return;
	}
	if (as->state != ONRP_MAC_ASSOC_DONE || as->listen_open) {
		return;
	}
	if (as->listen_wake == 0) {
		listen_plan(mac, now);
	}
	if (as->listen_wake != 0 && mac_due(mac, as->listen_wake, now)) {
		const struct onrp_phy_rx rx = {
			.start_time = mac_pt_frame_start(mac, as->listen_frame) + as->dl_start * S -
				      MAC_RX_GUARD_TICKS,
			.handle = MAC_HANDLE(mac, MAC_H_PT_LISTEN, ++as->listen_seq),
			/* the DL part, room for a longer PDU, guard both sides */
			.duration = (uint32_t)((as->len + 2U) * S + 2U * MAC_RX_GUARD_TICKS),
			.carrier = mac->pt.ft.carrier,
			.mode = ONRP_PHY_RX_SEMICONTINUOUS,
			.receiver_filter = onrp_phy_short_id(mac->env->phy),
		};

		as->listen_wake = 0;
		as->listen_open = onrp_phy_rx(mac->env->phy, &rx) == 0;
	}
}

void mac_pt_listen_on_evt(struct onrp_mac *mac, const struct onrp_phy_evt *evt)
{
	struct onrp_mac_pt_assoc *as = &mac->pt.as;

	if (MAC_H_SEQ(evt->handle) != (as->listen_seq & 0xFFFFFFU)) {
		return;
	}
	if (evt->type == ONRP_PHY_EVT_RX) {
		mac_pt_assoc_on_rx(mac, &evt->rx, false);
	} else if (evt->type == ONRP_PHY_EVT_OP_DONE) {
		as->listen_open = false;
		mac_pt_assoc_tick(mac, evt->time);
		mac_pt_timer_arm(mac);
	}
}

void mac_pt_timer_arm(struct onrp_mac *mac)
{
	const struct onrp_mac_pt_state *pt = &mac->pt;
	bool synced = mac->state == ONRP_MAC_STATE_SYNCED;
	/* Only deadlines the timer's handler acts on (and so clears), or a
	 * due one would fire again at once. */
	uint64_t t[] = {
		pt->t_cb,
		synced && pt->ra.job != MAC_RA_NONE && !pt->ra.on_air && !pt->ra.rx_open
			? pt->ra.wake : 0,
		synced && pt->ra.fail_running ? pt->ra.fail_at : 0,
		synced && pt->as.state == ONRP_MAC_ASSOC_HOLD ? pt->as.hold_until : 0,
		synced && !pt->as.listen_open ? pt->as.listen_wake : 0,
	};
	uint64_t at = 0;

	for (size_t i = 0; i < ONRP_ARRAY_SIZE(t); i++) {
		if (t[i] != 0 && (at == 0 || t[i] < at)) {
			at = t[i];
		}
	}
	if (at != 0) {
		mac->env->timer_start(mac->env->ctx, at);
	} else {
		mac->env->timer_stop(mac->env->ctx);
	}
}
