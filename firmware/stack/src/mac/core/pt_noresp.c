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
 *    its association; one that says FT Mode is left and made anew. A router
 *    with children keeps its role and asks again after a pause;
 *  - a new association: as on the timer's expiry (5.3.3) — the RACH
 *    resources invalid, FT selection again.
 * Below the bound: a fresh request (next SN / HPC, the latest Beacon
 * Nonce). While requests go out the timer stays as the standard has it
 * (pt_ra.c): 10 s without any RACH IE end the association, a router's with
 * children too — nobody forges that without covering every beacon of the
 * parent, as a jammer does. It stops with the requests: a router that
 * pauses has no random access that could fail.
 *
 * An FT it cannot even ask: its beacons carry no door (as a gateway's do
 * while its channel is busy, 5.1.3, or a stranger's at will), or one the
 * PT's own cell always has the time of (rule T3; the door's frames keep
 * their phase). No request goes, so none is missed, and its beacons are heard:
 * without a limit the PT would follow it for ever, its cell kept. After
 * MAC_ASSOC_MUTE_MS and two Cluster Beacon periods: FT selection again
 * (impl.). After a channel that was busy that long a node is associated up to
 * one search later.
 */

#include <onrp/mac/core.h>

#include "assoc_priv.h"
#include "data_priv.h"

void mac_pt_assoc_noresp(struct onrp_mac *mac, uint64_t now)
{
	struct onrp_mac_pt_assoc *as = &mac->pt->as;
	struct onrp_mac_pt_ra *ra = &mac->pt->ra;

	if (mac->pt->look.trying) {
		mac_pt_try_noresp(mac, now);
		return;
	}
	if (++as->noresp < MAC_ASSOC_NORESP_MAX) {
		mac_pt_assoc_start(mac, now);
		return;
	}
	as->noresp = 0;
	mac_pt_ra_stop(mac);
	ra->fail_running = false;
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
	ra->rach_ok = false;
	mac_pt_search(mac, now);
	mac_assoc_indicate(mac, &a); /* the node: a key change missed? (K2) */
}

bool mac_pt_assoc_mute(struct onrp_mac *mac, uint64_t now)
{
	struct onrp_mac_pt_assoc *as = &mac->pt->as;
	uint64_t limit = ONRP_PHY_MS_TO_TICKS(MAC_ASSOC_MUTE_MS) +
			 2U * (uint64_t)mac->pt->period * ONRP_PHY_FRAME_TICKS;

	if ((as->state != ONRP_MAC_ASSOC_NONE && as->state != ONRP_MAC_ASSOC_RA) ||
	    !mac_pt_assoc_wants(mac)) {
		as->mute_since = 0;
		return false;
	}
	if (as->mute_since == 0) {
		as->mute_since = now;
	}
	if (now - as->mute_since < limit) {
		return false;
	}
	mac_log(mac, ONRP_MAC_LOG_WRN, "PT: no way to ask 0x%08x in %u s: selecting an FT again",
		(unsigned int)mac->pt->ft.long_id, (unsigned int)(limit / ONRP_PHY_MS_TO_TICKS(1000U)));
	mac->pt->ra.rach_ok = false;
	mac_pt_search(mac, now);
	return true;
}
