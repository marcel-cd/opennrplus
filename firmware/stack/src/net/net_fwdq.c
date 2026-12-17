// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * OpenNR+ data service: DLC SDUs on their way on over a link
 * — a router's children's uplinks to its parent (net_fwd.c), the
 * downlinks it passes to a child (net_down.c), a sink's flooded copies,
 * a node's Route Register or Route Error (net_route.c).
 *
 *  - What goes on is the DLC SDU as it came — routing header and CVG PDU,
 *    or the DLC Extension header chain (dlc_ext.c) — with the Hop-count
 *    one higher and the time it spent here added to the Delay field
 *    (5.3.4), under a DLC header of the new link: the next DLC sequence
 *    number, its own lifetime (5.2.7.2) and repeats (5.2.6), as our own
 *    SDUs have. A source that sent no Hop-count gets one: 2, the first
 *    forwarder's (impl.). A chain without Next Hop Address IEs left and
 *    with a CVG PDU goes on without the Extension header (0010).
 *  - One PDU in the MAC per link (MAC and peer) at a time, oldest first,
 *    beside our own one (net_mac.c): a slot carries a TB per occurrence
 *    either way.
 *  - Without the link, and those its MAC flushed when an association
 *    ended (a loss, a move), wait until their lifetime
 *    (dlc.tx_discard_ms) is over; an association sends them
 *    (onrp_net_on_mac_assoc(), net_mac_done.c).
 */

#include <errno.h>
#include <string.h>

#include <onrp/mac/core.h>
#include <onrp/mac/data.h>
#include <onrp/util.h>

#include "net_priv.h"

int net_fwd_put(struct onrp_net *n, struct onrp_mac *mac, uint32_t peer, const uint8_t *sdu,
		size_t len, bool ext, uint64_t in_us)
{
	struct onrp_net_fwd *q = NULL;

	for (unsigned int i = 0; i < ONRP_NET_FWD_BUFS && q == NULL; i++) {
		q = n->fwd[i].used ? NULL : &n->fwd[i];
	}
	if (mac == NULL || q == NULL || len > sizeof(q->sdu)) {
		n->stats.fwd_lost++;
		net_fwd_room(n);
		return q == NULL ? -ENOBUFS : -EMSGSIZE;
	}
	*q = (struct onrp_net_fwd){.used = true, .ext = ext, .mac = mac, .peer = peer,
				   .len = (uint16_t)len, .in_us = in_us};
	memcpy(q->sdu, sdu, len);
	net_fwd_pump(n, net_now_us(mac));
	net_fwd_room(n);
	return 0;
}

/* 5.3.4: Hop-count + 1, the Delay field plus the time here. */
static void hop(struct onrp_dlc_route *r, uint64_t in_us, uint64_t now_us)
{
	if (r->hops == ONRP_DLC_HOPS_NONE) {
		r->hops = ONRP_DLC_HOPS_COUNT;
		r->hop_count = 2;
	} else {
		r->hop_count = (uint8_t)ONRP_MIN((uint32_t)r->hop_count + 1U, 255U);
	}
	if (r->has_delay) {
		uint64_t d = (uint64_t)r->delay_us + (now_us - in_us);

		r->delay_us = d > UINT32_MAX ? UINT32_MAX : (uint32_t)d;
	}
}

/* The routing header, then the CVG PDU (0010). */
static int plain(const struct onrp_dlc_route *r, const uint8_t *cvg, size_t cvg_len, uint16_t sn,
		 uint8_t *out, size_t cap)
{
	int h = onrp_dlc_hdr1_encode(true, ONRP_DLC_SI_COMPLETE, sn, 0, out, cap);
	int b = h < 0 ? h : onrp_dlc_route_encode(r, &out[h], cap - (size_t)h);

	if (b < 0) {
		return b;
	}
	if ((size_t)(h + b) + cvg_len > cap) {
		return -EMSGSIZE;
	}
	memcpy(&out[h + b], cvg, cvg_len);
	return h + b + (int)cvg_len;
}

/* The DLC PDU of q as it goes now: its length, or < 0. */
static int build(const struct onrp_net_fwd *q, uint16_t sn, uint64_t now_us, uint8_t *out,
		 size_t cap)
{
	struct onrp_dlc_route r;
	struct onrp_dlc_ext x;
	int k, h, b;

	if (!q->ext) {
		k = onrp_dlc_route_decode(q->sdu, q->len, &r);
		if (k < 0) {
			return k;
		}
		hop(&r, q->in_us, now_us);
		return plain(&r, &q->sdu[k], q->len - (size_t)k, sn, out, cap);
	}
	k = onrp_dlc_ext_decode(q->sdu, q->len, &x);
	if (k < 0) {
		return k;
	}
	hop(&x.route, q->in_us, now_us);
	if (x.n_hops == 0 && x.kind == ONRP_DLC_EXT_CVG) {
		return plain(&x.route, x.cvg, x.cvg_len, sn, out, cap);
	}
	h = onrp_dlc_hdr1_ext_encode(ONRP_DLC_SI_COMPLETE, sn, 0, out, cap);
	b = h < 0 ? h : onrp_dlc_ext_encode(&x, &out[h], cap - (size_t)h);
	return b < 0 ? b : h + b;
}

