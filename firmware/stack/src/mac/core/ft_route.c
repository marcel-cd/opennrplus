// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core, FT: which of its children route (rule E1;
 * doc/stack/mesh.org section 1). Only a parent makes a child a router.
 *
 *  - A child that may route says so when it associates: its RD
 *    Capability IE names both modes (while its cost allows, mesh_cost.c).
 *  - Once a Cluster Beacon period, while fewer than mesh.routers_per_parent
 *    children route or are asked to — and none gave the role back, which
 *    shows the edge needs none: then routers on need only (below) — the
 *    FT asks the one at the edge of its cell: of the children that may route, associated a period at
 *    least and heard well — their UL TBs need 2 transmissions or fewer on
 *    average — the one with the weakest RSSI-2 (impl. of "the ones it
 *    hears weakest but still well").
 *  - The ask: the OpenNR+ route IE in each of its answers to that child
 *    (ft_resp.c) until the child's Association Request says FT Mode
 *    (-4 6.4.2.4, "change operating mode"); not taken up within
 *    keepalive.forget_after UL periods — the child sends at least once
 *    each, so it had as many answers — it lapses (counted) and the next
 *    one is asked: a child that lapsed (its app refused, it found no
 *    channel) is passed over until every other one had its turn, else
 *    the weakest child would be asked for ever and the cell never grow
 *    (impl.; found with the simulator). One at a time. The IE lists the channels near this cell — its own, its
 *    parent's, its routers' (from their FT Mode requests) — for the new
 *    cell to keep off: all cells run on one frame grid, two on a channel
 *    collide (simulator, a hall of 30: a router two levels down took the
 *    gateway's channel; a one-frame scan does not see sparse beacons).
 *  - On need first: a child
 *    that passed on a node's "route for me" (pt_ask.c) within the last
 *    two periods, and is eligible as above, is asked before the edge —
 *    of several, the one that heard the asker best — also after a router
 *    gave the role back. A pledge's ask (plain) only while joining is
 *    open (J1). One router per asker: its asks count no more while the
 *    child made for it is asked or routes (the asker has not found it
 *    yet, or cannot join there); without a child that one gives the role
 *    back (mesh.router_idle_s), then they count again. The limit holds:
 *    at it, the parent waits until a router without children gives the
 *    role back (impl., instead of taking the role from it: the design's
 *    "need beats spare").
 *  - A child's UL link cost, measured here as the PT measures its own
 *    (A1): each new UL TB counts the transmission its Redundancy Version
 *    names in the order 0, 2, 3, 1 (5.5).
 */

#include <onrp/mac/core.h>
#include <onrp/util.h>

#include "data_priv.h"

#define WELL_Q (2U * 8U * 8U) /* 2 transmissions of 8, × 8 */

bool mac_ft_route_refuses(const struct onrp_mac *mac, const struct onrp_mac_child *c,
			  uint32_t long_id)
{
	const struct onrp_mac *pt = mac->ft->follow;

	/* Rule L1, 1: never its own parent as a child; and no new child
	 * while it says "no route" (one that chose it before). */
	return pt != NULL && ((pt->pt->as.state == ONRP_MAC_ASSOC_DONE && pt->pt->ft.long_id == long_id) ||
			      (c == NULL && mac->ft->noroute_at != 0));
}

void mac_ft_route_take(struct onrp_mac *mac, struct onrp_mac_child *c, const struct mac_updu *u)
{
	c->can_route = u->has_cap && u->cap.op_modes == ONRP_MAC_OP_FT_PT;
	c->cell = c->ft_mode ? u->req.next_cluster_channel : 0U;
	if (c->ft_mode) {
		if (c->route != ONRP_MAC_ROUTE_ROUTER) {
			mac_log(mac, ONRP_MAC_LOG_INF, "0x%08x routes (FT Mode)",
				(unsigned int)c->long_id);
		}
		c->route = ONRP_MAC_ROUTE_ROUTER;
	} else if (c->route == ONRP_MAC_ROUTE_ROUTER) {
		/* It gave the role back, without a child (mesh.router_idle_s):
		 * routers on need only from now on — the next at the edge
		 * would be idle too. */
		c->route = ONRP_MAC_ROUTE_NONE;
		if (!mac->ft->by_need) {
			mac->ft->by_need = true;
			mac_log(mac, ONRP_MAC_LOG_INF,
				"0x%08x gave its role back: routers on need only",
				(unsigned int)c->long_id);
		}
	} else if (c->route == ONRP_MAC_ROUTE_ENDING) {
		c->route = ONRP_MAC_ROUTE_NONE; /* PT only again, as asked */
	}
	if (c->link_q == 0) {
		c->link_q = 16U * 8U; /* 2 transmissions until measured (A1) */
	}
}

uint8_t mac_ft_route_ie(const struct onrp_mac_child *c)
{
	return c->route == ONRP_MAC_ROUTE_ASKED ? 1U : c->route == ONRP_MAC_ROUTE_ENDING ? 2U : 0U;
}

static void add_ch(struct onrp_mac_route_ie *r, uint16_t ch)
{
	for (uint8_t i = 0; i < r->n_ch; i++) {
		if (r->ch[i] == ch) {
			return;
		}
	}
	if (ch != 0 && r->n_ch < ONRP_MAC_ROUTE_CH_MAX) {
		r->ch[r->n_ch++] = ch;
	}
}

void mac_ft_route_channels(const struct onrp_mac *mac, struct onrp_mac_route_ie *r)
{
	*r = (struct onrp_mac_route_ie){0};
	add_ch(r, mac->ft->carrier);
	if (mac->ft->mv_on) {
		add_ch(r, mac->ft->mv_carrier); /* where its cell goes (F1) */
	}
	if (mac->ft->follow != NULL) {
		add_ch(r, mac->ft->follow->pt->ft.carrier); /* its parent's */
	}
	for (unsigned int i = 0; i < ONRP_MAC_CHILD_MAX; i++) {
		if (mac->ft->child[i].used) {
			add_ch(r, mac->ft->child[i].cell); /* its routers' */
		}
	}
}

void mac_ft_link_count(struct onrp_mac_child *c, uint8_t rv)
{
	static const uint8_t place[4] = {0, 3, 1, 2}; /* RV 0, 1, 2, 3: transmission 1, 4, 2, 3 */
	int32_t sample = (int32_t)((place[rv & 3U] + 1U) * 8U * 8U);
	int32_t q = (int32_t)c->link_q;

	c->link_q = (uint16_t)(q != 0 ? q + (sample - q) / 8 : sample);
}

/* Not while it transfers or waits for its turn: its cell's start —
 * a scan of the channels, an association in FT Mode — would end its
 * transfer and its link; it asks again after (pt_xfer.c). */
static bool eligible(const struct onrp_mac *mac, const struct onrp_mac_child *c, uint64_t now,
		     uint64_t settle)
{
	return c->used && c->can_route && !c->route_lapsed && c->route == ONRP_MAC_ROUTE_NONE &&
	       c->xfer == ONRP_MAC_XFER_NONE && mac_link_sec(mac, c) && now - c->since >= settle &&
	       c->link_q <= WELL_Q;
}

void mac_ft_route_ask(struct onrp_mac *mac, struct onrp_mac_child *c,
		      const struct onrp_mac_ask_ie *ask, uint64_t now)
{
	if (ask->plain ? mac_ft_child_find(mac, ask->asker) != NULL
		       : onrp_mac_child_is(mac, ask->asker)) {
		return; /* it found this cell meanwhile */
	}
	for (unsigned int i = 0; i < ONRP_MAC_CHILD_MAX; i++) {
		const struct onrp_mac_child *r = &mac->ft->child[i];

		if (r->used && r->route != ONRP_MAC_ROUTE_NONE && r->route_for == ask->asker) {
			return; /* it has its router (one per asker) */
		}
	}
	c->ask_at = now;
	c->ask_for = ask->asker;
	c->ask_rssi = ask->rssi_dbm;
	c->ask_plain = ask->plain;
}

/* c passed an ask on within fresh that this FT may act on. */
static bool asked_for(const struct onrp_mac *mac, const struct onrp_mac_child *c, uint64_t now,
		      uint64_t fresh)
{
	return c->ask_at != 0 && now - c->ask_at <= fresh &&
	       (!c->ask_plain || onrp_mac_join_left_s(mac) > 0);
}

void mac_ft_route_tick(struct onrp_mac *mac, uint64_t now)
{
	struct onrp_mac_ft_state *ft = mac->ft;
	uint64_t period = (uint64_t)mac->par.cluster_period_frames * ONRP_PHY_FRAME_TICKS;
	struct onrp_mac_child *edge = NULL, *need = NULL;
	uint64_t lapse = (uint64_t)mac->cfg.keepalive.forget_after * mac_ul_period_ticks(mac);
	unsigned int n = 0;
	bool asked = false, lapsed = false;

	if (now < ft->route_next) {
		return;
	}
	ft->route_next = now + period;
	for (unsigned int i = 0; i < ONRP_MAC_CHILD_MAX; i++) {
		struct onrp_mac_child *c = &ft->child[i];

		if (!c->used) {
			continue;
		}
		if (c->route == ONRP_MAC_ROUTE_ASKED && now - c->route_at > lapse + period) {
			c->route = ONRP_MAC_ROUTE_NONE;
			c->route_lapsed = true;
			mac->stats.appoint_lapsed++;
			mac_log(mac, ONRP_MAC_LOG_WRN, "0x%08x did not take up routing",
				(unsigned int)c->long_id);
		}
		n += c->route == ONRP_MAC_ROUTE_ASKED || c->route == ONRP_MAC_ROUTE_ROUTER;
		asked |= c->route == ONRP_MAC_ROUTE_ASKED;
		lapsed |= c->route_lapsed;
		if (!eligible(mac, c, now, period)) {
			continue;
		}
		if (edge == NULL || c->rssi_2 < edge->rssi_2) {
			edge = c;
		}
		if (asked_for(mac, c, now, 2U * period) &&
		    (need == NULL || c->ask_rssi > need->ask_rssi)) {
			need = c;
		}
	}
	if (edge == NULL && lapsed && !asked) {
		/* Everyone who may route had a turn: theirs comes again. */
		for (unsigned int i = 0; i < ONRP_MAC_CHILD_MAX; i++) {
			ft->child[i].route_lapsed = false;
		}
	}
	/* One ask at a time: the next learns the channel this one takes.
	 * By need only (a router gave the role back): only for an ask. */
	edge = need != NULL ? need : ft->by_need ? NULL : edge;
	if (edge == NULL || asked || n >= mac->cfg.mesh.routers_per_parent) {
		return;
	}
	edge->route = ONRP_MAC_ROUTE_ASKED;
	edge->route_at = now;
	edge->route_for = need != NULL ? edge->ask_for : 0U;
	edge->ask_at = 0;
	/* Its answer is built ahead (ft_resp.c): anew, with the ask — else
	 * the child heard it only at its uplink after the next one. Only an
	 * answer that carries a T2 correction too: the new cell's scan may
	 * cost the child beacons, and one whose grid its parent's answers
	 * do not keep yet (just associated) lost its parent over three. */
	if (edge->d.t2_valid) {
		mac_ft_resp_prepare(mac, edge);
	}
	mac->stats.appointed++;
	mac->stats.appointed_need += need != NULL;
	if (need != NULL) {
		mac_log(mac, ONRP_MAC_LOG_INF, "asks 0x%08x to route for 0x%08x (heard at %d dBm)",
			(unsigned int)edge->long_id, (unsigned int)edge->ask_for, edge->ask_rssi);
		return;
	}
	mac_log(mac, ONRP_MAC_LOG_INF, "asks 0x%08x to route (RSSI %d dBm, link %u; %u of %u)",
		(unsigned int)edge->long_id, edge->rssi_2 / 2, (edge->link_q + 4U) / 8U, n + 1U,
		mac->cfg.mesh.routers_per_parent);
}
