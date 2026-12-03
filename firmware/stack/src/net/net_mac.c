// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * OpenNR+ data service on the MAC core (<onrp/net.h>): DLC service type
 * 2 (TS 103 636-5 4.3.1.4, 5.2.3.1) — the CVG SDUs going out, a DLC PDU
 * at a time, into the user plane flow 1 (<onrp/mac/data.h>). 4.3.3: the
 * MAC transfers DLC PDUs, says how much space there is
 * (onrp_mac_data_max(); the CVG cuts its segment to it, 6.2.7) and
 * whether a transmission succeeded (ONRP_MAC_IND_DATA_TX, HARQ).
 *
 * Per link one PDU in the MAC at a time (impl.): the MAC has one HARQ
 * process per link and sends one TB per occurrence anyway, and its
 * queues stay free for the other links. Delivered: the next segment.
 * Given up by the MAC: the same DLC SDU again, before anything new
 * (5.2.6), with its sequence number, until dlc.tx_discard_ms after it
 * was formed (5.2.7.2; checked when the MAC reports, the NOTE there) —
 * then the CVG SDU is lost. Flushed (the association ended): lost.
 *
 * The Delay field (5.3.4) carries the time from the SDU's arrival here
 * to the moment its PDU goes to the MAC; the MAC's wait for the
 * occurrence is not in it yet (open point, doc/stack/dlc.md).
 */

#include <errno.h>
#include <string.h>

#include <onrp/mac/core.h>
#include <onrp/mac/data.h>

#include "net_priv.h"

static uint64_t now_us(const struct onrp_mac *mac)
{
	return mac->env->now(mac->env->ctx) * 1000U / ONRP_PHY_TICKS_PER_MS;
}

/* The link's SDU with a PDU in the MAC, or its oldest waiting one. */
static struct onrp_net_txq *link_head(struct onrp_net *n, uint32_t peer, bool *busy)
{
	struct onrp_net_txq *best = NULL;

	*busy = false;
	for (unsigned int i = 0; i < ONRP_NET_TX_BUFS; i++) {
		struct onrp_net_txq *q = &n->tx[i];

		if (!q->used || q->peer != peer) {
			continue;
		}
		if (q->mac_handle != 0) {
			*busy = true;
			return q;
		}
		if (best == NULL || (int32_t)(q->handle - best->handle) < 0) {
			best = q;
		}
	}
	return best;
}

/* The DLC PDU of q that is due — its next segment as a new DLC SDU, or
 * the live one again — into the MAC: 0, or the MAC's error. */
static int push(struct onrp_net *n, struct onrp_mac *mac, struct onrp_net_txq *q)
{
	uint8_t pdu[ONRP_MAC_SDU_MAX];
	uint64_t now = now_us(mac);
	uint64_t waited = now - q->in_us;
	uint16_t sn = q->pdu_live ? q->dlc_sn : n->dlc_sn;
	size_t taken;
	int k = onrp_net_pdu_build(n, q->dst, q->ep, q->cvg_sn, sn,
				   waited > UINT32_MAX ? UINT32_MAX : (uint32_t)waited, q->sdu,
				   q->len, q->off, onrp_mac_data_max_to(mac, n->sink ? q->peer : 0U), pdu,
				   sizeof(pdu), &taken);

	if (k < 0) {
		return k;
	}

	int h = onrp_mac_data_send(mac, n->sink ? q->peer : 0U, pdu, (size_t)k);

	if (h <= 0) {
		return h < 0 ? h : -EIO;
	}
	q->mac_handle = (uint32_t)h;
	q->next = (uint16_t)(q->off + taken);
	if (q->pdu_live) {
		q->retx++;
		n->stats.retx++;
		return 0;
	}
	/* 5.2.3.1: a sequence number per DLC SDU (one counter for all links,
	 * impl.); 5.2.7.2: its lifetime starts. */
	q->pdu_live = true;
	q->dlc_sn = sn;
	q->pdu_since_us = now;
	q->segs++;
	n->dlc_sn = (uint16_t)((n->dlc_sn + 1U) & ONRP_DLC_SN_MASK);
	n->stats.pdu_out++;
	return 0;
}

/* Every link without a PDU in the MAC: its next one. An SDU the MAC
 * refuses for good (no such child, not associated) is dropped; one it
 * has no room for now waits for the next indication. */
static void pump(struct onrp_net *n, struct onrp_mac *mac)
{
	for (unsigned int i = 0; i < ONRP_NET_TX_BUFS; i++) {
		struct onrp_net_txq *q;
		bool busy;

		if (!n->tx[i].used) {
			continue;
		}
		q = link_head(n, n->tx[i].peer, &busy);
		if (busy || q != &n->tx[i]) {
			continue;
		}

		int err = push(n, mac, q);

		if (err && err != -ENOBUFS) {
			q->used = false;
			n->stats.lost++;
		}
	}
}

