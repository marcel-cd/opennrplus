// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * OpenNR+ data service: from a parent to its own children, once — the
 * update's pass (doc/stack/update.org, "Several children at once"; rule
 * M1, local).
 *
 *  - Sent: routing type 101, hop-limited flooding (TS 103 636-5
 *    5.2.8.4.1), Hop-count 1 and Hop-limit 1, Dest_Add 001 (to broadcast,
 *    the source present: this node); DLC service type 0 (5.2.3: no
 *    sequence number, no repeat — a broadcast has no feedback); CVG
 *    service type 2, one complete SDU — into the broadcast window of its
 *    FT (<onrp/mac/win.h>), once. The gateway and a router alike.
 *  - Received from its parent's window only (the MAC takes only its
 *    parent's broadcasts): delivered with src the parent's Long RD ID and
 *    dst 0xFFFFFFFF on its endpoint; passed on by none (its Hop-limit).
 *    No Duplicate Removal (impl.): the window refuses replays (-4
 *    5.9.1.3), and the receiver keeps each octet once.
 */

#include <errno.h>
#include <string.h>

#include <onrp/mac/core.h>
#include <onrp/mac/data.h>

#include "net_priv.h"

static void route(const struct onrp_net *n, struct onrp_dlc_route *r, uint8_t seq)
{
	*r = (struct onrp_dlc_route){
		.qos = ONRP_DLC_QOS_LOW,
		.hops = ONRP_DLC_HOPS_BOTH,
		.hop_count = 1, /* 5.2.8.4.1 "hop count to 1" */
		.hop_limit = 1, /* its children only */
		.dest_add = ONRP_DLC_ADDR_TO_BROADCAST,
		.type = ONRP_DLC_ROUTE_LOCAL_FLOOD,
		.src = n->long_id,
		.dst = NET_LONG_ID_BROADCAST,
		.seq = seq,
	};
}

static int pdu(const struct onrp_dlc_route *r, const uint8_t *cvg, size_t cvg_len, uint8_t *out,
	       size_t cap)
{
	int a = onrp_dlc_hdr0_encode(true, out, cap);
	int b = a < 0 ? a : onrp_dlc_route_encode(r, &out[a], cap - (size_t)a);

	if (b < 0) {
		return b;
	}
	if ((size_t)(a + b) + cvg_len > cap) {
		return -EMSGSIZE;
	}
	memcpy(&out[a + b], cvg, cvg_len);
	return a + b + (int)cvg_len;
}

size_t onrp_net_send_cell_max(const struct onrp_net *n, const struct onrp_mac *mac, uint16_t ep)
{
	struct onrp_dlc_route r;
	size_t m = onrp_mac_win_max(mac), h;

	if (n == NULL || !net_ep_tx(n, ep) || net_ep_arq(n, ep)) {
		return 0;
	}
	route(n, &r, 0);
	h = ONRP_DLC_HDR0_LEN + (size_t)onrp_dlc_route_len(&r);
	return m > h ? onrp_cvg_data_ep_room(m - h, false) : 0U;
}

int onrp_net_send_cell(struct onrp_net *n, struct onrp_mac *mac, uint16_t ep,
		       const uint8_t *payload, size_t len)
{
	uint8_t cvg[ONRP_MAC_SDU_MAX], out[ONRP_MAC_SDU_MAX];
	struct onrp_dlc_route r;
	struct onrp_net_flow *f;
	int c, k, h;

	if (n == NULL || mac == NULL || payload == NULL) {
		return -EINVAL;
	}
	if (!net_ep_tx(n, ep)) {
		return -ENOENT;
	}
	if (net_ep_arq(n, ep)) {
		return -ENOTSUP; /* QoS 1 has one far end; a cell has many */
	}
	if (!onrp_mac_win_is_open(mac)) {
		return -EAGAIN;
	}
	if (len == 0 || len > onrp_net_send_cell_max(n, mac, ep)) {
		return -EMSGSIZE;
	}
	f = net_flow(n, NET_LONG_ID_BROADCAST, ep);
	route(n, &r, (uint8_t)f->tx_sn);
	c = onrp_cvg_data_ep_encode(ep, ONRP_CVG_SI_COMPLETE, f->tx_sn & ONRP_CVG_SN_MASK, 0,
				    payload, len, cvg, sizeof(cvg));
	k = c < 0 ? c : pdu(&r, cvg, (size_t)c, out, sizeof(out));
	h = k < 0 ? k : onrp_mac_win_send(mac, out, (size_t)k);
	if (h < 0) {
		return h;
	}
	f->tx_sn = (uint16_t)((f->tx_sn + 1U) & ONRP_CVG_SN_MASK); /* 6.2.7 */
	n->stats.all_out++;
	/* The stack's own (the update): not reported as sent to the app. */
	return 1;
}

int net_cell_rx(struct onrp_net *n, const struct onrp_mac_data_rx *d, const uint8_t *route_cvg,
		size_t len, struct onrp_net_rx *out)
{
	struct onrp_cvg_sdu c;
	int k = onrp_dlc_route_decode(route_cvg, len, &out->route);

	if (k < 0 || onrp_cvg_decode(&route_cvg[k], len - (size_t)k, &c) != 0 || !c.has_ep ||
	    c.si != ONRP_CVG_SI_COMPLETE) {
		n->stats.bad_hdr++;
		return -EBADMSG;
	}
	/* Its parent's, to its children (the MAC took it from the parent). */
	if (out->route.dst != NET_LONG_ID_BROADCAST || out->route.src != d->peer_long_id) {
		n->stats.not_ours++;
		return -EHOSTUNREACH;
	}
	n->stats.all_in++;
	if (!net_ep_rx(n, c.ep, 0U) || net_ep_arq(n, c.ep)) {
		n->stats.unknown_ep++;
		return -ENOENT;
	}
	out->src = out->route.src;
	out->dst = NET_LONG_ID_BROADCAST;
	out->ep = c.ep;
	out->has_sn = c.has_sn;
	out->sn = c.sn;
	out->data = c.data;
	out->len = c.len;
	n->stats.in++;
	return 0;
}
