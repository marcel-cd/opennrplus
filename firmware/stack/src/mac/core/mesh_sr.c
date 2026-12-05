// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core: Selective Source Routing information (TS 103 636-4 5.13,
 * 6.4.3.16; rule D1; plan 4.5d).
 *
 *  - Sent (5.13.2): the sink — an FT without a parent — while
 *    mesh.sr_hop_limit is not 0: its own Long RD ID, Hop-count 0, the
 *    hop limit and the validity code of its configuration. A router:
 *    Hop-count its parent's + 1, its own ID while that is within the
 *    hop limit, else its parent's Source Routing ID copied; nothing
 *    while it has none from its parent. In every Cluster Beacon, and in
 *    each Association Response ("as a unicast to its associated member
 *    RDs": a leaf does not follow the beacons, CB_M 1).
 *  - Received (5.13.3): handed to the routing service
 *    (ONRP_MAC_IND_SOURCE_ROUTING), which registers (-5 5.2.9.3): when
 *    the Sink ID or the Source Routing ID changed, after every new
 *    association (impl.: a sink that restarted lost its table, and its
 *    first level comes back with the same IDs), and each time the
 *    validity runs out.
 */

#include <onrp/mac/codes.h>
#include <onrp/mac/core.h>

#include "data_priv.h"

bool mac_ft_sr(const struct onrp_mac *mac, struct onrp_mac_source_routing *sr)
{
	const struct onrp_mac *pt = mac->ft.follow;

	if (pt == NULL) {
		*sr = (struct onrp_mac_source_routing){.id = mac->long_id,
						       .hop_limit = mac->cfg.mesh.sr_hop_limit,
						       .validity = mac->par.sr_validity_code};
		return sr->hop_limit != 0;
	}
	if (!pt->pt.ft.has_sr || pt->pt.as.state != ONRP_MAC_ASSOC_DONE) {
		return false;
	}
	*sr = pt->pt.ft.sr;
	sr->hop_count = (uint8_t)(sr->hop_count < 255U ? sr->hop_count + 1U : 255U);
	if (sr->hop_count <= sr->hop_limit) {
		sr->id = mac->long_id; /* else the source routing RD above it */
	}
	return true;
}

static uint64_t validity(const struct onrp_mac *mac)
{
	int32_t s = 0;

	(void)onrp_mac_code_value(ONRP_MAC_CODE_SR_VALIDITY_S, mac->pt.ft.sr.validity, &s);
	return ONRP_PHY_MS_TO_TICKS((uint64_t)(s > 0 ? s : 1800) * 1000U);
}

void mac_pt_sr_tick(struct onrp_mac *mac, uint64_t now)
{
	struct onrp_mac_pt_state *pt = &mac->pt;
	bool changed = pt->sr_sink != pt->ft.route_sink || pt->sr_id != pt->ft.sr.id;

	/* A pledge registers nothing: its join link carries the join only
	 * (rule J1); it registers as a member, after the join. */
	if (mac->state != ONRP_MAC_STATE_SYNCED || pt->as.state != ONRP_MAC_ASSOC_DONE ||
	    !pt->ft.has_sr || mac->pledge) {
		return;
	}
	if (!pt->sr_new && !changed && !mac_due(mac, pt->sr_due, now)) {
		return;
	}

	struct onrp_mac_ind ind = {
		.type = ONRP_MAC_IND_SOURCE_ROUTING,
		.sr = {.sink = pt->ft.route_sink,
		       .id = pt->ft.sr.id,
		       .hop_count = pt->ft.sr.hop_count,
		       .refresh = !pt->sr_new && !changed},
	};

	pt->sr_new = false;
	pt->sr_sink = pt->ft.route_sink;
	pt->sr_id = pt->ft.sr.id;
	pt->sr_due = now + validity(mac);
	mac_indicate(mac, &ind);
}

uint64_t mac_pt_sr_wake(const struct onrp_mac *mac)
{
	const struct onrp_mac_pt_state *pt = &mac->pt;

	return mac->state == ONRP_MAC_STATE_SYNCED && pt->as.state == ONRP_MAC_ASSOC_DONE &&
			       pt->ft.has_sr && !mac->pledge
		       ? pt->sr_due
		       : 0;
}