static int push(struct onrp_net *n, struct onrp_net_fwd *q, uint64_t now_us)
{
	uint8_t pdu[ONRP_MAC_SDU_MAX];
	uint16_t sn = q->pdu_live ? q->dlc_sn : n->dlc_sn;
	size_t cap = ONRP_MIN(sizeof(pdu), onrp_mac_data_max_to(q->mac, q->peer));
	/* 5.3.4: the time here until it has gone out — the MAC's wait for the
	 * link's occurrence with it (onrp_mac_data_wait_us(), an estimate). */
	int len = build(q, sn, now_us + onrp_mac_data_wait_us(q->mac, q->peer), pdu, cap);
	int h;

	if (len < 0) {
		return len;
	}
	h = onrp_mac_data_send(q->mac, q->peer, pdu, (size_t)len);
	if (h <= 0) {
		return h < 0 ? h : -EIO;
	}
	q->mac_handle = (uint32_t)h;
	if (q->pdu_live) {
		q->retx++;
		n->stats.fwd_retx++;
		return 0;
	}
	/* 5.2.3.1, 5.2.7.2: as one of our own DLC SDUs (net_mac.c). */
	q->pdu_live = true;
	q->dlc_sn = sn;
	q->since_us = now_us;
	n->dlc_sn = (uint16_t)((n->dlc_sn + 1U) & ONRP_DLC_SN_MASK);
	return 0;
}

static bool same_link(const struct onrp_net_fwd *a, const struct onrp_net_fwd *b)
{
	return a->mac == b->mac && a->peer == b->peer;
}

/* The oldest one waiting on a link that has none in the MAC and was not
 * found full in this round (blocked). */
static struct onrp_net_fwd *next_one(struct onrp_net *n, const bool *blocked)
{
	struct onrp_net_fwd *best = NULL;

	for (unsigned int i = 0; i < ONRP_NET_FWD_BUFS; i++) {
		struct onrp_net_fwd *q = &n->fwd[i];
		bool ok = q->used && q->mac_handle == 0 && !blocked[i];

		for (unsigned int j = 0; ok && j < ONRP_NET_FWD_BUFS; j++) {
			ok = !(n->fwd[j].used && same_link(q, &n->fwd[j]) &&
				 (n->fwd[j].mac_handle != 0 || blocked[j]));
		}
		if (ok && (best == NULL || q->in_us < best->in_us)) {
			best = q;
		}
	}
	return best;
}

void net_fwd_pump(struct onrp_net *n, uint64_t now_us)
{
	uint64_t life = (uint64_t)n->cfg.tx_discard_ms * 1000U;
	bool blocked[ONRP_NET_FWD_BUFS] = {false};
	struct onrp_net_fwd *q;

	for (unsigned int i = 0; i < ONRP_NET_FWD_BUFS; i++) {
		q = &n->fwd[i];
		if (q->used && q->mac_handle == 0 && now_us - q->in_us >= life) {
			q->used = false; /* waited its lifetime (H1: no link) */
			n->stats.fwd_lost++;
		}
	}
	while ((q = next_one(n, blocked)) != NULL) {
		int err = push(n, q, now_us);

		if (err == -ENOBUFS || err == -EAGAIN || err == -EMSGSIZE) {
			/* No room in the MAC yet: the next indication; not
			 * associated: its (re)association (H1); longer than the
			 * link carries just now (random access while it
			 * associates anew, a lower MCS): its slot again — a
			 * forwarded SDU is not cut anew. Its lifetime bounds
			 * the wait (5.2.7.2). */
			blocked[q - n->fwd] = true;
		} else if (err != 0) {
			q->used = false; /* refused for good (too long, no such child) */
			n->stats.fwd_lost++;
		}
	}
	net_fwd_room(n);
}

int net_fwd_done(struct onrp_net *n, const struct onrp_mac *mac, const struct onrp_mac_data_tx *t,
		 uint64_t now_us)
{
	for (unsigned int i = 0; i < ONRP_NET_FWD_BUFS; i++) {
		struct onrp_net_fwd *q = &n->fwd[i];

		if (!q->used || q->mac != mac || q->mac_handle == 0 || q->mac_handle != t->handle) {
			continue;
		}
		q->mac_handle = 0;
		if (t->delivered) {
			q->used = false;
			n->stats.fwd_out++;
		} else if (now_us - q->since_us >= (uint64_t)n->cfg.tx_discard_ms * 1000U) {
			q->used = false; /* its lifetime is over */
			n->stats.fwd_lost++;
		}
		/* else 5.2.6: the same DLC SDU again (net_fwd_pump()) — also
		 * when flushed: the association went, not the SDU (its next
		 * parent takes it) */
		return 1;
	}
	return 0;
}
