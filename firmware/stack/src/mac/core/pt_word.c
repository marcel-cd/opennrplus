// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core, PT: what it believes of its parent (rule S1).
 *
 * Beacons are plain text (rule S1; TS 103 636-4 6.4.2.2, 6.4.2.3 demand it
 * with the Joining Information IE), so anyone can send one in the parent's
 * name. The parent's answers to its uplinks are sealed (ft_word.c). On a
 * link with MAC security and a slot (impl.):
 *
 *  - The parent's Short RD ID and HARQ feedback delay are its Association
 *    Response's (pt_resp.c).
 *  - Once an answer carried the parent's Route Info IE, the link is
 *    vouched for: route cost, sink and a channel change (F1) come from the
 *    answers alone. So do, once an answer said them, whether joining is
 *    open (J2) and the Cluster Beacon period: a parent that does not say
 *    these sealed (older firmware) goes on saying them in its beacons.
 *  - A beacon that says something else is a hint: the PT sends a
 *    keep-alive in its next occurrence, and in the ones after until a
 *    control answer came (the answers in the update's transfer slot are
 *    data blocks, ft_xtx.c). Not for another cost: it moves with every
 *    repeat on the way to the sink, and the answer to the next uplink
 *    brings it, a keep-alive's at the latest. "No route" (L1), or a route
 *    again, is a hint. A parent that does not say joining sealed
 *    does not renew its answer right before the uplink either: the first
 *    one is of the uplink before, so it is asked for two. The PT opens one
 *    window a Cluster Beacon period, so a stranger's beacons cost it one
 *    uplink a period, two with such a parent. A HARQ delay that differs
 *    asks nothing: no answer says it.
 *  - Time, SFN, the RACH IE and the Beacon Nonce still come from beacons.
 *
 * Before that, and with a parent that never gives its route sealed, the
 * beacons say the rest; on a link without security or slot, all of it.
 */

#include <onrp/mac/core.h>

#include "data_priv.h"
#include "mesh_priv.h"

bool mac_pt_sealed(const struct onrp_mac *mac)
{
	const struct onrp_mac_pt_assoc *as = &mac->pt->as;

	return mac_sec_on(mac) && as->state == ONRP_MAC_ASSOC_DONE && as->alloc.valid;
}

bool mac_pt_vouched(const struct onrp_mac *mac)
{
	return mac_pt_sealed(mac) && mac->pt->d.vouched;
}

/* A router's cell joins while its parent's does (J2): two beacon periods
 * from t on, so it ends by itself when the parent goes silent. In 64 bits:
 * two periods of 32 s (Table 6.4.2.2-1) are more ticks than 32 bits hold. */
static void join_follow(struct onrp_mac *mac, uint64_t t)
{
	const struct onrp_mac_pt_state *pt = mac->pt;

	if (pt->as.state == ONRP_MAC_ASSOC_DONE) {
		mac_ft_join_follow(MAC_CELL(mac), pt->ft.joining,
				   t + (2U * (uint64_t)pt->period + 1U) * ONRP_PHY_FRAME_TICKS);
	}
}

/* There is a route by the beacon and none by the answers, or the reverse. */
static bool other_route(const struct onrp_mac_pt_state *pt, uint16_t cost, uint32_t sink)
{
	return sink != pt->ft.route_sink || (cost >= ONRP_MAC_ROUTE_COST_NO) !=
						    (pt->ft.route_cost >= ONRP_MAC_ROUTE_COST_NO);
}

/* The beacon names a channel change the PT does not know of. */
static bool other_channel(const struct onrp_mac_pt_state *pt,
			  const struct onrp_mac_cluster_beacon *cb)
{
	return cb->next_channel && cb->next_cluster_channel != 0U &&
	       cb->next_cluster_channel != (pt->mv_on ? pt->mv_carrier : pt->ft.carrier);
}

void mac_pt_word_beacon(struct onrp_mac *mac, const struct mac_beacon *b,
			const struct onrp_phy_rx_info *rx)
{
	struct onrp_mac_pt_state *pt = mac->pt;
	uint16_t cost = b->has_route ? b->route.route_cost : ONRP_MAC_ROUTE_COST_NONE;
	uint32_t sink = b->has_route ? b->route.sink_addr : 0U;
	uint32_t period = mac_pt_period_frames(b->cb.cb_period, pt->period);
	bool vouched = mac_pt_vouched(mac);
	bool said = vouched && pt->d.join_said;

	if (!vouched || !pt->d.cb_said) {
		pt->period = period;
	}
	if (!said) {
		pt->ft.joining = b->joining;
	}
	if (!vouched) {
		pt->ft.route_cost = cost;
		pt->ft.route_sink = sink;
	} else if (rx->plcf.transmitter_id != pt->ft.short_id ||
		   other_route(pt, cost, sink) || other_channel(pt, &b->cb) ||
		   period != pt->period || b->joining != pt->ft.joining) {
		pt->d.hint = said ? 1U : 2U;
	}
	if (!mac_pt_sealed(mac)) {
		pt->ft.short_id = rx->plcf.transmitter_id;
	}
	if (!said || pt->ft.joining) {
		join_follow(mac, rx->stf_time); /* it is still there: open goes on */
	}
}

void mac_pt_word_answer(struct onrp_mac *mac, const struct mac_dpdu_rx *dp,
			const struct onrp_phy_rx_info *rx)
{
	struct onrp_mac_pt_state *pt = mac->pt;
	struct onrp_mac_pt_data *d = &pt->d;

	if (dp->has_route_info && dp->route_info.sink_addr != 0U) {
		pt->ft.route_sink = dp->route_info.sink_addr;
		/* The CDC's number (C1): no beacon carries it. */
		pt->ft.app_seq = dp->route_info.app_seq;
	}
	if (dp->secured && dp->has_route_info && dp->route_info.sink_addr != 0U) {
		pt->ft.route_cost = dp->route_info.route_cost;
		if (!d->vouched) {
			d->vouched = true;
			/* A change still to come is a beacon's word: this answer
			 * names a real one (F1). */
			pt->mv_on &= mac_pt_carrier(mac, rx->stf_time) != pt->ft.carrier;
		}
	}
	if (dp->has_cb) {
		mac_pt_chmove_take(mac, &dp->cb, rx->stf_time); /* F1 */
	}
	if (!dp->secured) {
		return;
	}
	if (dp->has_cb && !dp->cb.next_channel) {
		/* Not a channel change's: its Time to next is the change. */
		d->cb_said = true;
		mac_pt_cb_told(mac, &dp->cb, rx->stf_time);
	}
	if (dp->has_t2 && dp->t2.joining != ONRP_MAC_JOINING_NOT_SAID) {
		d->join_said = true;
		pt->ft.joining = dp->t2.joining == ONRP_MAC_JOINING_OPEN;
		join_follow(mac, rx->stf_time);
	}
	if (rx->plcf.format == ONRP_PHY_FMT_NO_HARQ && d->hint != 0U) {
		d->hint--; /* a control answer (ft_resp.c): asked and told */
	}
}
