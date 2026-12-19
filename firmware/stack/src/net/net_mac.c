// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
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
 * queues stay free for the other links. What the MAC reports back:
 * net_mac_done.c.
 *
 * The Delay field (5.3.4) carries the time from the SDU's arrival here
 * until its PDU has gone out: the time here, and the MAC's wait for the
 * link's occurrence as the MAC tells it now (onrp_mac_data_wait_us(), an
 * estimate). A PDU sent again by the DLC (5.2.6) says its time anew.
 */

#include <errno.h>
#include <string.h>

#include <onrp/mac/core.h>
#include <onrp/mac/data.h>

#include "net_priv.h"

uint64_t net_now_us(const struct onrp_mac *mac)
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
		if (q->arq >= NET_ARQ_WAIT) {
			continue; /* QoS 1: out, waiting for the far end (net_arq.c) */
		}
		if (best == NULL || (int32_t)(q->handle - best->handle) < 0) {
			best = q;
		}
	}
	return best;
}

/* The DLC PDU of q that is due — its next segment as a new DLC SDU, or
 * the live one again — into the MAC: 0, or the MAC's error. */
/* The MAC's room to peer, less the path's IEs. */
static size_t room(const struct onrp_mac *mac, uint32_t peer, size_t less)
{
	size_t m = onrp_mac_data_max_to(mac, peer);

	return m > less ? m - less : 0U;
}

static int push(struct onrp_net *n, struct onrp_mac *mac, struct onrp_net_txq *q)
{
	uint8_t pdu[ONRP_MAC_SDU_MAX];
	uint64_t now = net_now_us(mac);
	uint64_t waited = now - q->in_us;
	uint16_t sn = q->pdu_live ? q->dlc_sn : n->dlc_sn;
	struct net_dl dl = {0};
	size_t taken;

	bool down = n->sink && !net_ep_local(q->ep); /* hop by hop: no path (CDD, update) */

	if (down && net_dl_plan(n, mac, q, &dl) != 0) {
		return -EAGAIN; /* no path, no router: no such child (as before) */
	}

	/* 5.3.4: ... and the MAC's wait for the link's occurrence (the link
	 * a downlink's path begins with is known now). */
	waited += onrp_mac_data_wait_us(mac, q->peer);

	uint32_t delay = waited > UINT32_MAX ? UINT32_MAX : (uint32_t)waited;
	int k;

	if (q->ctl) { /* ARQ signalling: the CVG PDU as it is */
		k = net_pdu_build_raw(n, q->dst, q->ep, sn, delay, q->sdu, q->len,
				      room(mac, q->peer, dl.room), pdu, sizeof(pdu));
		taken = q->len;
	} else {
		k = onrp_net_pdu_build(n, q->dst, q->ep, q->cvg_sn, sn, delay, q->sdu, q->len,
				       q->off, room(mac, q->peer, dl.room), pdu, sizeof(pdu),
				       &taken);
	}

	k = k < 0 || !down ? k : net_dl_finish(n, mac, &dl, !q->pdu_live, pdu, k, sizeof(pdu));
	if (k < 0) {
		return k;
	}

	int h = onrp_mac_data_send(mac, q->peer, pdu, (size_t)k);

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
	q->arq_segs++;
	n->dlc_sn = (uint16_t)((n->dlc_sn + 1U) & ONRP_DLC_SN_MASK);
	n->stats.pdu_out++;
	return 0;
}

/* Its lifetime is over (5.2.7.2; one never formed: since it came). */
static bool expired(const struct onrp_net *n, const struct onrp_mac *mac,
		    const struct onrp_net_txq *q)
{
	return net_now_us(mac) - (q->pdu_live ? q->pdu_since_us : q->in_us) >=
	       (uint64_t)n->cfg.tx_discard_ms * 1000U;
}

/* Every link without a PDU in the MAC: its next one. An SDU past its
 * lifetime, or one the MAC refuses for good (no such child), is
 * dropped; one it has no room or no association for now waits for the
 * next indication or association. */
