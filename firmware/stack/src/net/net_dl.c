// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * OpenNR+ data service, the sink: where a downlink goes (TS 103 636-5
 * 5.2.8.3; rule D1; plan 4.5d).
 *
 *  - A member: to it, routing type 011 (one hop).
 *  - A path known (net_route.c): to its first hop, routing type 100,
 *    the Next Hop Address IEs in front of the routing header (Figure
 *    5.3.3.4-2) — the CVG segment is cut that much shorter.
 *  - Else flooded: to every member in FT mode, routing type 011; the
 *    first through our own transmission buffer (its result is the
 *    caller's), the others as copies through the forward buffers
 *    (net_fwdq.c), made on its first transmission. No router: nowhere.
 */

#include <errno.h>
#include <string.h>

#include <onrp/mac/core.h>
#include <onrp/util.h>

#include "net_priv.h"

int net_dl_plan(struct onrp_net *n, const struct onrp_mac *mac, struct onrp_net_txq *q,
		struct net_dl *dl)
{
	uint32_t first, r[ONRP_ARRAY_SIZE(dl->copy) + 1U];
	int k;

	*dl = (struct net_dl){0};
	if (net_route_path(n, mac, q->dst, &first, dl->hop, &dl->n_hops)) {
		q->peer = first;
		/* Each IE behind its Extension header, and those of the
		 * routing header and the CVG PDU. */
		dl->room = dl->n_hops != 0 ? (size_t)dl->n_hops * 5U + 2U : 0U;
		return 0;
	}
	k = onrp_mac_child_routers(mac, r, (int)ONRP_ARRAY_SIZE(r));
	if (k == 0) {
		return -EHOSTUNREACH;
	}
	dl->flood = true;
	q->peer = r[0];
	for (int i = 1; i < k; i++) {
		dl->copy[dl->n_copies++] = r[i];
	}
	return 0;
}

int net_dl_finish(struct onrp_net *n, struct onrp_mac *mac, const struct net_dl *dl, bool first,
		  uint8_t *pdu, int len, size_t cap)
{
	uint8_t tmp[ONRP_MAC_SDU_MAX];
	struct onrp_dlc_pdu p;
	struct onrp_dlc_ext x = {.kind = ONRP_DLC_EXT_CVG, .n_hops = dl->n_hops};
	int k, h, b;

	if (onrp_dlc_pdu_decode(pdu, (size_t)len, &p) != 0) {
		return -EINVAL;
	}
	if (dl->n_hops == 0) {
		for (int i = 0; first && i < dl->n_copies; i++) {
			(void)net_fwd_put(n, mac, dl->copy[i], p.sdu, p.sdu_len, false,
					  net_now_us(mac));
		}
		n->stats.dl_flooded += first && dl->flood;
		n->stats.dl_routed += first && !dl->flood;
		return len;
	}
	k = onrp_dlc_route_decode(p.sdu, p.sdu_len, &x.route);
	if (k < 0 || cap > sizeof(tmp)) {
		return k < 0 ? k : -EINVAL;
	}
	x.route.type = ONRP_DLC_ROUTE_SOURCE;
	x.cvg = &p.sdu[k];
	x.cvg_len = p.sdu_len - (size_t)k;
	memcpy(x.hop, dl->hop, dl->n_hops * sizeof(x.hop[0]));
	h = onrp_dlc_hdr1_ext_encode(ONRP_DLC_SI_COMPLETE, p.sn, 0, tmp, cap);
	b = h < 0 ? h : onrp_dlc_ext_encode(&x, &tmp[h], cap - (size_t)h);
	if (b < 0) {
		return b;
	}
	memcpy(pdu, tmp, (size_t)(h + b));
	n->stats.dl_routed += first;
	return h + b;
}
