// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core: the airtime of a link (plan 4.7, <onrp/mac/airtime.h>).
 *
 *  FT  chooses for a child from its Association Request (6.4.2.4: Power
 *      Const, FT Mode) and whether it joins (a pledge, 4.3b): the app's
 *      selector, else default; the profile's link with the configuration's
 *      values, checked here — length 0 the network's (struct
 *      onrp_mac_fixed), any within the PDU buffers at the MCS (else the
 *      longest that fits), listen_every at least 1.
 *  PT  takes what the FT sends in its Association Response: the Resource
 *      Allocation IE (Repetition, Length; 6.4.3.3) and the OpenNR+
 *      airtime IE (<onrp/mac/ie.h>) with the link's MCS (plan 4.10). An
 *      FT without that IE: every allocation listened to, never always
 *      listening, the beacon's MCS (impl.).
 */

#include <onrp/mac/core.h>
#include <onrp/phy.h>
#include <onrp/util.h>

#include "assoc_priv.h"

void mac_airtime_link(const struct onrp_mac *mac, const struct onrp_airtime_who *who,
		      const struct onrp_airtime_profile **pol, struct onrp_airtime_link *lk)
{
	const struct onrp_airtime_profile *p = onrp_airtime_select(who);

	onrp_mac_cfg_airtime_link(&mac->cfg, p, lk);
	if (lk->length == ONRP_AIRTIME_LENGTH_NETWORK) {
		lk->length = mac->env->fixed.part_len; /* plan 4.10 */
	}
	if (lk->length < ONRP_MAC_PART_MIN || lk->length > ONRP_MAC_PART_MAX) {
		lk->length = ONRP_MAC_PART_MIN;
	}
	while (lk->length > ONRP_MAC_PART_MIN &&
	       onrp_phy_tbs_bytes(mac->par.mcs, lk->length) > (int)ONRP_MAC_TB_MAX) {
		lk->length--;
	}
	lk->listen_every = lk->listen_every != 0 ? lk->listen_every : 1U;
	*pol = p;
}

bool mac_airtime_same(const struct onrp_airtime_link *a, const struct onrp_airtime_link *b)
{
	return a->repetition == b->repetition && a->length == b->length &&
	       a->listen_every == b->listen_every && a->always_listen == b->always_listen;
}

void mac_pt_link_take(struct onrp_mac *mac, const struct mac_updu *u)
{
	struct onrp_airtime_link *lk = &mac->pt.lk;
	const struct onrp_mac_res_alloc *r = &u->alloc;

	*lk = (struct onrp_airtime_link){.length = ONRP_MAC_PART_MIN, .listen_every = 1};
	if (u->has_airtime) {
		lk->length = u->airtime.length;
		lk->listen_every = u->airtime.listen_every != 0 ? u->airtime.listen_every : 1U;
		lk->always_listen = u->airtime.always_listen;
		/* Plan 4.10: the link's MCS, at most our highest. */
		mac->par.mcs = (uint8_t)ONRP_MIN(u->airtime.mcs, mac->env->fixed.mcs);
	}
	if (u->has_alloc) {
		lk->repetition = r->repetition;
		lk->length = (uint8_t)(r->res[1].len_slots ? 2U * r->res[1].length
							  : r->res[1].length);
	}
	if (lk->length < ONRP_MAC_PART_MIN || lk->length > ONRP_MAC_PART_MAX) {
		lk->length = ONRP_MAC_PART_MIN;
	}
}
