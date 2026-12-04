// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core, route cost (rule A1; doc/stack/mesh.org section 3; plan 4.5b).
 *
 *  - A link costs 8 per transmission its radio blocks need: the PT counts
 *    the transmissions of every TB it ends (HARQ: 1 + retransmissions,
 *    one more when given up) and averages them, each TB 1/8. Not used yet
 *    it is assumed to need 2 (16), 3 (24) when its beacon is weak — within
 *    6 dB of the quality line: unknown is never better than known.
 *  - A node's cost through an FT: the FT's route cost (its Route Info IE)
 *    + the link's + the node's own cost (mesh.own_cost, the
 *    application's: 255 never routes). At most 254 — 255 is "no route"
 *    (section 4); through an FT that says so: none either.
 *  - mesh.cost = hops: every link 8.
 *  - May route (rule E1): a PT with an FT beside it (a router-capable
 *    node), own cost below 255, its cost through its parent at most
 *    mesh.router_max_cost.
 */

#include <errno.h>

#include <onrp/mac/core.h>
#include <onrp/util.h>

#include "data_priv.h"

#define TX_COST       8U
#define LINK_UNKNOWN  16U
#define LINK_WEAK     24U
#define AVG_SHIFT     3 /* each TB 1/8 */

int onrp_mac_own_cost_set(struct onrp_mac *mac, uint8_t cost)
{
	if (mac == NULL) {
		return -EINVAL;
	}
	mac->own_cost = cost;
	return 0;
}

static bool hops(const struct onrp_mac *mac)
{
	return mac->cfg.mesh.cost == ONRP_MAC_COST_HOPS;
}

uint8_t mac_link_estimate(const struct onrp_mac *mac, const struct onrp_mac_ft_seen *ft)
{
	if (hops(mac)) {
		return TX_COST;
	}
	return (uint8_t)(mac_pt_ft_weak(ft) ? LINK_WEAK : LINK_UNKNOWN);
}

void mac_pt_link_count(struct onrp_mac *mac, uint32_t transmissions)
{
	struct onrp_mac_pt_state *pt = &mac->pt;
	int32_t sample = (int32_t)(ONRP_MIN(transmissions, 31U) * TX_COST * 8U);

	if (pt->link_q != 0) {
		int32_t q = (int32_t)pt->link_q;

		pt->link_q = (uint16_t)(q + (sample - q) / (1 << AVG_SHIFT));
	}
}

uint8_t mac_pt_link_cost(const struct onrp_mac *mac)
{
	if (hops(mac)) {
		return TX_COST;
	}
	return mac->pt.link_q != 0 ? (uint8_t)ONRP_MIN((mac->pt.link_q + 4U) / 8U, 254U)
				   : mac_link_estimate(mac, &mac->pt.ft);
}

uint16_t mac_pt_cost_through(const struct onrp_mac *mac, const struct onrp_mac_ft_seen *ft,
			     bool measured)
{
	uint32_t link = measured ? mac_pt_link_cost(mac) : mac_link_estimate(mac, ft);

	if (ft->route_cost >= ONRP_MAC_ROUTE_COST_NO) {
		return ONRP_MAC_ROUTE_COST_NONE; /* no IE, or "no route" (L1) */
	}
	return (uint16_t)ONRP_MIN(ft->route_cost + link + mac->own_cost, 254U);
}

bool mac_pt_can_route(const struct onrp_mac *mac)
{
	return mac->role == ONRP_MAC_ROLE_PT && mac->router_ft != NULL && mac->own_cost < 255U &&
	       mac_pt_cost_through(mac, &mac->pt.ft, mac->pt.link_q != 0) <=
		       mac->cfg.mesh.router_max_cost;
}
