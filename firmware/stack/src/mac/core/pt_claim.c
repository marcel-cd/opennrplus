// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core, the PT of a router: its time while its cell runs, and while
 * the cell's first scan measures (rule T3 a, plans 4.5c, 4.11). With a
 * parent, on its slot, the cell's plan reserves its times (ft_resv.c).
 * Without one — or getting one: searching, a new parent's beacons, random
 * access; or without a slot — every window it opens is time its FT
 * grants (ft_claim.c): a search window in the stretches the cell leaves
 * (pt.c), a beacon window and random access whole or not at all
 * (pt_cb.c, pt_ra_plan.c).
 */

#include <onrp/mac/core.h>

#include "data_priv.h"

bool mac_pt_claims(const struct onrp_mac *mac)
{
	const struct onrp_mac *ft = mac->router_ft;
	const struct onrp_mac_pt_assoc *as = &mac->pt.as;

	/* Its cell runs — or measures on its parent's grid, its first scan
	 * (plan 4.11: a PT without a slot keeps its beacon windows and its
	 * random access through it). */
	return ft != NULL && ft->running &&
	       (ft->state == ONRP_MAC_STATE_BEACON || mac_ft_scan_first(ft)) &&
	       !(mac->state == ONRP_MAC_STATE_SYNCED && as->state == ONRP_MAC_ASSOC_DONE &&
		 as->mode_change == MAC_MODE_NONE && ft->ft.resv[0].valid);
}

bool mac_pt_claim(struct onrp_mac *mac, int kind, uint64_t from, uint64_t until, uint64_t min,
		  uint64_t *t0, uint64_t *t1)
{
	if (!mac_pt_claims(mac)) {
		*t0 = from;
		*t1 = until;
		/* Its FT not started: noted all the same, so a cell that starts
		 * now begins around it (plan 4.11: the appointment came in the
		 * answer to a random access, its window still open, and the
		 * cell's first measurement met it). */
		if (mac->router_ft != NULL && !mac->router_ft->running) {
			mac_ft_claim_note(mac->router_ft, kind, from, until);
		}
		return true; /* the radio is its own */
	}
	return mac_ft_claim(mac->router_ft, kind, from, until, min, t0, t1);
}
