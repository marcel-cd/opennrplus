// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * OpenNR+ data service: to all, down the tree through the broadcast
 * windows (rule M1; <onrp/mac/win.h>).
 *
 *  - The sink sends a payload to all: routing type 011 (selective
 *    flooding down the tree, TS 103 636-5 5.2.8.3) with Dest_Add 100 —
 *    from the backend to broadcast, both addresses left out (Table
 *    5.3.4-1) — and the Hop-count (always: M1's hop limit needs it,
 *    impl.); DLC service type 0, the transparent one (5.2.3: no
 *    sequence number, no repeat — a broadcast has no feedback); CVG
 *    service type 2, one complete SDU on a flow of its own (the
 *    broadcast address and the endpoint, impl.: its sequence numbers
 *    apart from the unicast downlinks'), so the receivers' Duplicate
 *    Removal (6.2.5) holds. Into the window of its FT, once.
 *  - A receiver takes it from its parent's window: a duplicate goes
 *    (6.2.5); a router whose own window is open passes it on into it once,
 *    Hop-count + 1, up to ONRP_NET_HOP_LIMIT (M1); without an open window
 *    it only delivers. Whether to pass it on never depends on probability,
 *    neighbours or load (M1: no Trickle). Delivered on its endpoint as from
 *    the backend, to all (dst 0xFFFFFFFF).
 */

#include <errno.h>
#include <string.h>

#include <onrp/mac/core.h>
#include <onrp/mac/data.h>

#include "net_priv.h"

/* Its handle map: a ring as long as the MAC's queue at least. */
_Static_assert(ONRP_NET_ALL_Q >= ONRP_MAC_WIN_QUEUE, "ONRP_NET_ALL_Q");

static void route(const struct onrp_net *n, struct onrp_dlc_route *r)
{
	*r = (struct onrp_dlc_route){
		.qos = ONRP_DLC_QOS_LOW,
		.hops = ONRP_DLC_HOPS_COUNT,
		.hop_count = 1, /* 5.2.8.4.1: the originator counts its own hop */
		.dest_add = ONRP_DLC_ADDR_BACKEND_BROADCAST,
		.type = ONRP_DLC_ROUTE_DL_FLOOD,
		.has_delay = n->cfg.delay,
		.src = NET_LONG_ID_BACKEND,
		.dst = NET_LONG_ID_BROADCAST,
	};
}

/* DLC header of service type 0 with a routing header (5.3.2: IE Type
 * 0000), the routing header, the CVG PDU: octets, or < 0. */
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

size_t onrp_net_send_all_max(const struct onrp_net *n, const struct onrp_mac *mac, uint16_t ep)
{
	struct onrp_dlc_route r;
	size_t m = onrp_mac_win_max(mac), h;

	if (n == NULL || !n->sink || !net_ep_tx(n, ep) || net_ep_arq(n, ep)) {
		return 0;
	}
	route(n, &r);
	h = ONRP_DLC_HDR0_LEN + (size_t)onrp_dlc_route_len(&r);
	return m > h ? onrp_cvg_data_ep_room(m - h, false) : 0U;
}

int onrp_net_send_all(struct onrp_net *n, struct onrp_mac *mac, uint16_t ep,
		      const uint8_t *payload, size_t len)
{
	uint8_t cvg[ONRP_MAC_SDU_MAX], out[ONRP_MAC_SDU_MAX];
	struct onrp_dlc_route r;
	struct onrp_net_flow *f;
	unsigned int i;
	int c, k, h;

	if (n == NULL || mac == NULL || payload == NULL || !n->sink) {
		return -EINVAL;
	}
	if (!net_ep_tx(n, ep)) {
		return -ENOENT;
	}
	if (net_ep_arq(n, ep)) {
		return -ENOTSUP; /* QoS 1 has a far end; all has none */
	}
	if (!onrp_mac_win_is_open(mac)) {
		return -EAGAIN;
	}
	if (len == 0 || len > onrp_net_send_all_max(n, mac, ep)) {
		return -EMSGSIZE;
	}
	f = net_flow(n, NET_LONG_ID_BROADCAST, ep);
	route(n, &r);
	c = onrp_cvg_data_ep_encode(ep, ONRP_CVG_SI_COMPLETE, f->tx_sn & ONRP_CVG_SN_MASK, 0,
				    payload, len, cvg, sizeof(cvg));
	k = c < 0 ? c : pdu(&r, cvg, (size_t)c, out, sizeof(out));
	h = k < 0 ? k : onrp_mac_win_send(mac, out, (size_t)k);
	if (h < 0) {
		return h;
	}
	f->tx_sn = (uint16_t)((f->tx_sn + 1U) & ONRP_CVG_SN_MASK); /* 6.2.7 */
	n->tx_seq = n->tx_seq >= 0x7FFFFFFFU ? 1U : n->tx_seq + 1U;
	i = n->all_ix++ % ONRP_NET_ALL_Q; /* the MAC's queue is as long: that one is done */
	n->all[i].mac_handle = (uint32_t)h;
	n->all[i].handle = n->tx_seq;
	n->stats.all_out++;
	return (int)n->tx_seq;
}

int onrp_net_on_mac_win_tx(struct onrp_net *n, const struct onrp_mac_win_tx *t,
			   struct onrp_net_tx *done)
{
	for (unsigned int i = 0; i < ONRP_NET_ALL_Q; i++) {
		if (n->all[i].mac_handle != 0U && n->all[i].mac_handle == t->handle) {
			*done = (struct onrp_net_tx){.handle = n->all[i].handle,
						     .dst = NET_LONG_ID_BROADCAST,
						     .delivered = t->sent,
						     .segs = 1};
			n->all[i].mac_handle = 0U;
			return 1;
		}
	}
	return 0;
}

/* A router with its own window open: on into it, once (M1). */
static bool pass_on(struct onrp_net *n, const struct onrp_dlc_route *r, const uint8_t *cvg,
		    size_t cvg_len)
{
	uint8_t out[ONRP_MAC_SDU_MAX];
	struct onrp_dlc_route x = *r;
	int k;

	if (n->sink || n->down == NULL || !onrp_mac_win_is_open(n->down)) {
		return false; /* it only delivers */
	}
	if (x.hops != ONRP_DLC_HOPS_NONE && x.hop_count >= ONRP_NET_HOP_LIMIT) {
		n->stats.hop_limit++;
		return false;
	}
	x.hop_count = (uint8_t)(x.hop_count + (x.hops != ONRP_DLC_HOPS_NONE));
	k = pdu(&x, cvg, cvg_len, out, sizeof(out));
	if (k < 0 || onrp_mac_win_send(n->down, out, (size_t)k) < 0) {
		n->stats.all_drop++; /* its window full, or too short for it */
		return false;
	}
	n->stats.all_fwd++;
	return true;
}

int net_bcast_rx(struct onrp_net *n, const struct onrp_mac_data_rx *d, struct onrp_net_rx *out)
{
	struct onrp_dlc_pdu p;
	struct onrp_cvg_sdu c;
	int k;

	*out = (struct onrp_net_rx){.peer = d->peer_long_id, .rssi_2 = d->rssi_2, .snr = d->snr,
				    .tx_power_dbm = d->tx_power_dbm, .segs = 1};
	if (onrp_dlc_pdu_decode(d->sdu, d->len, &p) != 0 || p.service != 0 || !p.routed) {
		n->stats.bad_hdr++;
		return -EBADMSG;
	}
	k = onrp_dlc_route_decode(p.sdu, p.sdu_len, &out->route);
	if (k > 0 && out->route.type == ONRP_DLC_ROUTE_LOCAL_FLOOD) {
		return net_cell_rx(n, d, p.sdu, p.sdu_len, out); /* its parent's, to its cell */
	}
	if (k < 0 || onrp_cvg_decode(&p.sdu[k], p.sdu_len - (size_t)k, &c) != 0 || !c.has_ep ||
	    !c.has_sn || c.si != ONRP_CVG_SI_COMPLETE) {
		n->stats.bad_hdr++;
		return -EBADMSG;
	}
	if (out->route.type != ONRP_DLC_ROUTE_DL_FLOOD || out->route.src != NET_LONG_ID_BACKEND ||
	    out->route.dst != NET_LONG_ID_BROADCAST) {
		n->stats.not_ours++;
		return -EHOSTUNREACH;
	}
	/* 6.2.5 on its own flow: a duplicate is neither taken nor passed on. */
	if (net_flow_rx_dup(net_flow(n, NET_LONG_ID_BROADCAST, c.ep), c.sn)) {
		n->stats.dup++;
		return -EALREADY;
	}
	n->stats.all_in++;

	bool fwd = pass_on(n, &out->route, &p.sdu[k], p.sdu_len - (size_t)k);

	if (!net_ep_rx(n, c.ep, 0U) || net_ep_arq(n, c.ep)) {
		n->stats.unknown_ep += !fwd;
		return fwd ? ONRP_NET_FORWARDED : -ENOENT;
	}
	out->src = NET_LONG_ID_BACKEND;
	out->dst = NET_LONG_ID_BROADCAST;
	out->ep = c.ep;
	out->has_sn = true;
	out->sn = c.sn;
	out->data = c.data;
	out->len = c.len;
	n->stats.in++;
	return 0;
}