int onrp_net_send(struct onrp_net *n, struct onrp_mac *mac, uint32_t dst, uint16_t ep,
		  const uint8_t *payload, size_t len)
{
	struct onrp_net_txq *q = NULL;
	struct onrp_net_flow *f;
	bool busy;

	if (n == NULL || mac == NULL || (payload == NULL && len != 0)) {
		return -EINVAL;
	}
	if (onrp_net_ep_find(n, ep) == NULL) {
		return -ENOENT;
	}
	if (onrp_net_overhead(n, dst, ep) == 0) {
		return -EINVAL;
	}
	/* 4.3b: over a join link only the join. */
	if (ep != ONRP_CVG_EP_COJP && onrp_mac_link_pledge(mac, dst)) {
		n->stats.join_only++;
		return -EPERM;
	}
	/* Past the reassembly buffer, or more than one PDU where the MAC SDU
	 * leaves no room for a later segment (MCS1 down, 2 subslots). */
	if (len > ONRP_NET_SDU_MAX ||
	    (len > onrp_net_send_one_max(n, mac, dst, ep) &&
	     onrp_net_seg_max(n, dst, ep, onrp_mac_data_max_to(mac, dst)) == 0)) {
		n->stats.too_long++;
		return -EMSGSIZE;
	}
	for (unsigned int i = 0; i < ONRP_NET_TX_BUFS && q == NULL; i++) {
		q = n->tx[i].used ? NULL : &n->tx[i];
	}
	if (q == NULL) {
		return -ENOBUFS;
	}
	f = net_flow(n, dst, ep);
	n->tx_seq = n->tx_seq >= 0x7FFFFFFFU ? 1U : n->tx_seq + 1U;
	/* Single hop: the link is the destination's (PT: its FT, which the
	 * MAC knows). 4.5 picks the next hop by route. */
	/* Field by field: no 256-octet temporary on the stack. */
	q->used = true;
	q->pdu_live = false;
	q->peer = n->sink ? dst : 0U;
	q->dst = dst;
	q->handle = n->tx_seq;
	q->mac_handle = 0;
	q->ep = ep;
	q->cvg_sn = f->tx_sn;
	q->len = (uint16_t)len;
	q->off = q->next = 0;
	q->segs = q->retx = 0;
	q->in_us = now_us(mac);
	if (len != 0) {
		memcpy(q->sdu, payload, len);
	}
	if (link_head(n, q->peer, &busy) == q) {
		int err = push(n, mac, q);

		if (err && err != -ENOBUFS) {
			q->used = false;
			return err; /* -EAGAIN: not associated / no such child */
		}
	}
	/* 6.2.7: the next SDU of the flow one higher. */
	f->tx_sn = (uint16_t)((f->tx_sn + 1U) & ONRP_CVG_SN_MASK);
	return (int)q->handle;
}

/* The PDU of q the MAC had is done. True: the SDU is finished (*done). */
static bool pdu_done(struct onrp_net *n, struct onrp_mac *mac, struct onrp_net_txq *q,
		     const struct onrp_mac_data_tx *t, struct onrp_net_tx *done)
{
	bool expired = false;

	q->mac_handle = 0;
	if (t->delivered) {
		q->pdu_live = false;
		q->off = q->next;
		if (q->off < q->len) {
			return false; /* the next segment: pump() */
		}
	} else if (!t->flushed) {
		/* 5.2.6: back to the transmission buffer, unless its lifetime is
		 * over (5.2.7.2). */
		expired = now_us(mac) - q->pdu_since_us >= (uint64_t)n->cfg.tx_discard_ms * 1000U;
		if (!expired) {
			return false;
		}
		n->stats.expired++;
	}
	*done = (struct onrp_net_tx){
		.handle = q->handle, .dst = q->dst, .delivered = t->delivered,
		.expired = expired, .segs = q->segs, .retx = q->retx,
	};
	q->used = false;
	if (t->delivered) {
		n->stats.out++;
	} else {
		n->stats.lost++;
	}
	return true;
}

int onrp_net_on_mac_tx(struct onrp_net *n, struct onrp_mac *mac,
		       const struct onrp_mac_data_tx *t, struct onrp_net_tx *done)
{
	int r = 0;

	/* A router (4.5): its SDUs and what it forwards are in its PT; the
	 * FT's handles are another count. */
	if (n->up != NULL) {
		if (mac != n->up) {
			return 0;
		}
		if (net_fwd_done(n, t, now_us(mac))) {
			if (!t->flushed) {
				net_fwd_pump(n, now_us(mac));
			}
			return 0;
		}
	}
	for (unsigned int i = 0; i < ONRP_NET_TX_BUFS; i++) {
		struct onrp_net_txq *q = &n->tx[i];

		if (q->used && q->mac_handle != 0 && q->mac_handle == t->handle) {
			r = pdu_done(n, mac, q, t, done) ? 1 : 0;
			break;
		}
	}
	/* Not from a flush (association gone): nothing to send there now. */
	if (!t->flushed) {
		pump(n, mac);
		net_fwd_pump(n, now_us(mac));
	}
	return r;
}

int onrp_net_on_mac_data(struct onrp_net *n, struct onrp_mac *mac,
			 const struct onrp_mac_data_rx *d, struct onrp_net_rx *out)
{
	uint64_t now = now_us(mac);
	uint8_t flags = d->pledge ? NET_RX_JOIN : 0U;
	int err;

	/* A router (4.5): a child's uplink goes on to the parent. */
	if (n->down != NULL && mac == n->down && !d->pledge) {
		err = net_fwd_rx(n, d->sdu, d->len, now);
		if (err != -ENOENT) {
			*out = (struct onrp_net_rx){.peer = d->peer_long_id, .rssi_2 = d->rssi_2};
			return err;
		}
	}
	/* The sink: a router's child sends others' uplinks. */
	if (n->sink && !d->pledge && onrp_mac_child_routes(mac, d->peer_long_id)) {
		flags |= NET_RX_ROUTER;
	}
	err = net_rx(n, d->peer_long_id, d->sdu, d->len, (uint32_t)(now / 1000U), flags, out);
	out->rssi_2 = d->rssi_2;
	return err;
}

size_t onrp_net_send_one_max(const struct onrp_net *n, const struct onrp_mac *mac, uint32_t dst,
			     uint16_t ep)
{
	/* The link's MAC SDU: a child's link length decides it (plan 4.6). */
	return onrp_net_one_pdu_max(n, dst, ep, onrp_mac_data_max_to(mac, dst));
}
