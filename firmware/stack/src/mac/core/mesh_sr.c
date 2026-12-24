// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core: when a node registers with the sink (rule D1; TS 103 636-5
 * 5.2.9.3).
 *
 * The Source Routing IE (-4 5.13, 6.4.3.16) is not used: none is sent —
 * the sink "may" (5.13.1) — and one received is not read. A node knows
 * from its settings that the sink routes by registered paths (impl.):
 * while mesh.source_routing is on it registers
 *
 *  - after every association (a new parent; a sink that restarted lost
 *    its table),
 *  - when its parent's sink changed,
 *  - after a move that failed (pt_try.c): the FT it asked may count it as
 *    a child, and the sink go by that (net_route.c),
 *  - each mesh.sr_validity_s,
 *
 * and its Route Register names its parent: the routing service is told
 * (ONRP_MAC_IND_SOURCE_ROUTING). The whole tree is routed, there is no
 * hop limit.
 */

#include <onrp/mac/core.h>

#include "data_priv.h"

/* A pledge registers nothing: its join link carries the join only (rule
 * J1); it registers as a member, after the join. */
static bool registers(const struct onrp_mac *mac)
{
	return mac->state == ONRP_MAC_STATE_SYNCED && mac->pt->as.state == ONRP_MAC_ASSOC_DONE &&
	       mac->cfg.mesh.source_routing != 0U && !mac->pledge;
}

void mac_pt_sr_tick(struct onrp_mac *mac, uint64_t now)
{
	struct onrp_mac_pt_state *pt = mac->pt;
	bool changed = pt->sr_sink != pt->ft.route_sink || pt->sr_id != pt->ft.long_id;

	if (!registers(mac)) {
		return;
	}
	if (!pt->sr_new && !changed && !mac_due(mac, pt->sr_due, now)) {
		return;
	}

	struct onrp_mac_ind ind = {
		.type = ONRP_MAC_IND_SOURCE_ROUTING,
		.sr = {.sink = pt->ft.route_sink,
		       .id = pt->ft.long_id,
		       .refresh = !pt->sr_new && !changed},
	};

	pt->sr_new = false;
	pt->sr_sink = pt->ft.route_sink;
	pt->sr_id = pt->ft.long_id;
	pt->sr_due = now + ONRP_PHY_MS_TO_TICKS((uint64_t)mac->cfg.mesh.sr_validity_s * 1000U);
	mac_indicate(mac, &ind);
}

uint64_t mac_pt_sr_wake(const struct onrp_mac *mac)
{
	return registers(mac) ? mac->pt->sr_due : 0;
}
