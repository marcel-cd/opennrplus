// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * OpenNR+ data service: the DLC routing service (TS 103 636-5 5.2.8),
 * the reception of DLC service type 2 (5.2.3.2) and the CVG endpoint
 * multiplexing (6.2.4.2) with service type 2 and Duplicate Removal
 * (6.2.2.4, 6.2.5), single hop. See <onrp/net.h>; segments: net_seg.c,
 * flows: net_flow.c, on the MAC: net_mac.c.
 */

#include <errno.h>
#include <string.h>

#include <onrp/util.h>

#include "net_priv.h"

/* The settings file's (Kconfig.conf). */
#define RX_DISCARD_MS_DEFAULT ((uint32_t)CONFIG_ONRP_NET_RX_DISCARD_MS)
#define TX_DISCARD_MS_DEFAULT ((uint32_t)CONFIG_ONRP_NET_TX_DISCARD_MS)

void onrp_net_cfg_defaults(struct onrp_net_cfg *cfg)
{
	*cfg = (struct onrp_net_cfg){
		.hop_count = true,
		.delay = true,
		.tx_discard_ms = TX_DISCARD_MS_DEFAULT,
		.rx_discard_ms = RX_DISCARD_MS_DEFAULT,
		.arq_retry_ms = (uint32_t)CONFIG_ONRP_NET_ARQ_RETRY_MS,
		.arq_life_ms = (uint32_t)CONFIG_ONRP_NET_ARQ_LIFE_MS,
	};
}

void onrp_net_init(struct onrp_net *n, uint32_t long_id, bool sink,
		   const struct onrp_net_ep *eps, size_t n_eps, const struct onrp_net_cfg *cfg)
{
	memset(n, 0, sizeof(*n));
	n->long_id = long_id;
	n->sink = sink;
	onrp_net_cfg_set(n, cfg);
	n->n_ep = (uint8_t)ONRP_MIN(n_eps, (size_t)ONRP_NET_EP_MAX);
	if (eps != NULL) {
		memcpy(n->ep, eps, n->n_ep * sizeof(n->ep[0]));
	}
	/* Each entry its buffer: the short ones first, then the long ones
	 *. */
	for (unsigned int i = 0; i < ONRP_NET_TX_SHORT; i++) {
		n->tx[i].sdu = n->tx_short[i];
		n->tx[i].cap = (uint16_t)ONRP_NET_SDU_SHORT;
	}
	for (unsigned int i = 0; i < ONRP_NET_RX_SHORT; i++) {
		n->rx[i].sdu = n->rx_short[i];
		n->rx[i].seen = n->rx_short_seen[i];
		n->rx[i].cap = (uint16_t)ONRP_NET_SDU_SHORT;
	}
#if CONFIG_ONRP_NET_TX_LONG_BUFS > 0
	for (unsigned int i = 0; i < ONRP_NET_TX_LONG; i++) {
		n->tx[ONRP_NET_TX_SHORT + i].sdu = n->tx_long[i];
		n->tx[ONRP_NET_TX_SHORT + i].cap = (uint16_t)ONRP_NET_SDU_MAX;
	}
#endif
#if CONFIG_ONRP_NET_RX_LONG_BUFS > 0
	for (unsigned int i = 0; i < ONRP_NET_RX_LONG; i++) {
		n->rx[ONRP_NET_RX_SHORT + i].sdu = n->rx_long[i];
		n->rx[ONRP_NET_RX_SHORT + i].seen = n->rx_long_seen[i];
		n->rx[ONRP_NET_RX_SHORT + i].cap = (uint16_t)ONRP_NET_SDU_MAX;
	}
#endif
}

void onrp_net_cfg_set(struct onrp_net *n, const struct onrp_net_cfg *cfg)
{
	if (cfg != NULL) {
		n->cfg = *cfg;
	} else {
		onrp_net_cfg_defaults(&n->cfg);
	}
}

/* QoS of the routing header by endpoint (Table 5.3.4-1; the mapping is
 * an implementation choice): CoJP is signalling, the rest low priority
 * data. Nothing ranks by it yet (one queue per link). */
