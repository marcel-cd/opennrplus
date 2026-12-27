// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core, PT: routing on its parent's word (rule E1).
 *
 *  - The parent's route IE (in its answers, ft_route.c): asked to route
 *    and it still may (mesh_cost.c), it indicates ONRP_MAC_IND_ROUTE —
 *    the node starts its FT, which chooses its channel; asked to stop, it
 *    indicates that too and the node stops its FT.
 *  - Whether its FT runs is what it tells its parent: when that differs
 *    from what its association said, a new Association Request with setup
 *    cause "change operating mode" (-4 6.4.2.4) — FT Mode with the FT's
 *    channel and beacons, or PT only — by random access (5.8.4). For a
 *    fresh Beacon Nonce it follows the parent's Cluster Beacons again
 *    meanwhile; it keeps its slot, its link and its queue until the
 *    answer (pt_resp.c: the new slot then, nothing else restarts). Before
 *    its cell's first beacon, so the radio has room (rule T3). Refused,
 *    or never answered (pt_noresp.c): the change is off, the role goes
 *    back.
 *  - Nonce and door come from plain beacons, so a stranger's can spoil the
 *    request (S1, impl.). Refused for its nonce ("security error"), it
 *    goes again with the next beacon's, MAC_MODE_ERRS_MAX times in a row,
 *    then again after assoc.reject_time_s; so does an unanswered one of a
 *    router with children. Its association and its cell stand meanwhile.
 */

#include <errno.h>
#include <stdint.h>

#include <onrp/mac/core.h>
#include <onrp/util.h>

#include "data_priv.h"

static void indicate(struct onrp_mac *mac, bool route)
{
	const struct onrp_mac_ind ind = {
		.type = ONRP_MAC_IND_ROUTE,
		.route = {.route = route, .parent_long_id = mac->pt->ft.long_id},
	};

	mac_indicate(mac, &ind);
}

void mac_pt_route_ie(struct onrp_mac *mac, const struct onrp_mac_route_ie *ie)
{
	struct onrp_mac_pt_assoc *as = &mac->pt->as;
	bool route = ie->route;

	if (route) {
		as->avoid = *ie; /* the channels near its parent, for its cell */
	}
	/* One that may not route (any more) lets the ask lapse; so does one
	 * whose cell could not scan for its channel, while that ask may stand. */
	if (route == as->appointed ||
	    (route && (!mac_pt_can_route(mac) || mac_now(mac) < as->ask_off))) {
		return;
	}
	as->appointed = route;
	as->had_child = false;
	mac->stats.appointed += route;
	mac_log(mac, ONRP_MAC_LOG_INF, "PT: 0x%08x %s", (unsigned int)mac->pt->ft.long_id,
		route ? "makes it a router" : "ends its routing");
	if (route) {
		mac_pt_lis_stop(mac); /* the radio's gaps are its FT's now (T3) */
	}
	indicate(mac, route);
}

/* How long its cell waits without a child (E1): mesh.router_idle_s. Made
 * for a node that asked (the route IE's Need), it waits for its first
 * child at least the longest pause between search passes and two passes
 * (E1): the asker's pass may have gone by its
 * channel before the cell opened, then pause up to
 * mesh.search_pause_max_s; within that it comes by once more. */
static uint64_t idle_limit(const struct onrp_mac *mac)
{
	const struct onrp_mac_pt_assoc *as = &mac->pt->as;
	uint64_t t = ONRP_PHY_MS_TO_TICKS((uint64_t)mac->cfg.mesh.router_idle_s * 1000U);
	uint64_t need = ONRP_PHY_MS_TO_TICKS((uint64_t)mac->cfg.mesh.search_pause_max_s * 1000U) +
			2U * mac_pt_search_pass(mac);

	return as->avoid.need && !as->had_child ? ONRP_MAX(t, need) : t;
}

/* A child of its cell, 0 none. */
static uint32_t a_child(const struct onrp_mac *ft)
{
	for (unsigned int i = 0; i < ONRP_MAC_CHILD_MAX; i++) {
		if (ft->ft->child[i].used) {
			return ft->ft->child[i].long_id;
		}
	}
	return 0;
}

/* Its cell without a child for idle_limit(): the role back — the node
 * stops its FT, the mode change says PT only. */
static bool idle(struct onrp_mac *mac, const struct onrp_mac *ft, uint64_t now)
{
	struct onrp_mac_pt_assoc *as = &mac->pt->as;

	if (ft->state != ONRP_MAC_STATE_BEACON || mac_ft_child_count(ft) > 0) {
		as->had_child |= mac_ft_child_count(ft) > 0;
		if (mac->routed_for == 0U) {
			mac->routed_for = a_child(ft);
		}
		as->idle_since = 0;
		return false;
	}
	if (as->idle_since == 0) {
		as->idle_since = now;
	}
	return now - as->idle_since >= idle_limit(mac);
}

