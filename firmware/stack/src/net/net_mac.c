// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * OpenNR+ data service on the MAC core (<onrp/net.h>): the SDUs going
 * out, segment by segment, into the user plane flow 1 on the allocation
 * (<onrp/mac/data.h>). TS 103 636-5 4.3.3: the MAC transfers DLC PDUs,
 * says how much space there is (onrp_mac_data_max(), cut there: 5.2.4)
 * and whether a transmission succeeded (ONRP_MAC_IND_DATA_TX, HARQ).
 *
 * Per link one segment in the MAC at a time (impl.): the MAC has one HARQ
 * process per link and sends one TB per occurrence anyway, and its
 * queues stay free for the other links. The next segment goes in when
 * the MAC reports the last one delivered; one it gave up loses the SDU
 * (service type 1 has no DLC ARQ, 5.2.6 is types 2 / 3).
 */

#include <errno.h>
#include <string.h>

#include <onrp/mac/core.h>
#include <onrp/mac/data.h>

#include "net_priv.h"

/* The link's SDU with a segment in the MAC, or its oldest waiting one. */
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

/* The next segment of q into the MAC: 0, or the MAC's error. */
static int push(struct onrp_net *n, struct onrp_mac *mac, struct onrp_net_txq *q)
{
	uint8_t pdu[ONRP_MAC_SDU_MAX];
	size_t taken;
	int k = onrp_net_segment(q->sdu, q->len, q->off, q->sn, q->routed, onrp_mac_data_max(mac),
				 pdu, sizeof(pdu), &taken);

	if (k < 0) {
		return k;
	}

	int h = onrp_mac_data_send(mac, n->sink ? q->peer : 0U, pdu, (size_t)k);

	if (h <= 0) {
		return h < 0 ? h : -EIO;
	}
	q->mac_handle = (uint32_t)h;
	q->next = (uint16_t)(q->off + taken);
	q->segs++;
	n->stats.seg_out++;
	return 0;
}

/* Every link without a segment in the MAC: its next one. An SDU the MAC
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
	const struct onrp_net_ep *e;
	struct onrp_net_txq *q = NULL;
	struct onrp_net_flow *f = NULL;
	bool busy;

	if (n == NULL || mac == NULL || (payload == NULL && len != 0)) {
		return -EINVAL;
	}
	e = onrp_net_ep_find(n, ep);
	if (e == NULL) {
		return -ENOENT;
	}
	if (onrp_net_overhead(n, dst, ep) == 0) {
		return -EINVAL;
	}
	if (len > onrp_net_payload_max(n, dst, ep)) {
		n->stats.too_long++;
		return -EMSGSIZE;
	}
	for (unsigned int i = 0; i < ONRP_NET_TX_BUFS && q == NULL; i++) {
		q = n->tx[i].used ? NULL : &n->tx[i];
	}
	if (q == NULL) {
		return -ENOBUFS;
	}
	if (e->cvg == ONRP_NET_CVG_SEQ) {
		f = net_flow(n, dst, ep);
	}

	int k = onrp_net_sdu_build(n, dst, ep, f != NULL ? f->tx_sn : 0U, payload, len, q->sdu,
				   sizeof(q->sdu));

	if (k < 0) {
		return k;
	}
	n->tx_seq = n->tx_seq >= 0x7FFFFFFFU ? 1U : n->tx_seq + 1U;
	/* Single hop: the link is the destination's (PT: its FT, which the
	 * MAC knows). 4.5 picks the next hop by route. */
	/* Field by field: q->sdu holds the SDU already. */
	q->used = true;
	q->routed = true;
	q->peer = n->sink ? dst : 0U;
	q->dst = dst;
	q->handle = n->tx_seq;
	q->mac_handle = 0;
	q->sn = n->dlc_sn;
	q->len = (uint16_t)k;
	q->off = q->next = 0;
	q->segs = 0;
	if (link_head(n, q->peer, &busy) == q) {
		int err = push(n, mac, q);

		if (err && err != -ENOBUFS) {
			q->used = false;
			return err; /* -EAGAIN: not associated / no such child */
		}
	}
	/* 5.2.2.1: a sequence number per SDU (one counter for all links, impl.);
	 * 6.2.7: the CVG one, one higher on the same flow. */
	n->dlc_sn = (uint16_t)((n->dlc_sn + 1U) & ONRP_DLC_SN_MASK);
	if (f != NULL) {
		f->tx_sn = (uint16_t)((f->tx_sn + 1U) & ONRP_CVG_SN_MASK);
	}
	return (int)q->handle;
}

int onrp_net_on_mac_tx(struct onrp_net *n, struct onrp_mac *mac,
		       const struct onrp_mac_data_tx *t, struct onrp_net_tx *done)
{
	int r = 0;

	for (unsigned int i = 0; i < ONRP_NET_TX_BUFS; i++) {
		struct onrp_net_txq *q = &n->tx[i];

		if (!q->used || q->mac_handle == 0 || q->mac_handle != t->handle) {
			continue;
		}
		q->mac_handle = 0;
		if (t->delivered && q->next < q->len) {
			q->off = q->next;
			break; /* more to send: pump() below */
		}
		*done = (struct onrp_net_tx){
			.handle = q->handle, .dst = q->dst, .delivered = t->delivered,
			.segs = q->segs,
		};
		q->used = false;
		if (t->delivered) {
			n->stats.out++;
		} else {
			n->stats.lost++;
		}
		r = 1;
		break;
	}
	/* Not from a flush (association gone): nothing to send there now. */
	if (t->delivered) {
		pump(n, mac);
	}
	return r;
}

int onrp_net_on_mac_data(struct onrp_net *n, struct onrp_mac *mac,
			 const struct onrp_mac_data_rx *d, struct onrp_net_rx *out)
{
	uint64_t now = mac->env->now(mac->env->ctx);
	int err = onrp_net_rx(n, d->peer_long_id, d->sdu, d->len,
			      (uint32_t)(now / ONRP_PHY_TICKS_PER_MS), out);

	out->rssi_2 = d->rssi_2;
	return err;
}

size_t onrp_net_send_one_max(const struct onrp_net *n, const struct onrp_mac *mac, uint32_t dst,
			     uint16_t ep)
{
	return onrp_net_one_pdu_max(n, dst, ep, onrp_mac_data_max(mac));
}
