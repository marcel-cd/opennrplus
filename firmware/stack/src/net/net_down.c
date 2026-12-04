// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * OpenNR+ data service, a router: downlinks on to its children (TS 103
 * 636-5 5.2.8.3; rule D1; plan 4.5d). A downlink from its parent that is
 * not its own:
 *
 *  - Next Hop Address IEs (Selective Source Routing): the first one is a
 *    member — it goes, the rest on to that child. Not a member: all go,
 *    the downlink is flooded below, and a Route Error ("next hop lost",
 *    the address) goes to the backend.
 *  - None (flooding, or the end of a source route): to the destination
 *    if it is a member, else to every member in FT mode (Routers keep no
 *    routes, D1: no Cached Downlink Routing); none: discarded.
 *  - Through the buffers of net_fwdq.c (Hop-count + 1, the Delay field,
 *    the link's DLC header); one Hop-count at ONRP_NET_HOP_LIMIT stops
 *    (impl.: a tree has no circle, a stale path could).
 */

#include <errno.h>
#include <string.h>

#include <onrp/mac/core.h>

#include "net_priv.h"

#define ROUTERS_MAX 8

static int put(struct onrp_net *n, uint32_t child, const struct onrp_dlc_ext *x, uint64_t now_us)
{
	uint8_t buf[ONRP_NET_FWD_LEN];
	int len = onrp_dlc_ext_encode(x, buf, sizeof(buf));

	return len < 0 ? len : net_fwd_put(n, n->down, child, buf, (size_t)len, true, now_us);
}

static void route_error(struct onrp_net *n, uint32_t next, uint64_t now_us)
{
	uint8_t buf[32];
	struct onrp_dlc_ext e = {.kind = ONRP_DLC_EXT_ROUTE_ERR,
				 .err_reason = ONRP_DLC_ERR_NEXT_LOST,
				 .err_addr = next};
	int len;

	if (net_route_for(n, NET_LONG_ID_BACKEND, ONRP_CVG_EP_COJP, &e.route) != 0) {
		return; /* COJP: QoS signalling */
	}
	len = onrp_dlc_ext_encode(&e, buf, sizeof(buf));
	if (len > 0 && net_fwd_put(n, n->up, 0U, buf, (size_t)len, true, now_us) == 0) {
		n->stats.route_err++;
	}
}

/* Every member in FT mode gets a copy; how many did. */
static int flood(struct onrp_net *n, const struct onrp_dlc_ext *x, uint64_t now_us)
{
	uint32_t r[ROUTERS_MAX];
	int k = onrp_mac_child_routers(n->down, r, ROUTERS_MAX), sent = 0;

	for (int i = 0; i < k; i++) {
		sent += put(n, r[i], x, now_us) == 0;
	}
	n->stats.dl_flooded += sent != 0;
	return sent;
}

int net_down_rx(struct onrp_net *n, const uint8_t *pdu, size_t len, uint64_t now_us)
{
	struct onrp_dlc_pdu p;
	struct onrp_dlc_ext x;
	int k;

	if (onrp_dlc_pdu_decode(pdu, len, &p) != 0 || p.si != ONRP_DLC_SI_COMPLETE ||
	    (!p.routed && !p.ext)) {
		return -ENOENT;
	}
	if (p.ext) {
		if (onrp_dlc_ext_decode(p.sdu, p.sdu_len, &x) != 0) {
			return -ENOENT;
		}
	} else {
		x = (struct onrp_dlc_ext){.kind = ONRP_DLC_EXT_CVG};
		k = onrp_dlc_route_decode(p.sdu, p.sdu_len, &x.route);
		if (k < 0) {
			return -ENOENT;
		}
		x.cvg = &p.sdu[k];
		x.cvg_len = p.sdu_len - (size_t)k;
	}
	if (x.route.src != NET_LONG_ID_BACKEND || x.kind != ONRP_DLC_EXT_CVG ||
	    (x.n_hops == 0 && x.route.dst == n->long_id)) {
		return -ENOENT; /* not a downlink, or ours */
	}
	if (x.route.hops != ONRP_DLC_HOPS_NONE && x.route.hop_count >= ONRP_NET_HOP_LIMIT) {
		n->stats.hop_limit++;
		return -ELOOP;
	}
	if (x.n_hops != 0) {
		uint32_t next = x.hop[0];

		if (onrp_mac_child_is(n->down, next)) {
			x.n_hops--;
			memmove(&x.hop[0], &x.hop[1], x.n_hops * sizeof(x.hop[0]));
			k = put(n, next, &x, now_us);
			n->stats.dl_fwd += k == 0;
			return k == 0 ? ONRP_NET_FORWARDED : k;
		}
		route_error(n, next, now_us); /* 5.2.8.3: the IEs go, flooded */
		x.n_hops = 0;
	}
	if (onrp_mac_child_is(n->down, x.route.dst)) {
		k = put(n, x.route.dst, &x, now_us);
		n->stats.dl_fwd += k == 0;
		return k == 0 ? ONRP_NET_FORWARDED : k;
	}
	if (flood(n, &x, now_us) == 0) {
		n->stats.not_ours++; /* only leaves, none of them it: discarded */
		return -EHOSTUNREACH;
	}
	return ONRP_NET_FORWARDED;
}