void mac_pt_mode_tick(struct onrp_mac *mac, uint64_t now)
{
	struct onrp_mac_pt_assoc *as = &mac->pt->as;
	const struct onrp_mac *ft = MAC_CELL(mac);
	/* Its cell routes once its scan chose a channel (ft.c clears the old
	 * one at a start): earlier, the request would go into the scan's
	 * windows (simulator, gateway restart). */
	bool routes = ft != NULL && ft->running && ft->ft->carrier != 0;

	if (routes && as->ft_mode && as->mode_change == MAC_MODE_NONE && idle(mac, ft, now)) {
		as->appointed = false;
		as->idle_since = 0;
		mac->routed_for = 0; /* no one to ask for after a restart */
		mac->stats.gave_back++;
		mac_log(mac, ONRP_MAC_LOG_INF, "PT: no child for %u s, gives the role back",
			(unsigned int)(idle_limit(mac) / ONRP_PHY_MS_TO_TICKS(1000U)));
		indicate(mac, false);
		return;
	}

	/* Its cell changed the channel (rule F1): the parent keeps its own
	 * and its other routers' cells off it, so it is told again. */
	bool cell = routes && as->ft_mode && as->told_cell != ft->ft->carrier;

	if (as->state != ONRP_MAC_ASSOC_DONE || as->mode_change != MAC_MODE_NONE ||
	    mac->pt->look.trying || /* told after it, or the new parent is */
	    (routes == as->ft_mode && !cell) || now < as->mode_at) {
		return;
	}
	as->mode_change = MAC_MODE_WANT;
	mac_log(mac, ONRP_MAC_LOG_INF, "PT: tells 0x%08x %s", (unsigned int)mac->pt->ft.long_id,
		cell ? "its cell's new channel" : routes ? "it routes" : "it no longer routes");
	mac_pt_cb_resume(mac, now); /* a fresh Beacon Nonce, the RACH IE */
}

/* The change is off: an appointment goes back, the node stops its FT. */
static void role_back(struct onrp_mac *mac)
{
	struct onrp_mac_pt_assoc *as = &mac->pt->as;

	as->mode_change = MAC_MODE_NONE;
	as->mode_errs = 0;
	if (as->appointed) {
		as->appointed = false;
		indicate(mac, false);
	}
}

/* Not now: mac_pt_mode_tick() begins it again after the pause. */
static void mode_pause(struct onrp_mac *mac, uint64_t now)
{
	struct onrp_mac_pt_assoc *as = &mac->pt->as;

	as->mode_change = MAC_MODE_NONE;
	as->mode_errs = 0;
	as->mode_at = now + ONRP_PHY_MS_TO_TICKS((uint64_t)mac->cfg.assoc.reject_time_s * 1000U);
	mac_log(mac, ONRP_MAC_LOG_WRN, "PT: 0x%08x does not take the change: again in %u s",
		(unsigned int)mac->pt->ft.long_id, mac->cfg.assoc.reject_time_s);
}

void mac_pt_mode_rejected(struct onrp_mac *mac, uint8_t cause, uint64_t now)
{
	struct onrp_mac_pt_assoc *as = &mac->pt->as;

	if (cause == ONRP_MAC_REJECT_SECURITY_ERROR) {
		if (++as->mode_errs < MAC_MODE_ERRS_MAX) {
			as->mode_change = MAC_MODE_WANT; /* with the next beacon's nonce */
		} else {
			mode_pause(mac, now);
		}
		return;
	}
	mac_log(mac, ONRP_MAC_LOG_WRN, "PT: 0x%08x refused the change",
		(unsigned int)mac->pt->ft.long_id);
	role_back(mac);
}

void mac_pt_mode_give_up(struct onrp_mac *mac, uint64_t now)
{
	struct onrp_mac_pt_assoc *as = &mac->pt->as;
	const struct onrp_mac *ft = MAC_CELL(mac);

	if (ft != NULL && ft->running && mac_ft_child_count(ft) > 0) {
		mode_pause(mac, now);
		return;
	}
	mac_log(mac, ONRP_MAC_LOG_WRN,
		"PT: 0x%08x answered none of %u requests to change the mode: it stays a plain PT",
		(unsigned int)mac->pt->ft.long_id, MAC_ASSOC_NORESP_MAX);
	role_back(mac);
	/* (impl.) Its association still says FT Mode (its cell's
	 * new channel, or the role it gave back): its parent counts it a
	 * router — left (5.8.6) and made anew, as what it is now. */
	if (as->state == ONRP_MAC_ASSOC_DONE && as->ft_mode) {
		mac_pt_assoc_release(mac, now);
	}
}