static uint8_t qos_of(uint16_t ep)
{
	return ep == ONRP_CVG_EP_COJP || ep == ONRP_CVG_EP_COJP_MGMT || ep == ONRP_CVG_EP_COJP_RELAY
		       ? ONRP_DLC_QOS_SIGNALLING
		       : ONRP_DLC_QOS_LOW;
}

bool net_ep_local(uint16_t ep)
{
	return ep == ONRP_CVG_EP_CDD_REQ || ep == ONRP_CVG_EP_CDD_RESP || ep == ONRP_CVG_EP_OTA ||
	       ep == ONRP_CVG_EP_ALL;
}

int net_route_for(const struct onrp_net *n, uint32_t dst, uint16_t ep, struct onrp_dlc_route *r)
{
	bool router = !n->sink && n->down != NULL;

	/* 5.3.4: the originator counts its own hop (5.2.8.4.1 "hop count to
	 * 1"). Hop-count / limit 01: the Hop-count alone (Table 5.3.4-1;
	 * TS 103 874-2 Table 8.3.3-1 names the codes the other way round,
	 * the core specification counts). */
	*r = (struct onrp_dlc_route){
		.qos = qos_of(ep),
		.hops = n->cfg.hop_count ? ONRP_DLC_HOPS_COUNT : ONRP_DLC_HOPS_NONE,
		.hop_count = 1,
		.has_delay = n->cfg.delay,
	};
	if (net_ep_local(ep)) {
		/* CDD and the update go hop by hop, to a neighbour (-5 C.2.2.1,
		 * C.2.3.2: "the Long RD ID of the RD"; TS 103 874-4 5.3):
		 * 5.2.8.4.1 between RDs with an association — Dest_Add 000 (both
		 * addresses), routing type 101, Hop-limit 1 and Hop-count 1; the
		 * DLC sequence number in its Sequence number (net_seg.c). */
		if (dst == NET_LONG_ID_NONE || dst >= NET_LONG_ID_BACKEND || dst == n->long_id) {
			return -EINVAL;
		}
		r->qos = ONRP_DLC_QOS_SIGNALLING;
		r->hops = ONRP_DLC_HOPS_BOTH;
		r->hop_limit = 1;
		r->dest_add = ONRP_DLC_ADDR_BOTH;
		r->type = ONRP_DLC_ROUTE_LOCAL_FLOOD;
		r->src = n->long_id;
		r->dst = dst;
		return 0;
	}
	if (dst == NET_LONG_ID_BACKEND) {
		if (n->sink) {
			return -EINVAL; /* the sink is the backend's side itself */
		}
		/* 5.2.8.2: Dest_Add 010, routing type 000, our ID as source. */
		r->dest_add = ONRP_DLC_ADDR_TO_BACKEND;
		r->type = ONRP_DLC_ROUTE_UPLINK;
		r->src = n->long_id;
		return 0;
	}
	/* A downlink: from the sink; at a router only the backend's join
	 * answers it passes to its pledges (the relay). */
	if ((!n->sink && !(router && ep == ONRP_CVG_EP_COJP)) || dst == NET_LONG_ID_NONE ||
	    dst >= NET_LONG_ID_BACKEND) {
		return -EINVAL;
	}
	/* 5.2.8.3, unicast with selective flooding: Dest_Add 011 (the source
	 * is the backend, omitted), routing type 011. With routers
	 * Selective Source Routing (100) comes first, this stays its
	 * fallback (D1). */
	r->dest_add = ONRP_DLC_ADDR_FROM_BACKEND;
	r->type = ONRP_DLC_ROUTE_DL_FLOOD;
	r->dst = dst;
	return 0;
}

size_t onrp_net_overhead(const struct onrp_net *n, uint32_t dst, uint16_t ep)
{
	struct onrp_dlc_route r;

	if (!net_ep_tx(n, ep) || net_route_for(n, dst, ep, &r) != 0) {
		return 0;
	}
	return (size_t)onrp_dlc_route_len(&r) + ONRP_CVG_DATA_EP_OVERHEAD;
}

size_t onrp_net_payload_max(const struct onrp_net *n, uint32_t dst, uint16_t ep)
{
	return onrp_net_overhead(n, dst, ep) != 0 ? ONRP_NET_TX_MAX : 0;
}

