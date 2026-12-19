// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core, PT: Association Requests nobody answers.
 *
 * TS 103 636-4 5.3.4: a response window without a response is a
 * collision — CW doubles, dectRachResourceFailure starts if not running,
 * a new random access. 5.3.3: a Random Access Resource IE stops that
 * timer, and only its expiry ends the attempts (release, FT selection
 * again); 7.3 gives it 10 s. A PT that hears every Cluster Beacon — each
 * with its RACH IE — but never an answer therefore tries for ever (bench:
 * hundreds of requests the parent accepted, every answer lost to the
 * PT). The standard leaves that open; here (impl.) after
 * MAC_ASSOC_NORESP_MAX unanswered requests in a row the PT gives up, and
 * says so once:
 *  - a change of operating mode (pt_route.c): given up — the router role
 *    goes back, the node stops its FT — and the node stays a plain PT on
 *    its association; one that says FT Mode is left and made anew;
 *  - a new association: as on the timer's expiry (5.3.3) — the RACH
 *    resources invalid, FT selection again.
 * Below the bound: a fresh request (next SN / HPC, the latest Beacon
 * Nonce). The timer itself stays as the standard has it (pt_ra.c).
 */

#include <onrp/mac/core.h>

#include "assoc_priv.h"
#include "data_priv.h"

void mac_pt_assoc_noresp(struct onrp_mac *mac, uint64_t now)
{
	struct onrp_mac_pt_assoc *as = &mac->pt->as;
	struct onrp_mac_pt_ra *ra = &mac->pt->ra;

	if (++as->noresp < MAC_ASSOC_NORESP_MAX) {
		mac_pt_assoc_start(mac, now);
		return;
	}
	as->noresp = 0;
	mac_pt_ra_stop(mac);
	if (as->mode_change != MAC_MODE_NONE) {
		mac_pt_mode_give_up(mac, now);
		return;
	}
	const struct onrp_mac_assoc_ind a = {
		.event = ONRP_MAC_ASSOC_UNANSWERED,
		.peer_long_id = mac->pt->ft.long_id,
		.peer_short_id = mac->pt->ft.short_id,
	};

	mac_log(mac, ONRP_MAC_LOG_WRN,
		"PT: 0x%08x answered none of %u Association Requests: selecting an FT again",
		(unsigned int)mac->pt->ft.long_id, MAC_ASSOC_NORESP_MAX);
	ra->fail_running = false;
	ra->rach_ok = false;
	mac_pt_search(mac, now);
	mac_assoc_indicate(mac, &a); /* the node: a key change missed? (K2) */
}
