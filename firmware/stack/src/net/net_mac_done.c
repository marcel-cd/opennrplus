// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * OpenNR+ data service on the MAC core: what the MAC reports back about
 * the SDUs going out (TS 103 636-5 5.2.6, 5.2.7.2; net_mac.c sends).
 *
 *  - Delivered: the next segment. Given up by the MAC: the same DLC SDU
 *    again, before anything new, with its sequence number, until
 *    dlc.tx_discard_ms after it was formed (5.2.7.2; checked when the
 *    MAC reports, the NOTE there) — then the CVG SDU is lost.
 *  - Flushed (the association ended, -4 5.8.6: the MAC's buffers go
 *    with it) or refused for want of one: the same — it waits for the
 *    next parent within its lifetime (4.5c-2: a router that moves or
 *    loses its parent keeps what it queued; before, it was lost).
 *  - A PT's association: what waited goes now (onrp_net_on_mac_assoc()).
 *  - The MAC stopped: its queue is gone without a word (a start begins
 *    with an empty one) — what it had is taken back, as when flushed
 *    (onrp_net_on_mac_stop()).
 */

#include <onrp/mac/core.h>
#include <onrp/mac/data.h>

#include "net_priv.h"

/* The PDU of q the MAC had is done. True: the SDU is finished (*done). */
static bool pdu_done(struct onrp_net *n, struct onrp_mac *mac, struct onrp_net_txq *q,
		     const struct onrp_mac_data_tx *t, struct onrp_net_tx *done)
{
	bool expired = false;

	q->mac_handle = 0;
	if (q->arq == NET_ARQ_OK || q->arq == NET_ARQ_LOST) {
		return false; /* QoS 1, settled meanwhile: onrp_net_arq_poll() */
	}
	if (t->delivered) {
		q->pdu_live = false;
		q->off = q->next;
		if (q->off < q->len) {
			return false; /* the next segment: net_pump() */
		}
	} else {
		/* 5.2.6: back to the transmission buffer — also when flushed —
		 * unless its lifetime is over (5.2.7.2). */
		expired = net_now_us(mac) - q->pdu_since_us >= (uint64_t)n->cfg.tx_discard_ms * 1000U;
		if (!expired) {
			return false;
		}
		n->stats.expired += q->arq == NET_ARQ_NO ? 1U : 0U;
	}
	if (q->ctl) {
		q->used = false; /* ARQ signalling: nobody waits for it */
		return false;
	}
	if (q->arq == NET_ARQ_SEND) {
		/* QoS 1: through its link, or given up there — the far end's
		 * feedback decides (net_arq.c). */
		net_arq_wait(n, q, net_now_us(mac));
		return false;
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

	/* What went on over a link (net_fwdq.c), by MAC and handle: a
	 * router's PT and FT count handles apart. */
	if (net_fwd_done(n, mac, t, net_now_us(mac))) {
		if (!t->flushed) {
			net_fwd_pump(n, net_now_us(mac));
		}
		return 0;
	}
	for (unsigned int i = 0; i < ONRP_NET_TX_BUFS; i++) {
		struct onrp_net_txq *q = &n->tx[i];

		/* By instance and handle: a router's PT and FT count apart. */
		if (q->used && q->mac == mac && q->mac_handle != 0 && q->mac_handle == t->handle) {
			r = pdu_done(n, mac, q, t, done) ? 1 : 0;
			break;
		}
	}
	/* Not from a flush (association gone): nothing to send there now. */
	if (!t->flushed) {
		net_pump(n, mac);
		net_fwd_pump(n, net_now_us(mac));
	}
	return r;
}

void onrp_net_on_mac_assoc(struct onrp_net *n, struct onrp_mac *mac)
{
	if (n == NULL || mac == NULL) {
		return;
	}
	net_pump(n, mac); /* what waited for a parent */
	if (mac == n->up) {
		net_fwd_pump(n, net_now_us(mac));
	}
}

void onrp_net_give_up(struct onrp_net *n)
{
	for (unsigned int i = 0; n != NULL && i < ONRP_NET_TX_BUFS; i++) {
		struct onrp_net_txq *q = &n->tx[i];

		if (q->used && q->arq != NET_ARQ_NO && !q->ctl) {
			q->mac_handle = 0;
			q->arq = NET_ARQ_LOST; /* onrp_net_arq_poll() reports it */
		} else if (q->used) {
			q->used = false;
			n->stats.lost++;
		}
	}
}

void onrp_net_on_mac_stop(struct onrp_net *n, const struct onrp_mac *mac)
{
	if (n == NULL || mac == NULL) {
		return;
	}
	/* 5.2.6, as when flushed: back to the transmission buffer, again
	 * once the MAC runs, within its lifetime (5.2.7.2; net_pump()).
	 * Left as it was, the SDU would wait for a report that never comes,
	 * and every later one to that peer behind it, until no buffer is
	 * free. */
	for (unsigned int i = 0; i < ONRP_NET_TX_BUFS; i++) {
		if (n->tx[i].used && n->tx[i].mac == mac) {
			n->tx[i].mac_handle = 0;
		}
	}
	for (unsigned int i = 0; i < ONRP_NET_FWD_BUFS; i++) {
		if (n->fwd[i].used && n->fwd[i].mac == mac) {
			n->fwd[i].mac_handle = 0;
		}
	}
}
