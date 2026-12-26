// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core, FT: its places for pledges (rule J1; doc/stack/mac.org "Join
 * path"): plain requests in a secured network, joining open or closed —
 * a member that missed a key change comes back this way (K2), its
 * parent cannot tell it from a stranger, the join server does. The link
 * carries the join only.
 *
 * join.max_pledges places, each for join.pledge_time_s at most
 * (ft_child.c). When all are taken the oldest gives way to the next one
 * that asks, but not before KEEP_MS: nobody proves here who it is, and
 * two requests in two minutes from somebody who only holds the places must
 * not keep a node out. A join takes 10 to 20 s, so one that began ends.
 * Refused, a pledge hears in the Reject Timer when the next place opens.
 */

#include <onrp/mac.h>
#include <onrp/mac/codes.h>
#include <onrp/util.h>

#include "data_priv.h"

#define KEEP_MS 30000U

/* The Reject Timer's code for at least `ticks` (6.4.2.5), at most `most`. */
static uint8_t timer_for(uint64_t ticks, uint8_t most)
{
	int32_t s;

	for (uint8_t code = 0; code < most; code++) {
		if (onrp_mac_code_value(ONRP_MAC_CODE_REJECT_TIMER_S, code, &s) == 0 &&
		    ONRP_PHY_MS_TO_TICKS((uint64_t)s * 1000U) >= ticks) {
			return code;
		}
	}
	return most;
}

bool mac_ft_pledge_room(struct onrp_mac *mac, const struct onrp_mac_child *c, uint8_t *timer)
{
	const uint64_t keep = ONRP_PHY_MS_TO_TICKS((uint64_t)KEEP_MS), now = mac_now(mac);
	struct onrp_mac_child *old = NULL;
	unsigned int n = 0;

	if (c != NULL) {
		/* It is one already; nobody downgrades a secured child (S1). */
		return c->sec == ONRP_MAC_LINK_PLAIN;
	}
	for (unsigned int i = 0; i < ONRP_MAC_CHILD_MAX; i++) {
		struct onrp_mac_child *k = &mac->ft->child[i];

		if (k->used && k->sec == ONRP_MAC_LINK_PLAIN && !k->release_pending) {
			old = old == NULL || k->since < old->since ? k : old;
			n++;
		}
	}
	if (n < mac->cfg.join.max_pledges) {
		return true;
	}
	if (old == NULL) {
		return false; /* join.max_pledges 0: none */
	}
	if (now < old->since + keep) {
		*timer = timer_for(old->since + keep - now, *timer);
		return false;
	}
	mac_log(mac, ONRP_MAC_LOG_INF, "pledge 0x%08x here for %u s: gives way to another",
		(unsigned int)old->long_id,
		(unsigned int)((now - old->since) / ONRP_PHY_MS_TO_TICKS(1000U)));
	mac_ft_release_start(mac, old, ONRP_MAC_RELEASE_TERMINATION);
	return true;
}
