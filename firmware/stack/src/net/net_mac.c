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
 * queues stay free for the other links. A new SDU: net_send.c; what the
 * MAC reports back: net_mac_done.c.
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

size_t net_mac_max(const struct onrp_mac *mac, uint32_t peer, bool join)
{
	return !join && onrp_mac_link_pledge(mac, peer) ? onrp_mac_data_max(mac)
							: onrp_mac_data_max_to(mac, peer);
}

/* On of's link: the SDU with a PDU in the MAC, or the oldest waiting one.
 * A join link is one of its own, also under a member's Long RD ID. */
static struct onrp_net_txq *link_head(struct onrp_net *n, const struct onrp_net_txq *of, bool *busy)
{
	struct onrp_net_txq *best = NULL;

	*busy = false;
	for (unsigned int i = 0; i < ONRP_NET_TX_BUFS; i++) {
		struct onrp_net_txq *q = &n->tx[i];

		if (!q->used || q->peer != of->peer || q->join != of->join) {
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
static size_t room(const struct onrp_mac *mac, uint32_t peer, bool join, size_t less)
{
	size_t m = net_mac_max(mac, peer, join);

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

	/* Hop by hop (CDD, the update) and over a join link: no path. */
	bool down = n->sink && !q->join && !net_ep_local(q->ep);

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
				      room(mac, q->peer, q->join, dl.room), pdu, sizeof(pdu));
		taken = q->len;
	} else {
		k = onrp_net_pdu_build(n, q->dst, q->ep, q->cvg_sn, sn, delay, q->sdu, q->len,
				       q->off, room(mac, q->peer, q->join, dl.room), pdu,
				       sizeof(pdu), &taken);
	}

	k = k < 0 || !down ? k : net_dl_finish(n, mac, &dl, !q->pdu_live, pdu, k, sizeof(pdu));
	if (k < 0) {
		return k;
	}

	int h = q->join ? onrp_mac_data_send_join(mac, q->peer, pdu, (size_t)k)
			: onrp_mac_data_send(mac, q->peer, pdu, (size_t)k);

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
		q = link_head(n, &n->tx[i], &busy);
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

void net_mac_recall(struct onrp_net *n, struct onrp_mac *mac, uint32_t peer)
{
	for (unsigned int i = 0; i < ONRP_NET_TX_BUFS; i++) {
		struct onrp_net_txq *q = &n->tx[i];

		if (q->used && q->mac == mac && !q->join && q->peer == peer) {
			/* 5.2.6: back to the transmission buffer. The MAC's
			 * copy ends with the child there; should it get both,
			 * its CVG drops the second (6.2.5). */
			q->mac_handle = 0;
		}
	}
	net_pump(n, mac);
}

int net_mac_try(struct onrp_net *n, struct onrp_mac *mac, struct onrp_net_txq *q)
{
	bool busy;

	return link_head(n, q, &busy) == q ? push(n, mac, q) : 0;
}