void net_pump(struct onrp_net *n, struct onrp_mac *mac)
{
	for (unsigned int i = 0; i < ONRP_NET_TX_BUFS; i++) {
		struct onrp_net_txq *q;
		bool busy;

		if (!n->tx[i].used || n->tx[i].mac != mac) {
			continue; /* none, or the other instance's (a router) */
		}
		q = link_head(n, n->tx[i].peer, &busy);
		if (busy || q != &n->tx[i]) {
			continue;
		}

		/* QoS 1 waits out its own lifetime (6.2.11, net_arq_mac.c). */
		if (q->arq == NET_ARQ_NO && expired(n, mac, q)) {
			q->used = false; /* 5.2.7.2, waiting for a parent */
			n->stats.expired++;
			n->stats.lost++;
			continue;
		}

		int err = push(n, mac, q);

		if (err && err != -ENOBUFS && err != -EAGAIN) {
			if (q->arq != NET_ARQ_NO) {
				q->arq = NET_ARQ_LOST; /* reported (onrp_net_arq_poll()) */
				continue;
			}
			q->used = false;
			n->stats.lost++;
		}
	}
}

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

int onrp_net_send(struct onrp_net *n, struct onrp_mac *mac, uint32_t dst, uint16_t ep,
		  const uint8_t *payload, size_t len)
{
	return onrp_net_send_pre(n, mac, dst, ep, NULL, 0, payload, len);
}

int onrp_net_send_pre(struct onrp_net *n, struct onrp_mac *mac, uint32_t dst, uint16_t ep,
		      const uint8_t *pre, size_t pre_len, const uint8_t *payload, size_t len)
{
	struct onrp_net_txq *q = NULL;
	struct onrp_net_flow *f;
	bool busy;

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
	if (ep != ONRP_CVG_EP_COJP && onrp_mac_link_pledge(mac, dst)) {
		n->stats.join_only++;
		return -EPERM;
	}
	/* Past the reassembly buffer, or more than one PDU where the MAC SDU
	 * leaves no room for a later segment (MCS1 down, 2 subslots). */
	if (len > ONRP_NET_TX_MAX ||
	    (len > onrp_net_send_one_max(n, mac, dst, ep) &&
	     onrp_net_seg_max(n, dst, ep, onrp_mac_data_max_to(mac, dst)) == 0)) {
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
	f = net_flow(n, dst, ep);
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
	q->in_us = net_now_us(mac);
	net_arq_begin(n, q, q->in_us); /* QoS 1 on a service type 4 endpoint */
	if (pre_len != 0) {
		memcpy(q->sdu, pre, pre_len);
	}
	if (len > pre_len) {
		memcpy(q->sdu + pre_len, payload, len - pre_len);
	}
	if (link_head(n, q->peer, &busy) == q) {
		int err = push(n, mac, q);

		/* QoS 1 waits for a link (its lifetime runs); else -EAGAIN: not
		 * associated / no such child. */
		if (err && err != -ENOBUFS && !(err == -EAGAIN && q->arq != NET_ARQ_NO)) {
			q->used = false;
			return err;
		}
	}
	/* 6.2.7: the next SDU of the flow one higher. */
	f->tx_sn = (uint16_t)((f->tx_sn + 1U) & ONRP_CVG_SN_MASK);
	return (int)q->handle;
}

int net_ctl_send(struct onrp_net *n, struct onrp_mac *mac, uint32_t dst, uint16_t ep,
		 const uint8_t *cvg, size_t len)
{
	struct onrp_net_txq *q = buf_take(n, false, len);
	bool busy;

	if (q == NULL) {
		return -ENOBUFS;
	}
	n->tx_seq = n->tx_seq >= 0x7FFFFFFFU ? 1U : n->tx_seq + 1U;
	q->used = true;
	q->ctl = true;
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
	if (link_head(n, q->peer, &busy) == q) {
		int err = push(n, mac, q);

		if (err && err != -ENOBUFS) {
			q->used = false;
			return err; /* no way there now */
		}
	}
	return 0;
}