/* 5.2.3.1: the two-octet DLC header, the routing header, one Data EP IE
 * — with the offset or without. */
static size_t pdu_room(const struct onrp_net *n, uint32_t dst, uint16_t ep, size_t mac_max,
		       bool with_offset)
{
	struct onrp_dlc_route r;
	size_t h, fit;

	if (!net_ep_tx(n, ep) || net_route_for(n, dst, ep, &r) != 0) {
		return 0;
	}
	h = ONRP_DLC_HDR1_LEN + (size_t)onrp_dlc_route_len(&r);
	fit = mac_max > h ? onrp_cvg_data_ep_room(mac_max - h, with_offset) : 0;
	return fit < ONRP_NET_TX_MAX ? fit : ONRP_NET_TX_MAX;
}

size_t onrp_net_one_pdu_max(const struct onrp_net *n, uint32_t dst, uint16_t ep,
			    size_t mac_max)
{
	return pdu_room(n, dst, ep, mac_max, false);
}

size_t onrp_net_seg_max(const struct onrp_net *n, uint32_t dst, uint16_t ep, size_t mac_max)
{
	return pdu_room(n, dst, ep, mac_max, true);
}

/* For us: at the sink the backend address, else our own Long RD ID or
 * the broadcast address (5.2.8.2, 5.2.8.3). At the sink a source must
 * be the peer itself unless the peer routes (only a router
 * sends others' uplinks). */
static bool ours(const struct onrp_net *n, const struct onrp_net_rx *rx, uint8_t flags)
{
	if (rx->route.type == ONRP_DLC_ROUTE_LOCAL_FLOOD) {
		/* 5.2.8.4.1: to our own address, from the neighbour itself (hop
		 * by hop only: CDD, the update; impl.). */
		return (flags & (NET_RX_RELAY | NET_RX_JOIN)) == 0 && rx->dst == n->long_id &&
		       rx->src == rx->peer;
	}
	if ((flags & NET_RX_RELAY) != 0) { /* a router's pledge: its own message only */
		return rx->dst == NET_LONG_ID_BACKEND && rx->src == rx->peer;
	}
	if (n->sink) {
		return rx->dst == NET_LONG_ID_BACKEND &&
		       (rx->src == rx->peer || (flags & NET_RX_ROUTER) != 0);
	}
	return rx->dst == n->long_id || rx->dst == NET_LONG_ID_BROADCAST;
}

/* A complete DLC SDU from the link: the routing service (5.2.8), then the
 * CVG (6.2.4.2, 6.2.5, 6.2.8). */
