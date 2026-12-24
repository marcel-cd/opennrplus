// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core, PT: the association's tick — the end of a rejectTime, an FT
 * it cannot ask (pt_noresp.c), the occurrences of the allocation once
 * associated (pt_data.c: the UL when
 * there is something to send, the DL part of the listen occurrences,
 * impl.: every listen_every-th the FT gave,
 * doc/stack/mac.org "Appointments longer than 2.55 s") — and the one
 * timer of the PT: the earliest of its deadlines.
 */

#include <onrp/mac/core.h>
#include <onrp/util.h>

#include "data_priv.h"

void mac_pt_assoc_tick(struct onrp_mac *mac, uint64_t now)
{
	struct onrp_mac_pt_assoc *as = &mac->pt->as;

	if (as->state == ONRP_MAC_ASSOC_HOLD && mac_due(mac, as->hold_until, now)) {
		mac_pt_assoc_hold_over(mac, now);
		return;
	}
	if (mac_pt_assoc_mute(mac, now)) {
		return; /* it searches */
	}
	mac_pt_data_tick(mac, now);
	mac_pt_ra_data_tick(mac, now); /* random access for data */
	mac_pt_win_tick(mac, now);     /* its parent's broadcast window */
	mac_pt_lis_tick(mac, now);     /* always listening */
}

void mac_pt_timer_arm(struct onrp_mac *mac)
{
	const struct onrp_mac_pt_state *pt = mac->pt;
	bool synced = mac->state == ONRP_MAC_STATE_SYNCED;
	/* Only deadlines the timer's handler acts on (and so clears), or a
	 * due one would fire again at once. */
	uint64_t t[] = {
		pt->t_cb,
		synced && pt->ra.job != MAC_RA_NONE && !pt->ra.on_air && !pt->ra.rx_open
			? pt->ra.wake : 0,
		synced && pt->ra.fail_running ? pt->ra.fail_at : 0,
		synced && pt->as.state == ONRP_MAC_ASSOC_HOLD ? pt->as.hold_until : 0,
		synced ? mac_pt_data_wake(mac) : 0,
		synced ? mac_pt_t2_deadline(mac) : 0,
		synced ? mac_pt_ul_deadline(mac) : 0,
		synced ? mac_pt_ra_data_wake(mac) : 0,
		synced ? mac_pt_lis_wake(mac) : 0,
		synced ? mac_pt_win_wake(mac) : 0,
		synced ? mac->pt->look.wake : 0,
		mac_pt_sr_wake(mac),
		mac_pt_orphan_wake(mac, mac_now(mac)), /* H1 */
		mac->wake_at,                  /* onrp_mac_wake_at(): cleared when it fires */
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
