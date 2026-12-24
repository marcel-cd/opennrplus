// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core, FT: joining open or closed (rule J1).
 *
 * While open, the FT's Network and Cluster Beacons carry the Joining
 * Information IE (TS 103 636-4 6.4.3.17) with the CoJP endpoint, after
 * the Route Info IE (TS 103 874-2 11.2.1 / 11.2.2). Beacons are plain
 * text anyway (S1), as 6.4.2.2 / 6.4.2.3 require with that IE. A plain
 * Association Request may become a pledge only while open (ft_assoc.c).
 * The window always has an end unless the caller asks for "until
 * closed", so a host that goes away does not leave joining open (impl.).
 * Joining Beacons (6.4.2.10) are not sent: the access profile allows
 * the IE in Network and Cluster Beacons instead (TS 103 874-2 10.3.2).
 *
 * A router's FT is open while its parent's is (rule J2: open at a
 * gateway means open in its whole tree). Its PT takes that from the
 * parent's sealed answers, a beacon that says something else makes it ask
 * (S1, pt_word.c); while it is open, every beacon and answer of the parent
 * keeps it open two beacon periods longer, so it ends by itself when the
 * parent goes silent. About one beacon period per level to reach the
 * edge, and to end there.
 */

#include <errno.h>

#include <onrp/cvg/ep.h>
#include <onrp/mac/core.h>

#include "assoc_priv.h"

int onrp_mac_join_open(struct onrp_mac *mac, uint32_t seconds)
{
	if (mac == NULL || mac->env == NULL || !MAC_FT(mac)) {
		return -EINVAL;
	}
	if (seconds == 0U) {
		if (mac->join_until != 0U) {
			mac_log(mac, ONRP_MAC_LOG_INF, "FT: joining closed");
		}
		mac->join_until = 0;
		return 0;
	}
	if (seconds == ONRP_MAC_JOIN_UNTIL_CLOSED) {
		mac->join_until = UINT64_MAX;
		mac_log(mac, ONRP_MAC_LOG_INF, "FT: joining open until closed");
		return 0;
	}
	mac->join_until = mac_now(mac) + ONRP_PHY_MS_TO_TICKS((uint64_t)seconds * 1000U);
	mac_log(mac, ONRP_MAC_LOG_INF, "FT: joining open for %u s", (unsigned int)seconds);
	return 0;
}

uint32_t onrp_mac_join_left_s(const struct onrp_mac *mac)
{
	uint64_t now;

	if (mac == NULL || mac->env == NULL || mac->join_until == 0U) {
		return 0;
	}
	if (mac->join_until == UINT64_MAX) {
		return ONRP_MAC_JOIN_UNTIL_CLOSED;
	}
	now = mac_now(mac);
	if (now >= mac->join_until) {
		return 0;
	}
	return (uint32_t)((mac->join_until - now + ONRP_PHY_MS_TO_TICKS(1000U) - 1U) /
			  ONRP_PHY_MS_TO_TICKS(1000U));
}

bool mac_ft_join_on(struct onrp_mac *mac, uint64_t now)
{
	if (mac->join_until != 0U && now >= mac->join_until) {
		mac->join_until = 0;
		mac_log(mac, ONRP_MAC_LOG_INF, "FT: joining closed (its time is up)");
	}
	return mac->join_until != 0U;
}

void mac_ft_join_follow(struct onrp_mac *ft, bool parent_open, uint64_t until)
{
	if (ft == NULL || !ft->running) {
		return;
	}
	if (parent_open) {
		if (ft->join_until == 0U) {
			mac_log(ft, ONRP_MAC_LOG_INF, "FT: joining open (its parent's)");
		}
		ft->join_until = until;
	} else if (ft->join_until != 0U) {
		ft->join_until = 0;
		mac_log(ft, ONRP_MAC_LOG_INF, "FT: joining closed (its parent's)");
	}
}

void mac_ft_joining_ie(struct onrp_mac_ie_val *v)
{
	*v = (struct onrp_mac_ie_val){.type = ONRP_MAC_IE_JOINING_INFO};
	v->joining_info.n_ep = 1;
	/* Annex A of TS 103 636-5 lists registered endpoints; OpenNR+'s
	 * own, not registered (ep.h, impl.). */
	v->joining_info.ep[0] = ONRP_CVG_EP_COJP;
}

bool mac_joining_cojp(const struct onrp_mac_joining_info *ji)
{
	for (unsigned int i = 0; i < ji->n_ep && i < ONRP_MAC_JOIN_EP_MAX; i++) {
		if (ji->ep[i] == ONRP_CVG_EP_COJP) {
			return true;
		}
	}
	return false;
}
