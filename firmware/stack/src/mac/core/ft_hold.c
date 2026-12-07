// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core, the FT of a router without a route (plan 4.5c, rule H1;
 * doc/stack/mesh.org section 5).
 *
 *  - It keeps its cell: beacons with "no route" (ft_follow.c), its
 *    children answered and their time kept. Its data service keeps their
 *    uplinks while it has room (net_fwd.c) and says when it has none:
 *    "memory full", the RD Status IE (-4 6.4.3.13) in every answer while
 *    so; a child then holds its SDUs back (pt_harq.c).
 *  - After mesh.orphan_hold_s without a route — at once without a child
 *    — it lets its children go: an Association Release to each, cause
 *    "not operating in FT mode" (-4 6.4.2.6, Table 6.4.2.6-1: 12), in
 *    its next listen occurrence. Once none is left, or after
 *    keepalive.forget_after UL periods (one that did not get it forgets
 *    this cell by then), its PT has the node stop it (pt_route.c).
 *  - A route back before that: nothing happens; one back while it lets
 *    go: the releases already planned still go.
 */

#include <errno.h>

#include <onrp/mac/core.h>
#include <onrp/util.h>

#include "data_priv.h"

void mac_ft_hold_tick(struct onrp_mac *mac, uint64_t now)
{
	struct onrp_mac_ft_state *ft = &mac->ft;
	uint64_t hold = ONRP_PHY_MS_TO_TICKS((uint64_t)mac->cfg.mesh.orphan_hold_s * 1000U);
	int n = mac_ft_child_count(mac);

	if (ft->follow == NULL || ft->noroute_at == 0) {
		ft->letgo_at = 0;
		return;
	}
	if (ft->letgo_at != 0 || (n > 0 && now - ft->noroute_at < hold)) {
		return;
	}
	mac_log(mac, ONRP_MAC_LOG_INF, "router: no route for %u s, lets its %d child(ren) go (H1)",
		(unsigned int)((now - ft->noroute_at) / ONRP_PHY_MS_TO_TICKS(1000)), n);
	mac_ft_let_go(mac, now);
}

void mac_ft_let_go(struct onrp_mac *mac, uint64_t now)
{
	struct onrp_mac_ft_state *ft = &mac->ft;

	if (ft->noroute_at == 0) {
		ft->noroute_at = now != 0 ? now : 1U; /* and says so from now on */
		ft->last_cost = ft->route_cost;
		ft->route_cost = ONRP_MAC_ROUTE_COST_NO;
	}
	ft->letgo_at = now;
	mac->stats.let_go++;
	for (unsigned int i = 0; i < ONRP_MAC_CHILD_MAX; i++) {
		struct onrp_mac_child *c = &ft->child[i];

		if (c->used && !c->release_pending && c->alloc.valid) {
			mac_ft_release_start(mac, c, ONRP_MAC_RELEASE_NOT_FT);
		}
	}
}

bool mac_ft_let_go_done(const struct onrp_mac *mac, uint64_t now)
{
	const struct onrp_mac_ft_state *ft = &mac->ft;
	uint64_t bound = (uint64_t)mac->cfg.keepalive.forget_after * mac_ul_period_ticks(mac);

	return ft->letgo_at != 0 &&
	       (mac_ft_child_count(mac) == 0 || now - ft->letgo_at >= bound);
}

/* A child's uplink says its memory is full, or no longer (-4 6.4.3.13):
 * its downlinks wait here meanwhile (mac_ft_dl_build()). */
void mac_ft_child_held(struct onrp_mac *mac, struct onrp_mac_child *c, bool held)
{
	struct onrp_mac_child_data *d = &c->d;

	if (d->held == held) {
		return;
	}
	d->held = held;
	mac_log(mac, ONRP_MAC_LOG_INF, "0x%08x %s", (unsigned int)c->long_id,
		held ? "has no room: its SDUs wait" : "has room again");
	mac_ft_resp_prepare(mac, c); /* its next answer: with its TB, or without */
	if (!held && c->lk.always_listen && d->dl_state == MAC_DL_READY) {
		d->dl_try = mac_now(mac); /* at once, by the FT's timer (ft_ra.c) */
	}
}

int onrp_mac_memory_full_set(struct onrp_mac *mac, bool full)
{
	if (mac == NULL) {
		return -EINVAL;
	}
	if (mac->role == ONRP_MAC_ROLE_PT) {
		if (full != mac->pt.mem_full) {
			mac->pt.mem_full = full; /* the next uplink says so (pt_harq.c) */
			mac_log(mac, ONRP_MAC_LOG_INF, "PT: memory %s", full ? "full" : "free again");
		}
		return 0;
	}
	if (full != mac->ft.mem_full) {
		mac->ft.mem_full = full;
		mac_log(mac, ONRP_MAC_LOG_INF, "FT: memory %s", full ? "full" : "free again");
	}
	return 0;
}
