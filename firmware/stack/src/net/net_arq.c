// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * OpenNR+ data service: QoS 1 (rule Q1) — a CVG flow of service
 * type 4 (TS 103 636-5 6.2.2.6) on the endpoints served with `arq`: the
 * destination's CVG confirms each SDU, the sender repeats it until it did
 * or its lifetime is over; duplicates are removed (6.2.5, net.c). End to
 * end: a router passes the SDUs and the feedback on like any other; what a
 * hop confirmed (HARQ, the DLC's repeats) may still die in a router.
 *
 *  - Sending: the SDU keeps its TX buffer after its link took it, and
 *    waits for an ARQ Feedback IE (6.3.9) naming its sequence number —
 *    the transmission window (6.2.9) is the TX buffers, one always left
 *    for other traffic (impl.: W_MAX as a system configuration, 6.2.9.1).
 *  - No feedback after cvg.arq_retry_ms: the whole SDU again, with its
 *    sequence number; then after twice that, up to 16 times it, each at a
 *    random point in the second half of the wait (rule N1). Impl.: 6.2.10
 *    names the NACK that asks for a retransmission, and leaves the
 *    receiver's feedback timing open; a lost SDU and a lost ACK both look
 *    like silence at the sender, and the receiver's Duplicate Removal
 *    makes the repeat harmless. A NACK is taken too: at once.
 *  - An SDU that went out in several segments is asked about instead
 *    (ARQ Poll IE, 6.3.10): it may still be on its way over a
 *    slow last hop, and sending 1500 octets again costs that hop minutes.
 *    The poll travels behind the segments — every hop passes on in the
 *    order of arrival — so when it arrives and the SDU is not complete, a
 *    segment was lost: NACK, and the whole SDU goes again at once (what
 *    the far end holds of it stays, the repeat fills it).
 *  - cvg.arq_life_ms after it was handed over (CVG_TX_discard_timer,
 *    6.2.11) it is given up.
 *  - Receiving: every complete SDU of such a flow — the first copy and
 *    each duplicate — is answered with an ARQ Feedback IE, ACK for that
 *    sequence number (format 1, Feedback info 000), as an SDU of its own
 *    back to the source (the timing is ours: at once). An ARQ Poll IE
 *    (6.3.10) is answered with ACK or NACK for the number it names.
 *  - Exactly once holds while both ends keep their flow state: a receiver
 *    that restarted takes a repeat as new (its application must tell, as
 *    the events' numbers do, doc/node/sensor-app.org).
 *
 * This file: the state; what needs the MAC is in net_arq_mac.c.
 */

#include <onrp/util.h>

#include "net_priv.h"

#define BACKOFF_MAX 4U /* the wait doubles up to 2^4 times cvg.arq_retry_ms */

static uint32_t mix(uint32_t x)
{
	x ^= x >> 16;
	x *= 0x7FEB352DU;
	x ^= x >> 15;
	x *= 0x846CA68BU;
	return x ^ (x >> 16);
}

void net_arq_begin(const struct onrp_net *n, struct onrp_net_txq *q, uint64_t now_us)
{
	q->arq = net_ep_arq(n, q->ep) ? NET_ARQ_SEND : NET_ARQ_NO;
	q->arq_tries = 0;
	q->arq_segs = 0;
	q->arq_long = q->arq_nack = false;
	q->arq_due_us = 0;
	q->arq_end_us = now_us + (uint64_t)n->cfg.arq_life_ms * 1000U;
}

void onrp_net_life_left(struct onrp_net *n, const struct onrp_mac *mac, int handle,
			uint32_t left_ms)
{
	const uint64_t end = mac != NULL ? net_now_us(mac) + (uint64_t)left_ms * 1000U : 0U;

	for (unsigned int i = 0; n != NULL && mac != NULL && i < ONRP_NET_TX_BUFS; i++) {
		struct onrp_net_txq *q = &n->tx[i];

		if (q->used && (int)q->handle == handle && q->arq != NET_ARQ_NO &&
		    end < q->arq_end_us) {
			q->arq_end_us = end;
		}
	}
}

void net_arq_wait(struct onrp_net *n, struct onrp_net_txq *q, uint64_t now_us)
{
	uint64_t base = ((uint64_t)n->cfg.arq_retry_ms * 1000U)
			<< ONRP_MIN((unsigned int)q->arq_tries, BACKOFF_MAX);
	uint64_t half = base / 2U;

	if (q->arq_segs != 0U) {
		q->arq_long = q->arq_segs > 1U; /* the pass that just went out */
		q->arq_segs = 0;
	}
	q->arq = NET_ARQ_WAIT;
	q->mac_handle = 0;
	q->pdu_live = false;
	q->off = q->next = 0; /* a repeat starts with its first segment */
	q->arq_due_us = now_us + half +
			mix(q->handle ^ ((uint32_t)q->arq_tries << 24) ^ (uint32_t)now_us) %
				(half + 1U);
}

/* a at or before b in the 12-bit sequence space. */
static bool sn_le(uint16_t a, uint16_t b)
{
	return ((b - a) & ONRP_CVG_SN_MASK) < (ONRP_CVG_SN_MASK + 1U) / 2U;
}

void net_arq_in(struct onrp_net *n, uint32_t src, const struct onrp_cvg_arq *a)
{
	if (a->poll) {
		/* 6.2.10: "shall respond with the ARQ Feedback IE". */
		const struct onrp_net_flow *f = net_flow(n, src, a->ep);

		net_arq_owe(n, src, a->ep, a->sn, f == NULL || !net_flow_rx_seen(f, a->sn));
		return;
	}
	n->stats.fb_in++;
	for (unsigned int i = 0; i < ONRP_NET_TX_BUFS; i++) {
		struct onrp_net_txq *q = &n->tx[i];

		if (!q->used || q->ctl || q->dst != src || q->ep != a->ep ||
		    (q->arq != NET_ARQ_SEND && q->arq != NET_ARQ_WAIT) ||
		    (a->info == ONRP_CVG_FB_SDU ? q->cvg_sn != a->sn : !sn_le(q->cvg_sn, a->sn))) {
			continue;
		}
		if (!a->nack) {
			q->arq = NET_ARQ_OK; /* reported by onrp_net_arq_poll() */
		} else if (q->arq == NET_ARQ_WAIT) {
			q->arq_due_us = 0; /* again, now */
			q->arq_nack = true;
		}
	}
}

void net_arq_owe(struct onrp_net *n, uint32_t dst, uint16_t ep, uint16_t sn, bool nack)
{
	struct onrp_net_fb *e = NULL;

	for (unsigned int i = 0; i < ONRP_NET_FB_MAX; i++) {
		struct onrp_net_fb *x = &n->fb[i];

		if (x->used && x->dst == dst && x->ep == ep && x->sn == sn) {
			x->nack = nack;
			return; /* owed already */
		}
		if (!x->used && e == NULL) {
			e = x;
		}
	}
	if (e == NULL) {
		n->stats.fb_drop++; /* its sender repeats, we answer then */
		return;
	}
	*e = (struct onrp_net_fb){.used = true, .nack = nack, .dst = dst, .ep = ep, .sn = sn};
}