static int deliver(struct onrp_net *n, const uint8_t *sdu, size_t len, bool routed,
		   uint32_t now_ms, uint8_t flags, struct onrp_net_rx *out)
{
	struct onrp_net_flow *f = NULL;
	struct onrp_cvg_sdu c;
	struct onrp_cvg_arq arq;
	bool q1;
	int err;

	if (routed) {
		int k = onrp_dlc_route_decode(sdu, len, &out->route);

		if (k < 0) {
			n->stats.bad_hdr++;
			return k;
		}
		sdu += k;
		len -= (size_t)k;
		out->src = out->route.src;
		out->dst = out->route.dst;
	}
	if (!ours(n, out, flags)) {
		n->stats.not_ours++;
		return -EHOSTUNREACH;
	}
	/* 6.2.10: ARQ signalling of a QoS 1 flow of ours, no data (net_arq.c).
	 * A join link has none: there it would confirm, unsealed, a message
	 * to the member whose Long RD ID it claims. */
	if (onrp_cvg_arq_decode(sdu, len, &arq) == 0) {
		if ((flags & NET_RX_JOIN) != 0) {
			n->stats.join_only++;
			return -EPERM;
		}
		if (!net_ep_rx(n, arq.ep, flags) || !net_ep_arq(n, arq.ep)) {
			n->stats.unknown_ep++;
			return -ENOENT;
		}
		net_arq_in(n, out->src, &arq);
		return -EINPROGRESS;
	}
	err = onrp_cvg_decode(sdu, len, &c);
	if (err) {
		n->stats.bad_hdr++;
		return err;
	}
	out->ep = c.ep;
	out->has_sn = c.has_sn;
	out->sn = c.sn;
	/* 6.2.4.2: an endpoint we do not support "may" be discarded; no Flow
	 * Status IE back (impl.). No endpoint at all: the same. */
	if (!c.has_ep || !net_ep_rx(n, c.ep, flags)) {
		n->stats.unknown_ep++;
		return -ENOENT;
	}
	/* A join link carries the join and nothing else — before any
	 * state is spent on it. */
	if ((flags & NET_RX_JOIN) != 0 && c.ep != ONRP_CVG_EP_COJP) {
		n->stats.join_only++;
		return -EPERM;
	}
	out->data = c.data;
	out->len = c.len;
	/* 6.2.5 on every numbered SDU; the flow is the end-to-end source
	 * (4.3.2: CVG runs end to end). */
	if (c.has_sn) {
		f = (flags & NET_RX_JOIN) != 0 ? net_flow_join(n, out->src)
					       : net_flow(n, out->src, c.ep);
		net_flow_rx_at(n, f, now_ms);
	}
	if (c.has_sn && c.si != ONRP_CVG_SI_COMPLETE) {
		/* 6.2.8: a segment. One of an SDU delivered already is a
		 * duplicate; else into the reassembly, which knows the offsets. */
		n->stats.seg_in++;
		if (net_flow_rx_seen(f, c.sn)) {
			n->stats.dup++;
			/* QoS 1: its feedback got lost — again, once per repeat. */
			if (c.si == ONRP_CVG_SI_LAST && net_ep_arq(n, c.ep)) {
				net_arq_owe(n, out->src, c.ep, c.sn, false);
			}
			return -EALREADY;
		}
		err = net_reasm(n, out->src, &c, now_ms, (flags & NET_RX_JOIN) != 0, &out->data,
				&out->len, &out->segs);
		if (err) {
			n->stats.dup += err == -EALREADY ? 1U : 0U;
			return err;
		}
	}
	/* QoS 1 (service type 4): every complete SDU is confirmed, a
	 * duplicate too — its feedback got lost (6.2.10, net_arq.c). */
	q1 = f != NULL && net_ep_arq(n, c.ep);
	if (q1) {
		net_arq_owe(n, out->src, c.ep, c.sn, false);
	}
	if (f != NULL && net_flow_rx_dup(f, c.sn)) {
		n->stats.dup++;
		return -EALREADY;
	}
	n->stats.in++;
	return 0;
}

int net_rx(struct onrp_net *n, uint32_t peer, const uint8_t *pdu, size_t len, uint32_t now_ms,
	   uint8_t flags, struct onrp_net_rx *out)
{
	struct onrp_dlc_pdu p;

	/* Without a routing header (IE Type 0001 / 0011) the SDU is for the
	 * link's peer itself; the sink hands it on as if addressed to the
	 * backend (impl.: the radio has no application of its own). */
	*out = (struct onrp_net_rx){
		.peer = peer, .src = peer, .dst = n->sink ? NET_LONG_ID_BACKEND : n->long_id,
		.segs = 1,
	};

	int err = onrp_dlc_pdu_decode(pdu, len, &p);

	if (err) {
		n->stats.bad_hdr++;
		return err;
	}
	if (p.si != ONRP_DLC_SI_COMPLETE) {
		/* 5.2.3.2, service type 2: "discard the incomplete SDU". */
		n->stats.bad_hdr++;
		return -ENOTSUP;
	}
	return deliver(n, p.sdu, p.sdu_len, p.routed, now_ms, flags, out);
}

int onrp_net_rx(struct onrp_net *n, uint32_t peer, const uint8_t *pdu, size_t len,
		uint32_t now_ms, struct onrp_net_rx *out)
{
	return net_rx(n, peer, pdu, len, now_ms, 0, out);
}

int onrp_net_rx_join(struct onrp_net *n, uint32_t peer, const uint8_t *pdu, size_t len,
		     uint32_t now_ms, struct onrp_net_rx *out)
{
	return net_rx(n, peer, pdu, len, now_ms, NET_RX_JOIN, out);
}
