// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * OpenNR+ data service on the MAC core (<onrp/net.h>): an SDU given to
 * send — checked, into a TX buffer with its flow's next CVG sequence
 * number (TS 103 636-5 6.2.7), its first DLC PDU into the MAC if the link
 * is free (net_mac.c). Two kinds of link (rule J1): a join link takes the
 * join's messages and nothing else, and those go over no other link.
 */

#include <errno.h>
#include <string.h>

#include <onrp/cvg/ep.h>
#include <onrp/mac/core.h>
#include <onrp/mac/data.h>

#include "net_priv.h"

/* A free TX buffer that holds len octets, a short one before a long one
 * (the entries are in that order); for a QoS 1 SDU only while
 * another stays free — its feedback and other traffic must still get out
 * (the window, 6.2.9). */
static struct onrp_net_txq *buf_take(struct onrp_net *n, bool arq, size_t len)
{
	struct onrp_net_txq *q = NULL;
	unsigned int n_free = 0;

	for (unsigned int i = 0; i < ONRP_NET_TX_BUFS; i++) {
		if (!n->tx[i].used) {
			n_free++;
			q = q == NULL && n->tx[i].cap >= len ? &n->tx[i] : q;
		}
	}
	return arq && n_free < 2U ? NULL : q;
}

static int send(struct onrp_net *n, struct onrp_mac *mac, uint32_t dst, uint16_t ep, bool join,
		const uint8_t *pre, size_t pre_len, const uint8_t *payload, size_t len)
{
	struct onrp_net_txq *q = NULL;
	struct onrp_net_flow *f;
	int err;

	if (n == NULL || mac == NULL || (payload == NULL && len != 0) ||
	    (pre == NULL && pre_len != 0)) {
		return -EINVAL;
	}
	len += pre_len; /* the message is the two together */
	if (!net_ep_tx(n, ep)) {
		return -ENOENT;
	}
	net_pump(n, mac); /* what waited, and its lifetimes */
	if (onrp_net_overhead(n, dst, ep) == 0) {
		return -EINVAL;
	}
	/* Over a join link only the join. */
	if (join && (ep != ONRP_CVG_EP_COJP || !onrp_mac_link_pledge(mac, dst))) {
		n->stats.join_only++;
		return -EPERM;
	}
	/* Past the reassembly buffer, or more than one PDU where the MAC SDU
	 * leaves no room for a later segment (MCS1 down, 2 subslots). */
	if (len > ONRP_NET_TX_MAX ||
	    (len > onrp_net_one_pdu_max(n, dst, ep, net_mac_max(mac, dst, join)) &&
	     onrp_net_seg_max(n, dst, ep, net_mac_max(mac, dst, join)) == 0)) {
		n->stats.too_long++;
		return -EMSGSIZE;
	}
	if (net_share_full(n, mac, dst)) {
		n->stats.share_full++; /* the others' way stays free (net_share.c) */
		return -ENOBUFS;
	}
	q = buf_take(n, net_ep_arq(n, ep), len);
	if (q == NULL) {
		return -ENOBUFS;
	}
	f = join ? net_flow_join(n, dst) : net_flow(n, dst, ep);
	n->tx_seq = n->tx_seq >= 0x7FFFFFFFU ? 1U : n->tx_seq + 1U;
	/* The link: the sink's next hop (by route), a PT's parent (0),
	 * a router's pledge (the relay). */
	/* Field by field: no 256-octet temporary on the stack. */
	q->used = true;
	q->pdu_live = false;
	q->mac = mac;
	q->peer = n->sink || (n->down != NULL && mac == n->down) ? dst : 0U;
	q->dst = dst;
	q->handle = n->tx_seq;
	q->mac_handle = 0;
	q->ep = ep;
	q->cvg_sn = f->tx_sn;
	q->len = (uint16_t)len;
	q->off = q->next = 0;
	q->segs = q->retx = 0;
	q->ctl = false;
	q->join = join;
	q->in_us = net_now_us(mac);
	net_arq_begin(n, q, q->in_us); /* QoS 1 on a service type 4 endpoint */
	if (pre_len != 0) {
		memcpy(q->sdu, pre, pre_len);
	}
	if (len > pre_len) {
		memcpy(q->sdu + pre_len, payload, len - pre_len);
	}
	err = net_mac_try(n, mac, q);
	/* QoS 1 waits for a link (its lifetime runs); else -EAGAIN: not
	 * associated / no such child. */
	if (err && err != -ENOBUFS && !(err == -EAGAIN && q->arq != NET_ARQ_NO)) {
		q->used = false;
		return err;
	}
	net_flow_sent(n, f);
	return (int)q->handle;
}

int onrp_net_send(struct onrp_net *n, struct onrp_mac *mac, uint32_t dst, uint16_t ep,
		  const uint8_t *payload, size_t len)
{
	return onrp_net_send_pre(n, mac, dst, ep, NULL, 0, payload, len);
}

int onrp_net_send_pre(struct onrp_net *n, struct onrp_mac *mac, uint32_t dst, uint16_t ep,
		      const uint8_t *pre, size_t pre_len, const uint8_t *payload, size_t len)
{
	/* A node that joins has the one link; an FT's join links are for
	 * onrp_net_send_join() only. */
	bool join = n != NULL && mac != NULL && !n->sink && mac != n->down &&
		    onrp_mac_link_pledge(mac, dst);

	return send(n, mac, dst, ep, join, pre, pre_len, payload, len);
}

int onrp_net_send_join(struct onrp_net *n, struct onrp_mac *mac, uint32_t pledge,
		       const uint8_t *msg, size_t len)
{
	return send(n, mac, pledge, ONRP_CVG_EP_COJP, true, NULL, 0, msg, len);
}

int net_ctl_send(struct onrp_net *n, struct onrp_mac *mac, uint32_t dst, uint16_t ep,
		 const uint8_t *cvg, size_t len)
{
	struct onrp_net_txq *q = buf_take(n, false, len);
	int err;

	if (q == NULL) {
		return -ENOBUFS;
	}
	n->tx_seq = n->tx_seq >= 0x7FFFFFFFU ? 1U : n->tx_seq + 1U;
	q->used = true;
	q->ctl = true;
	q->join = false; /* a join link has no QoS 1 */
	q->arq = NET_ARQ_NO;
	q->pdu_live = false;
	q->mac = mac;
	q->peer = n->sink || (n->down != NULL && mac == n->down) ? dst : 0U;
	q->dst = dst;
	q->handle = n->tx_seq;
	q->mac_handle = 0;
	q->ep = ep;
	q->cvg_sn = 0;
	q->len = (uint16_t)len;
	q->off = q->next = 0;
	q->segs = q->retx = 0;
	q->in_us = net_now_us(mac);
	memcpy(q->sdu, cvg, len);
	err = net_mac_try(n, mac, q);
	if (err && err != -ENOBUFS) {
		q->used = false;
		return err; /* no way there now */
	}
	return 0;
}