/* Its FT cannot go on: looked at each second while it says "no route" or
 * waits for a frame to scan in (the PT's own timer may sleep through a
 * search pause). */
static bool cell_watched(const struct onrp_mac *ft)
{
	return ft->running && (ft->ft->noroute_at != 0 || ft->ft->scan_wait);
}

/* The longest its parent's ask stands (ft_route.c): keepalive.forget_after
 * UL periods and a Cluster Beacon period, looked at once a period. */
static uint64_t ask_stands(const struct onrp_mac *mac)
{
	return (uint64_t)mac->cfg.keepalive.forget_after * mac_ul_period_ticks(mac) +
	       2U * (uint64_t)mac_ft_parent_period(mac) * ONRP_PHY_FRAME_TICKS;
}

/* ... and the node stops it. Rule H1 (ft_hold.c): it let its children go.
 * Or its first scan could not run, MAC_SCAN_TRIES times (ft_scan.c: no
 * whole frame free of this PT's times): no cell, and the role goes back as
 * for lack of children (E1). The ask that led here comes with its parent's
 * answers until it lapses: none is taken up before that (the cell would
 * start and stop for as long); then its parent may ask it, or another
 * child, again. */
void mac_pt_orphan_tick(struct onrp_mac *mac, uint64_t now)
{
	struct onrp_mac_pt_state *pt = mac->pt;
	const struct onrp_mac *ft = MAC_CELL(mac);
	bool no_cell;

	if (ft == NULL || !cell_watched(ft)) { /* a leaf has none: folds away */
		pt->orphan_poll = 0;
		return;
	}
	if (pt->orphan_poll != 0 && !mac_due(mac, pt->orphan_poll, now)) {
		return;
	}
	/* The node stops the FT on its own thread, a moment later: not told
	 * again before a second (before, at every poll meanwhile, ~40 times). */
	pt->orphan_poll = now + ONRP_PHY_MS_TO_TICKS(1000);
	no_cell = mac_ft_scan_gave_up(ft);
	if (!no_cell && !mac_ft_let_go_done(ft, now)) {
		return;
	}
	if (no_cell) {
		mac->stats.gave_back += pt->as.appointed;
		pt->as.ask_off = now + ask_stands(mac);
	}
	pt->as.appointed = false;
	mac_log(mac, ONRP_MAC_LOG_INF, "PT: its cell %s: the node stops it",
		no_cell ? "could not scan for its channel, the role goes back"
			: "let its children go");
	indicate(mac, false);
}

uint64_t mac_pt_orphan_wake(const struct onrp_mac *mac, uint64_t now)
{
	const struct onrp_mac *ft = MAC_CELL(mac);

	if (ft == NULL || !cell_watched(ft)) {
		return 0;
	}
	return mac->pt->orphan_poll != 0 ? mac->pt->orphan_poll : now;
}

/* Associated (not a mode change): a node its cell routed for — it lost
 * its parent, or the node restarted — so an ask for it goes up with the
 * next uplink, as if heard: its parent decides as for any ask
 * (ft_route.c), and the children find the cell again in their next
 * search. Below any ask heard on air (RSSI -128). Kept until the role is
 * given back for lack of children (impl.). */
void mac_pt_route_again(struct onrp_mac *mac)
{
	struct onrp_mac_pt_state *pt = mac->pt;

	if (mac->routed_for == 0U || pt->as.appointed || pt->as.ft_mode ||
	    !mac_pt_can_route(mac) || mac->cfg.mesh.routers_per_parent == 0U) {
		return;
	}
	if (!pt->ask_pending) {
		pt->ask = (struct onrp_mac_ask_ie){.asker = mac->routed_for, .rssi_dbm = INT8_MIN};
		pt->ask_pending = true;
	}
	mac_log(mac, ONRP_MAC_LOG_INF, "PT: routed for 0x%08x before: asks to route again",
		(unsigned int)mac->routed_for);
}

int onrp_mac_routed_for_set(struct onrp_mac *mac, uint32_t long_id)
{
	if (mac == NULL) {
		return -EINVAL;
	}
	mac->routed_for = long_id;
	return 0;
}

uint32_t onrp_mac_routed_for(const struct onrp_mac *mac)
{
	return mac != NULL ? mac->routed_for : 0U;
}
