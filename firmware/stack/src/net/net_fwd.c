// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * OpenNR+ data service, a router (plan 4.5): its children's uplinks on to
 * its parent (TS 103 636-5 5.2.8.2: "select the DLC entity set serving
 * the connection it has performed association with ... place data to the
 * TX buffer").
 *
 *  - What goes on is the DLC SDU as it came — routing header and CVG PDU,
 *    a segment stays a segment (the CVG runs end to end, 4.3.2), or a
 *    child's Route Register / Route Error (4.5d) — through the buffers of
 *    net_fwdq.c: the Hop-count one higher, the Delay field, a DLC header
 *    of the new link.
 *  - Rule L1, 4 (doc/architecture.org): an uplink from ourselves came back
 *    round a loop; one at its Hop-limit — the source's, else
 *    ONRP_NET_HOP_LIMIT (impl.: the standard's field is for flooding) —
 *    went round one. Dropped, counted; on its own uplink back the router
 *    leaves its parent (onrp_mac_parent_leave(), 4.5c).
 *  - Without a parent (rule H1, 4.5c) they wait in the buffers until their
 *    lifetime is over (net_fwdq.c).
 *  - The buffers are for both directions. All but NET_FWD_MARGIN taken:
 *    "memory full" to the children and to the parent
 *    (onrp_mac_memory_full_set()), until half are free again — the
 *    children hold their uplinks, the parent its downlinks for us (plan
 *    4.8: a long message comes in faster than a slower link below or
 *    above takes it). The margin is for what is on its way when the other
 *    side reads it.
 */

#include <errno.h>
#include <string.h>

#include <onrp/mac/core.h>
#include <onrp/mac/data.h>
#include <onrp/util.h>

#include "net_priv.h"

_Static_assert(ONRP_NET_FWD_LEN == ONRP_MAC_SDU_MAX, "a forwarded SDU is one MAC SDU");

#define NET_FWD_MARGIN 2U /* SDUs on their way when "memory full" is read (impl.) */
_Static_assert(ONRP_NET_FWD_BUFS / 2U + NET_FWD_MARGIN < ONRP_NET_FWD_BUFS,
	       "memory full must be above free again");

/* "Memory full" from all but the margin taken, until half are free (H1). */
void net_fwd_room(struct onrp_net *n)
{
	unsigned int used = 0;
	bool full;

	for (unsigned int i = 0; i < ONRP_NET_FWD_BUFS; i++) {
		used += n->fwd[i].used;
	}
	full = used + NET_FWD_MARGIN >= ONRP_NET_FWD_BUFS;
	if (!full && used > ONRP_NET_FWD_BUFS / 2U) {
		return; /* between the two: as it is */
	}
	if (n->down != NULL) {
		(void)onrp_mac_memory_full_set(n->down, full);
	}
	if (n->up != NULL) {
		(void)onrp_mac_memory_full_set(n->up, full);
	}
}

void onrp_net_router_set(struct onrp_net *n, struct onrp_mac *up, struct onrp_mac *down)
{
	n->up = n->sink ? NULL : up;
	n->down = n->sink ? NULL : down;
}

/* Rule L1, 4 and the hop limit, on an uplink's routing header. */
static int loop_check(struct onrp_net *n, const struct onrp_dlc_route *r)
{
	uint32_t limit = r->hops == ONRP_DLC_HOPS_BOTH ? r->hop_limit : ONRP_NET_HOP_LIMIT;

	if (r->src == n->long_id) {
		n->stats.loop++;
		(void)onrp_mac_parent_leave(n->up); /* rule L1, 4 */
		return -ELOOP;
	}
	if (r->hops != ONRP_DLC_HOPS_NONE && r->hop_count >= limit) {
		n->stats.hop_limit++;
		return -ELOOP;
	}
	return 0;
}

int net_fwd_rx(struct onrp_net *n, const uint8_t *pdu, size_t len, uint64_t now_us)
{
	struct onrp_dlc_pdu p;
	struct onrp_dlc_route r;
	struct onrp_dlc_ext x;
	int err;

	/* Anything else (no routing header, for us, broken) takes the
	 * ordinary way, which counts it. */
	if (onrp_dlc_pdu_decode(pdu, len, &p) != 0 || p.si != ONRP_DLC_SI_COMPLETE ||
	    (!p.routed && !p.ext)) {
		return -ENOENT;
	}
	if (p.ext ? onrp_dlc_ext_decode(p.sdu, p.sdu_len, &x) < 0
		  : onrp_dlc_route_decode(p.sdu, p.sdu_len, &r) < 0) {
		return -ENOENT;
	}
	if (p.ext) {
		r = x.route;
	}
	if (r.dst != NET_LONG_ID_BACKEND) {
		return -ENOENT;
	}
	err = loop_check(n, &r);
	if (err) {
		return err;
	}
	err = net_fwd_put(n, n->up, 0U, p.sdu, p.sdu_len, p.ext, now_us);
	if (err) {
		return err;
	}
	n->stats.fwd_in++;
	return ONRP_NET_FORWARDED;
}
