// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * CVG service type 2 (TS 103 636-5 6.2.2.4), reception and reassembly
 * (6.2.8) of the segments net_seg.c makes. Per flow (routing source,
 * endpoint) and sequence number: each octet marked as it arrives, so
 * duplicates and any order are fine; complete once the last segment gave
 * the length and every octet up to it is there. An incomplete SDU is
 * dropped cvg.rx_discard_ms after its last new segment (impl.), checked
 * when a segment arrives.
 *
 * The join's messages (rule J1) come from anybody, and few at a time: one
 * per pledge and JOIN_MAX in all, the oldest gives way; a short message
 * each (<onrp/join/cojp.h>: 256 octets), dropped JOIN_DISCARD_MS after its
 * last segment, and when a member's message finds no buffer.
 */

#include <errno.h>
#include <string.h>

#include <onrp/util.h>

#include "net_priv.h"

#define JOIN_MAX        2U
#define JOIN_DISCARD_MS 10000U /* its links' period is 1 s: a segment each */

static void expire(struct onrp_net *n, uint32_t now_ms)
{
	for (unsigned int i = 0; i < ONRP_NET_RX_BUFS; i++) {
		struct onrp_net_rxq *e = &n->rx[i];
		uint32_t life = e->join ? ONRP_MIN(JOIN_DISCARD_MS, n->cfg.rx_discard_ms)
					: n->cfg.rx_discard_ms;

		if (e->used && now_ms - e->last_ms >= life) {
			e->used = false;
			n->stats.discarded++;
		}
	}
}

/* The reassembly of that SDU, or NULL. */
static struct onrp_net_rxq *entry(struct onrp_net *n, uint32_t src, uint16_t ep, uint16_t sn,
				  bool join)
{
	for (unsigned int i = 0; i < ONRP_NET_RX_BUFS; i++) {
		struct onrp_net_rxq *e = &n->rx[i];

		if (e->used && e->join == join && e->src == src && e->ep == ep && e->sn == sn) {
			return e;
		}
	}
	return NULL;
}

/* A free buffer that holds `need` octets, a short one before a long one
 * (the entries are in that order); for a member's message, none free, one
 * that a join's message holds. */
static struct onrp_net_rxq *buf_free(struct onrp_net *n, size_t need, bool join)
{
	struct onrp_net_rxq *held = NULL;

	for (unsigned int i = 0; i < ONRP_NET_RX_BUFS; i++) {
		struct onrp_net_rxq *e = &n->rx[i];

		if (e->cap < need) {
			continue;
		}
		if (!e->used) {
			return e;
		}
		held = e->join && held == NULL ? e : held;
	}
	if (join || held == NULL) {
		return NULL;
	}
	held->used = false;
	n->stats.discarded++;
	return held;
}

/* Room for one more of the join's messages: src's own unfinished one
 * goes, and at JOIN_MAX the oldest. */
static void join_room(struct onrp_net *n, uint32_t src, uint32_t now_ms)
{
	struct onrp_net_rxq *old = NULL;
	unsigned int k = 0;

	for (unsigned int i = 0; i < ONRP_NET_RX_BUFS; i++) {
		struct onrp_net_rxq *e = &n->rx[i];

		if (!e->used || !e->join) {
			continue;
		}
		if (e->src == src) {
			e->used = false;
			n->stats.discarded++;
			continue;
		}
		k++;
		old = old == NULL || now_ms - e->last_ms > now_ms - old->last_ms ? e : old;
	}
	if (k >= JOIN_MAX) {
		old->used = false;
		n->stats.discarded++;
	}
}

/* e as a new, empty reassembly; its buffer stays. */
static void fresh_entry(struct onrp_net_rxq *e, uint32_t src, uint16_t ep, uint16_t sn,
			uint32_t now_ms, bool join)
{
	e->used = true;
	e->join = join;
	e->src = src;
	e->ep = ep;
	e->sn = sn;
	e->total = 0;
	e->got = 0;
	e->segs = 0;
	e->last_ms = now_ms;
	memset(e->seen, 0, ((size_t)e->cap + 7U) / 8U);
}

/* The SDU grew past its short buffer (its length is not known before its
 * last segment, 6.3.4: SLI 0): into a long one, if one is free. */
static struct onrp_net_rxq *grow(struct onrp_net *n, struct onrp_net_rxq *e, size_t need)
{
	struct onrp_net_rxq *l = buf_free(n, need, false);

	if (l == NULL) {
		return NULL;
	}
	fresh_entry(l, e->src, e->ep, e->sn, e->last_ms, false);
	l->total = e->total;
	l->got = e->got;
	l->segs = e->segs;
	memcpy(l->sdu, e->sdu, e->cap);
	memcpy(l->seen, e->seen, ((size_t)e->cap + 7U) / 8U);
	e->used = false;
	return l;
}

static bool seen(const struct onrp_net_rxq *e, size_t i)
{
	return (e->seen[i / 8U] >> (i % 8U)) & 1U;
}

/* Every octet up to the end the last segment gave is there: octets a
 * segment put past that end do not stand in for ones that never came. */
static bool whole(const struct onrp_net_rxq *e)
{
	for (size_t i = 0; i < e->total; i++) {
		if (!seen(e, i)) {
			return false;
		}
	}
	return true;
}

int net_reasm(struct onrp_net *n, uint32_t src, const struct onrp_cvg_sdu *c, uint32_t now_ms,
	      bool join, const uint8_t **sdu, size_t *len, uint8_t *segs)
{
	const size_t max = join ? ONRP_NET_SDU_SHORT : ONRP_NET_RX_MAX;
	size_t off = c->offset;
	struct onrp_net_rxq *e;
	uint16_t fresh = 0;

	expire(n, now_ms);
	if (c->len == 0 || off + c->len > max || (c->has_total && c->total > max)) {
		n->stats.too_long++;
		return -EMSGSIZE;
	}
	e = entry(n, src, c->ep, c->sn, join);
	if (e == NULL) {
		if (join) {
			join_room(n, src, now_ms);
		}
		/* A join's message at its full length at once: it never grows. */
		e = buf_free(n, join ? max : off + c->len, join);
		if (e != NULL) {
			fresh_entry(e, src, c->ep, c->sn, now_ms, join);
		}
	} else if (off + c->len > e->cap) {
		struct onrp_net_rxq *l = grow(n, e, off + c->len);

		if (l == NULL) {
			e->used = false; /* no long buffer free: this SDU is lost */
		}
		e = l;
	}
	if (e == NULL) {
		n->stats.discarded++; /* every buffer in use: this SDU is lost */
		return -ENOBUFS;
	}
	for (size_t i = 0; i < c->len; i++) {
		size_t k = off + i;

		if (!seen(e, k)) {
			e->seen[k / 8U] |= (uint8_t)(1U << (k % 8U));
			e->sdu[k] = c->data[i];
			fresh++;
		}
	}
	if (fresh == 0) {
		return -EALREADY; /* 6.2.5: this sequence number and offset again */
	}
	e->got += fresh;
	e->segs++;
	e->last_ms = now_ms; /* cvg.rx_discard_ms runs from its last new segment */
	if (c->si == ONRP_CVG_SI_LAST) {
		e->total = (uint16_t)(off + c->len);
	}
	if (e->total != 0 && e->got >= e->total) {
		e->used = false;
		if (e->got != e->total || !whole(e)) {
			n->stats.bad_hdr++; /* octets past the end: not one SDU */
			return -EBADMSG;
		}
		*sdu = e->sdu;
		*len = e->total;
		*segs = e->segs;
		return 0;
	}
	return -EINPROGRESS;
}
