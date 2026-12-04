// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * OpenNR+ data service, a router (plan 4.5): its children's uplinks on to
 * its parent (TS 103 636-5 5.2.8.2: "select the DLC entity set serving
 * the connection it has performed association with ... place data to the
 * TX buffer").
 *
 *  - What goes on is the DLC SDU as it came — routing header and CVG PDU,
 *    a segment stays a segment (the CVG runs end to end, 4.3.2) — with
 *    the Hop-count one higher and the time it spent here added to the
 *    Delay field (5.3.4), under a DLC header of the new link: the next
 *    DLC sequence number, its own lifetime (5.2.7.2) and repeats (5.2.6),
 *    as the router's own SDUs have. A source that sent no Hop-count gets
 *    one: 2, the first forwarder's (impl.).
 *  - Rule L1, 4 (doc/architecture.md): an uplink from ourselves came back
 *    round a loop; one at its Hop-limit — the source's, else
 *    ONRP_NET_HOP_LIMIT (impl.: the standard's field is for flooding) —
 *    went round one. Dropped, counted; on its own uplink back the router
 *    leaves its parent (onrp_mac_parent_leave(), 4.5c).
 *  - One forwarded PDU in the MAC at a time, oldest first, beside the
 *    router's own one (net_mac.c): the parent's slot carries a TB per
 *    occurrence either way.
 *  - Without a parent (rule H1, 4.5c) they wait in the buffers until
 *    their lifetime (dlc.tx_discard_ms) is over; the router's (re)
 *    association sends them (onrp_net_on_mac_assoc()). All buffers
 *    taken: "memory full" to the children (onrp_mac_memory_full_set()),
 *    until half are free again.
 */

#include <errno.h>
#include <string.h>

#include <onrp/mac/core.h>
#include <onrp/mac/data.h>
#include <onrp/util.h>

#include "net_priv.h"

_Static_assert(ONRP_NET_FWD_LEN == ONRP_MAC_SDU_MAX, "a forwarded SDU is one MAC SDU");

/* "Memory full" while every buffer is taken, until half are free (H1). */
static void room(struct onrp_net *n)
{
	unsigned int used = 0;

	for (unsigned int i = 0; i < ONRP_NET_FWD_BUFS; i++) {
		used += n->fwd[i].used;
	}
	if (n->down != NULL && (used == ONRP_NET_FWD_BUFS || used <= ONRP_NET_FWD_BUFS / 2U)) {
		(void)onrp_mac_memory_full_set(n->down, used == ONRP_NET_FWD_BUFS);
	}
}

void onrp_net_router_set(struct onrp_net *n, struct onrp_mac *up, struct onrp_mac *down)
{
	n->up = n->sink ? NULL : up;
	n->down = n->sink ? NULL : down;
}

int net_fwd_rx(struct onrp_net *n, const uint8_t *pdu, size_t len, uint64_t now_us)
{
	struct onrp_dlc_pdu p;
	struct onrp_dlc_route r;
	struct onrp_net_fwd *q = NULL;

	/* Anything else (no routing header, for us, broken) takes the
	 * ordinary way, which counts it. */
	if (onrp_dlc_pdu_decode(pdu, len, &p) != 0 || p.si != ONRP_DLC_SI_COMPLETE || !p.routed ||
	    onrp_dlc_route_decode(p.sdu, p.sdu_len, &r) < 0 || r.dst != NET_LONG_ID_BACKEND) {
		return -ENOENT;
	}
	if (r.src == n->long_id) {
		n->stats.loop++;
		(void)onrp_mac_parent_leave(n->up); /* rule L1, 4 */
		return -ELOOP;
	}

	uint32_t limit = r.hops == ONRP_DLC_HOPS_BOTH ? r.hop_limit : ONRP_NET_HOP_LIMIT;

	if (r.hops != ONRP_DLC_HOPS_NONE && r.hop_count >= limit) {
		n->stats.hop_limit++;
		return -ELOOP;
	}
	for (unsigned int i = 0; i < ONRP_NET_FWD_BUFS && q == NULL; i++) {
		q = n->fwd[i].used ? NULL : &n->fwd[i];
	}
	if (q == NULL || p.sdu_len > sizeof(q->sdu)) {
		n->stats.fwd_lost++;
		room(n);
		return q == NULL ? -ENOBUFS : -EMSGSIZE;
	}
	*q = (struct onrp_net_fwd){.used = true, .len = (uint16_t)p.sdu_len, .in_us = now_us};
	memcpy(q->sdu, p.sdu, p.sdu_len);
	n->stats.fwd_in++;
	net_fwd_pump(n, now_us);
	room(n);
	return ONRP_NET_FORWARDED;
}

/* The DLC PDU of q as it goes now: 5.3.4 Hop-count + 1, the Delay field
 * plus the time here; its length, or < 0. */
static int build(const struct onrp_net *n, const struct onrp_net_fwd *q, uint16_t sn,
		 uint64_t now_us, uint8_t *out, size_t cap)
{
	struct onrp_dlc_route r;
	int k = onrp_dlc_route_decode(q->sdu, q->len, &r);

	if (k < 0) {
		return k;
	}
	if (r.hops == ONRP_DLC_HOPS_NONE) {
		r.hops = ONRP_DLC_HOPS_COUNT;
		r.hop_count = 2;
	} else {
		r.hop_count = (uint8_t)ONRP_MIN((uint32_t)r.hop_count + 1U, 255U);
	}
	if (r.has_delay) {
		uint64_t d = (uint64_t)r.delay_us + (now_us - q->in_us);

		r.delay_us = d > UINT32_MAX ? UINT32_MAX : (uint32_t)d;
	}

	int h = onrp_dlc_hdr1_encode(true, ONRP_DLC_SI_COMPLETE, sn, 0, out, cap);
	int b = h < 0 ? h : onrp_dlc_route_encode(&r, &out[h], cap - (size_t)h);
	size_t cvg = q->len - (size_t)k;

	if (b < 0) {
		return b;
	}
	if ((size_t)(h + b) + cvg > cap) {
		return -EMSGSIZE;
	}
	memcpy(&out[h + b], &q->sdu[k], cvg);
	(void)n;
	return h + b + (int)cvg;
}

static int push(struct onrp_net *n, struct onrp_net_fwd *q, uint64_t now_us)
{
	uint8_t pdu[ONRP_MAC_SDU_MAX];
	uint16_t sn = q->pdu_live ? q->dlc_sn : n->dlc_sn;
	size_t cap = ONRP_MIN(sizeof(pdu), onrp_mac_data_max_to(n->up, 0U));
	int len = build(n, q, sn, now_us, pdu, cap);
	int h;

	if (len < 0) {
		return len;
	}
	h = onrp_mac_data_send(n->up, 0U, pdu, (size_t)len);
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

void net_fwd_pump(struct onrp_net *n, uint64_t now_us)
{
	struct onrp_net_fwd *next = NULL;
	uint64_t life = (uint64_t)n->cfg.tx_discard_ms * 1000U;

	if (n->up == NULL) {
		return;
	}
	for (unsigned int i = 0; i < ONRP_NET_FWD_BUFS; i++) {
		struct onrp_net_fwd *q = &n->fwd[i];

		if (q->used && q->mac_handle == 0 && now_us - q->in_us >= life) {
			q->used = false; /* waited its lifetime (H1: no parent) */
			n->stats.fwd_lost++;
		}
		if (!q->used) {
			continue;
		}
		if (q->mac_handle != 0) {
			return; /* the link has one in the MAC */
		}
		if (next == NULL || q->in_us < next->in_us) {
			next = q;
		}
	}
	while (next != NULL) {
		int err = push(n, next, now_us);

		if (err == 0 || err == -ENOBUFS || err == -EAGAIN) {
			/* In the MAC; no room there yet: the next indication; not
			 * associated: its (re)association (H1). */
			room(n);
			return;
		}
		/* Refused for good (not associated, too long): lost. */
		next->used = false;
		n->stats.fwd_lost++;
		next = NULL;
		for (unsigned int i = 0; i < ONRP_NET_FWD_BUFS; i++) {
			struct onrp_net_fwd *q = &n->fwd[i];

			if (q->used && (next == NULL || q->in_us < next->in_us)) {
				next = q;
			}
		}
	}
}

int net_fwd_done(struct onrp_net *n, const struct onrp_mac_data_tx *t, uint64_t now_us)
{
	for (unsigned int i = 0; i < ONRP_NET_FWD_BUFS; i++) {
		struct onrp_net_fwd *q = &n->fwd[i];

		if (!q->used || q->mac_handle == 0 || q->mac_handle != t->handle) {
			continue;
		}
		q->mac_handle = 0;
		if (t->delivered) {
			q->used = false;
			n->stats.fwd_out++;
		} else if (t->flushed || now_us - q->since_us >=
						 (uint64_t)n->cfg.tx_discard_ms * 1000U) {
			q->used = false; /* the link is gone, or its lifetime over */
			n->stats.fwd_lost++;
		}
		return 1; /* else 5.2.6: the same DLC SDU again (net_fwd_pump()) */
	}
	return 0;
}

void onrp_net_on_mac_assoc(struct onrp_net *n, struct onrp_mac *mac)
{
	if (n != NULL && mac != NULL && mac == n->up) {
		net_fwd_pump(n, mac->env->now(mac->env->ctx) * 1000U / ONRP_PHY_TICKS_PER_MS);
	}
}
