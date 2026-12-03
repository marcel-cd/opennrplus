// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core, FT: which of its children route (plan 4.5, rule E1;
 * doc/stack/mesh.md section 1). Only a parent makes a child a router.
 *
 *  - A child that may route says so when it associates: its RD
 *    Capability IE names both modes (while its cost allows, mesh_cost.c).
 *  - Once a Cluster Beacon period, while fewer than mesh.routers_per_parent
 *    children route or are asked to — and none gave the role back, which
 *    shows the edge needs none: then routers on need only ("route for
 *    me"; the user's choice b, 2026-12-03) — the FT asks the one at the
 *    edge of its cell: of the children that may route, associated a period at
 *    least and heard well — their UL TBs need 2 transmissions or fewer on
 *    average — the one with the weakest RSSI-2 (impl. of "the ones it
 *    hears weakest but still well").
 *  - The ask: the OpenNR+ route IE in each of its answers to that child
 *    (ft_resp.c) until the child's Association Request says FT Mode
 *    (-4 6.4.2.4, "change operating mode"); not taken up within
 *    ASK_LAPSE it lapses (counted) and the next one is asked. One at a
 *    time. The IE lists the channels near this cell — its own, its
 *    parent's, its routers' (from their FT Mode requests) — for the new
 *    cell to keep off: all cells run on one frame grid, two on a channel
 *    collide (simulator, a hall of 30: a router two levels down took the
 *    gateway's channel; a one-frame scan does not see sparse beacons).
 *  - A child's UL link cost, measured here as the PT measures its own
 *    (A1): each new UL TB counts the transmission its Redundancy Version
 *    names in the order 0, 2, 3, 1 (5.5).
 */

#include <onrp/mac/core.h>
#include <onrp/util.h>

#include "data_priv.h"

#define ASK_LAPSE ONRP_PHY_MS_TO_TICKS(30000)
#define WELL_Q    (2U * 8U * 8U) /* 2 transmissions of 8, × 8 */

void mac_ft_route_take(struct onrp_mac *mac, struct onrp_mac_child *c, const struct mac_updu *u)
{
	c->can_route = u->has_cap && u->cap.op_modes == ONRP_MAC_OP_FT_PT;
	c->cell = u->req.ft_mode ? u->req.next_cluster_channel : 0U;
	if (u->req.ft_mode) {
		if (c->route != ONRP_MAC_ROUTE_ROUTER) {
			mac_log(mac, ONRP_MAC_LOG_INF, "0x%08x routes (FT Mode)",
				(unsigned int)c->long_id);
		}
		c->route = ONRP_MAC_ROUTE_ROUTER;
	} else if (c->route == ONRP_MAC_ROUTE_ROUTER) {
		/* It gave the role back, without a child (mesh.router_idle_s):
		 * routers on need only from now on — the next at the edge
		 * would be idle too (the user's choice b, 2026-12-03). */
		c->route = ONRP_MAC_ROUTE_NONE;
		if (!mac->ft.by_need) {
			mac->ft.by_need = true;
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
	add_ch(r, mac->ft.carrier);
	if (mac->ft.follow != NULL) {
		add_ch(r, mac->ft.follow->pt.ft.carrier); /* its parent's */
	}
	for (unsigned int i = 0; i < ONRP_MAC_CHILD_MAX; i++) {
		if (mac->ft.child[i].used) {
			add_ch(r, mac->ft.child[i].cell); /* its routers' */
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

static bool eligible(const struct onrp_mac *mac, const struct onrp_mac_child *c, uint64_t now,
		     uint64_t settle)
{
	return c->used && c->can_route && c->route == ONRP_MAC_ROUTE_NONE && mac_link_sec(mac, c) &&
	       now - c->since >= settle && c->link_q <= WELL_Q;
}

void mac_ft_route_tick(struct onrp_mac *mac, uint64_t now)
{
	struct onrp_mac_ft_state *ft = &mac->ft;
	uint64_t period = (uint64_t)mac->par.cluster_period_frames * ONRP_PHY_FRAME_TICKS;
	struct onrp_mac_child *edge = NULL;
	unsigned int n = 0;
	bool asked = false;

	if (now < ft->route_next) {
		return;
	}
	ft->route_next = now + period;
	for (unsigned int i = 0; i < ONRP_MAC_CHILD_MAX; i++) {
		struct onrp_mac_child *c = &ft->child[i];

		if (!c->used) {
			continue;
		}
		if (c->route == ONRP_MAC_ROUTE_ASKED && now - c->route_at > ASK_LAPSE) {
			c->route = ONRP_MAC_ROUTE_NONE;
			mac->stats.appoint_lapsed++;
			mac_log(mac, ONRP_MAC_LOG_WRN, "0x%08x did not take up routing",
				(unsigned int)c->long_id);
		}
		n += c->route == ONRP_MAC_ROUTE_ASKED || c->route == ONRP_MAC_ROUTE_ROUTER;
		asked |= c->route == ONRP_MAC_ROUTE_ASKED;
		if (eligible(mac, c, now, period) && (edge == NULL || c->rssi_2 < edge->rssi_2)) {
			edge = c;
		}
	}
	/* One ask at a time: the next learns the channel this one takes. */
	if (edge == NULL || asked || n >= mac->cfg.mesh.routers_per_parent || ft->by_need) {
		return;
	}
	edge->route = ONRP_MAC_ROUTE_ASKED;
	edge->route_at = now;
	mac->stats.appointed++;
	mac_log(mac, ONRP_MAC_LOG_INF, "asks 0x%08x to route (RSSI %d dBm, link %u; %u of %u)",
		(unsigned int)edge->long_id, edge->rssi_2 / 2, (edge->link_q + 4U) / 8U, n + 1U,
		mac->cfg.mesh.routers_per_parent);
}
