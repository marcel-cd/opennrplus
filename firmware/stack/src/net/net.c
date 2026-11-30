// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * OpenNR+ data service: the DLC routing service (TS 103 636-5 5.2.8) and
 * the CVG endpoint multiplexing (6.2.4.2) with service type 1 or the
 * transparent procedure by endpoint (6.2.2.3, 6.2.3), single hop. See
 * <onrp/net.h>; segments: net_seg.c, flows: net_flow.c, on the MAC:
 * net_mac.c.
 */

#include <errno.h>
#include <string.h>

#include <onrp/util.h>

#include "net_priv.h"

/* doc/stack/dlc.md, "Timing": the largest SDU down to a battery PT takes
 * up to ~2.5 min at one segment per listen occurrence (10 s). */
#define RX_DISCARD_MS_DEFAULT 180000U

void onrp_net_cfg_defaults(struct onrp_net_cfg *cfg)
{
	*cfg = (struct onrp_net_cfg){.hop_count = false, .rx_discard_ms = RX_DISCARD_MS_DEFAULT};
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
}

void onrp_net_cfg_set(struct onrp_net *n, const struct onrp_net_cfg *cfg)
{
	if (cfg != NULL) {
		n->cfg = *cfg;
	} else {
		onrp_net_cfg_defaults(&n->cfg);
	}
}

const struct onrp_net_ep *onrp_net_ep_find(const struct onrp_net *n, uint16_t ep)
{
	for (unsigned int i = 0; i < n->n_ep; i++) {
		if (n->ep[i].ep == ep) {
			return &n->ep[i];
		}
	}
	return NULL;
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

static int route_for(const struct onrp_net *n, uint32_t dst, uint16_t ep, struct onrp_dlc_route *r)
{
	/* 5.3.4: the originator counts its own hop (5.2.8.4.1 "hop count to
	 * 1"); the Delay field is not sent (it needs the buffering time in
	 * the queues, impl.). */
	*r = (struct onrp_dlc_route){
		.qos = qos_of(ep),
		.hops = n->cfg.hop_count ? ONRP_DLC_HOPS_COUNT : ONRP_DLC_HOPS_NONE,
		.hop_count = 1,
	};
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
	if (!n->sink || dst == NET_LONG_ID_NONE || dst >= NET_LONG_ID_BACKEND) {
		return -EINVAL;
	}
	/* 5.2.8.3, unicast with selective flooding: Dest_Add 011 (the source
	 * is the backend, omitted), routing type 011. Selective Source
	 * Routing (100) or Cached Downlink Routing are D1's choice. */
	r->dest_add = ONRP_DLC_ADDR_FROM_BACKEND;
	r->type = ONRP_DLC_ROUTE_DL_FLOOD;
	r->dst = dst;
	return 0;
}

static size_t cvg_overhead(const struct onrp_net_ep *e)
{
	return e->cvg == ONRP_NET_CVG_SEQ ? ONRP_CVG_DATA_EP_OVERHEAD : ONRP_CVG_EP_OVERHEAD;
}

size_t onrp_net_overhead(const struct onrp_net *n, uint32_t dst, uint16_t ep)
{
	const struct onrp_net_ep *e = onrp_net_ep_find(n, ep);
	struct onrp_dlc_route r;

	if (e == NULL || route_for(n, dst, ep, &r) != 0) {
		return 0;
	}
	return (size_t)onrp_dlc_route_len(&r) + cvg_overhead(e);
}

size_t onrp_net_payload_max(const struct onrp_net *n, uint32_t dst, uint16_t ep)
{
	size_t o = onrp_net_overhead(n, dst, ep);

	return o != 0 ? ONRP_NET_SDU_MAX - o : 0;
}

size_t onrp_net_one_pdu_max(const struct onrp_net *n, uint32_t dst, uint16_t ep,
			    size_t mac_max)
{
	size_t o = onrp_net_overhead(n, dst, ep);

	/* 5.2.4: a complete SDU carries the two-octet header. */
	return o != 0 && mac_max > o + ONRP_DLC_HDR1_LEN ? mac_max - o - ONRP_DLC_HDR1_LEN : 0;
}

int onrp_net_sdu_build(const struct onrp_net *n, uint32_t dst, uint16_t ep, uint16_t sn,
		       const uint8_t *payload, size_t len, uint8_t *out, size_t cap)
{
	const struct onrp_net_ep *e;
	struct onrp_dlc_route r;
	int b, c;

	if (n == NULL || out == NULL || (payload == NULL && len != 0)) {
		return -EINVAL;
	}
	e = onrp_net_ep_find(n, ep);
	if (e == NULL) {
		return -ENOENT;
	}

	int err = route_for(n, dst, ep, &r);

	if (err) {
		return err;
	}
	/* 5.3.1: the routing header at the beginning of the SDU, the CVG PDU
	 * after it (5.3.4). */
	b = onrp_dlc_route_encode(&r, out, cap);
	if (b < 0) {
		return b;
	}
	if (e->cvg == ONRP_NET_CVG_SEQ) {
		c = onrp_cvg_data_ep_encode(ep, sn & ONRP_CVG_SN_MASK, payload, len, &out[b],
					    cap - (size_t)b);
	} else {
		c = onrp_cvg_ep_encode(ep, payload, len, &out[b], cap - (size_t)b);
	}
	return c < 0 ? c : b + c;
}

/* For us: at the sink the backend address, else our own Long RD ID or
 * the broadcast address (5.2.8.2, 5.2.8.3). At the sink a source must
 * be the peer itself until routers forward for others (4.5). */
static bool ours(const struct onrp_net *n, const struct onrp_net_rx *rx)
{
	if (n->sink) {
		return rx->dst == NET_LONG_ID_BACKEND && rx->src == rx->peer;
	}
	return rx->dst == n->long_id || rx->dst == NET_LONG_ID_BROADCAST;
}

/* A complete DLC SDU from the link: the routing service (5.2.8), then the
 * CVG (6.2.4.2, 6.2.5). */
static int deliver(struct onrp_net *n, const uint8_t *sdu, size_t len, bool routed,
		   struct onrp_net_rx *out)
{
	struct onrp_cvg_sdu c;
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
	if (!ours(n, out)) {
		n->stats.not_ours++;
		return -EHOSTUNREACH;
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
	if (!c.has_ep || onrp_net_ep_find(n, c.ep) == NULL) {
		n->stats.unknown_ep++;
		return -ENOENT;
	}
	/* 6.2.5 on every numbered SDU, whatever service we send with; the
	 * flow is the end-to-end source (4.3.2: CVG runs end to end). */
	if (c.has_sn && net_flow_rx_dup(net_flow(n, out->src, c.ep), c.sn)) {
		n->stats.dup++;
		return -EALREADY;
	}
	out->data = c.data;
	out->len = c.len;
	n->stats.in++;
	return 0;
}

int onrp_net_rx(struct onrp_net *n, uint32_t peer, const uint8_t *pdu, size_t len,
		uint32_t now_ms, struct onrp_net_rx *out)
{
	struct onrp_dlc_pdu p;
	const uint8_t *sdu;
	size_t sdu_len;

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
	sdu = p.sdu;
	sdu_len = p.sdu_len;
	if (p.si != ONRP_DLC_SI_COMPLETE) {
		/* 5.2.2.2: a segment goes to the reception buffer (5.2.5). */
		n->stats.seg_in++;
		err = net_reasm(n, peer, &p, now_ms, &sdu, &sdu_len, &out->segs);
		if (err) {
			return err;
		}
	}
	return deliver(n, sdu, sdu_len, p.routed, out);
}
