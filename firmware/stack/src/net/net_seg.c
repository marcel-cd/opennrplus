// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * CVG service type 2 (TS 103 636-5 6.2.2.4): transmission and
 * segmentation (6.2.7) into complete DLC SDUs of service type 2
 * (5.2.3.1), and reception and reassembly (6.2.8).
 *
 *   SI 00  the SDU fits the PDU: complete
 *   SI 01  the first segment (its offset is 0, not sent)
 *   SI 11  a middle segment, with the Segmentation offset
 *   SI 10  the last segment, with the Segmentation offset
 * Every segment of an SDU carries its CVG sequence number and is a DLC
 * SDU of its own, with its own routing header: a router forwards it as
 * it is. Reassembly per flow (routing source, endpoint) and sequence
 * number: each octet marked as it arrives, so duplicates and any order
 * are fine; complete once the last segment gave the length and every
 * octet up to it is there. An incomplete SDU is dropped
 * cvg.rx_discard_ms after its first segment (impl.), checked when a
 * segment arrives.
 */

#include <errno.h>
#include <string.h>

#include <onrp/util.h>

#include "net_priv.h"

int onrp_net_pdu_build(const struct onrp_net *n, uint32_t dst, uint16_t ep, uint16_t cvg_sn,
		       uint16_t dlc_sn, uint32_t delay_us, const uint8_t *sdu, size_t len,
		       size_t off, size_t mac_max, uint8_t *out, size_t cap, size_t *taken)
{
	struct onrp_dlc_route r;
	size_t rest, fit, k, h;
	uint8_t si;
	int err, b, c;

	if (n == NULL || out == NULL || taken == NULL || (sdu == NULL && len != 0) ||
	    off > len || (off == len && len != 0) || len > ONRP_NET_SDU_MAX) {
		return -EINVAL;
	}
	if (!net_ep_tx(n, ep)) {
		return -ENOENT;
	}
	err = net_route_for(n, dst, ep, &r);
	if (err) {
		return err;
	}
	r.delay_us = delay_us;
	r.seq = (uint8_t)dlc_sn; /* routing type 101: the DLC's sequence number (5.3.4) */
	h = ONRP_DLC_HDR1_LEN + (size_t)onrp_dlc_route_len(&r);
	if (mac_max > cap) {
		mac_max = cap; /* the buffer is the limit then */
	}
	if (mac_max <= h) {
		return -EMSGSIZE;
	}
	rest = len - off;
	fit = onrp_cvg_data_ep_room(mac_max - h, off != 0);
	if (off == 0) {
		si = rest <= fit ? ONRP_CVG_SI_COMPLETE : ONRP_CVG_SI_FIRST;
	} else {
		si = rest <= fit ? ONRP_CVG_SI_LAST : ONRP_CVG_SI_MIDDLE;
	}
	k = rest <= fit ? rest : fit;
	if (k == 0 && rest != 0) {
		return -EMSGSIZE;
	}
	/* 5.2.3.1: service type 2, SI 00, the DLC SDU complete; 5.3.1: the
	 * routing header at its beginning, the CVG PDU after it (5.3.4). */
	(void)onrp_dlc_hdr1_encode(true, ONRP_DLC_SI_COMPLETE, dlc_sn, 0, out, cap);
	b = onrp_dlc_route_encode(&r, &out[ONRP_DLC_HDR1_LEN], cap - ONRP_DLC_HDR1_LEN);
	if (b < 0) {
		return b;
	}
	c = onrp_cvg_data_ep_encode(ep, si, cvg_sn & ONRP_CVG_SN_MASK,
				    off != 0 ? (uint16_t)off : 0U, sdu != NULL ? &sdu[off] : NULL,
				    k, &out[h], cap - h);
	if (c < 0) {
		return c;
	}
	*taken = k;
	return (int)h + c;
}

int net_pdu_build_raw(const struct onrp_net *n, uint32_t dst, uint16_t ep, uint16_t dlc_sn,
		      uint32_t delay_us, const uint8_t *cvg, size_t len, size_t mac_max,
		      uint8_t *out, size_t cap)
{
	struct onrp_dlc_route r;
	size_t h;
	int err = net_route_for(n, dst, ep, &r);
	int b;

	if (err) {
		return err;
	}
	r.delay_us = delay_us;
	r.seq = (uint8_t)dlc_sn;
	h = ONRP_DLC_HDR1_LEN + (size_t)onrp_dlc_route_len(&r);
	if (h + len > ONRP_MIN(mac_max, cap)) {
		return -EMSGSIZE; /* signalling is not segmented */
	}
	(void)onrp_dlc_hdr1_encode(true, ONRP_DLC_SI_COMPLETE, dlc_sn, 0, out, cap);
	b = onrp_dlc_route_encode(&r, &out[ONRP_DLC_HDR1_LEN], cap - ONRP_DLC_HDR1_LEN);
	if (b < 0) {
		return b;
	}
	memcpy(&out[h], cvg, len);
	return (int)(h + len);
}

static void expire(struct onrp_net *n, uint32_t now_ms)
{
	for (unsigned int i = 0; i < ONRP_NET_RX_BUFS; i++) {
		struct onrp_net_rxq *e = &n->rx[i];

		if (e->used && now_ms - e->last_ms >= n->cfg.rx_discard_ms) {
			e->used = false;
			n->stats.discarded++;
		}
	}
}

/* The reassembly of that SDU, or NULL. */
static struct onrp_net_rxq *entry(struct onrp_net *n, uint32_t src, uint16_t ep, uint16_t sn)
{
	for (unsigned int i = 0; i < ONRP_NET_RX_BUFS; i++) {
		struct onrp_net_rxq *e = &n->rx[i];

		if (e->used && e->src == src && e->ep == ep && e->sn == sn) {
			return e;
		}
	}
	return NULL;
}

/* A free buffer that holds `need` octets, a short one before a long one
 * (plan 4.8: the entries are in that order). */
static struct onrp_net_rxq *buf_free(struct onrp_net *n, size_t need)
{
	for (unsigned int i = 0; i < ONRP_NET_RX_BUFS; i++) {
		if (!n->rx[i].used && n->rx[i].cap >= need) {
			return &n->rx[i];
		}
	}
	return NULL;
}

/* e as a new, empty reassembly; its buffer stays. */
static void fresh_entry(struct onrp_net_rxq *e, uint32_t src, uint16_t ep, uint16_t sn,
			uint32_t now_ms)
{
	e->used = true;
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
	struct onrp_net_rxq *l = buf_free(n, need);

	if (l == NULL) {
		return NULL;
	}
	fresh_entry(l, e->src, e->ep, e->sn, e->last_ms);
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

int net_reasm(struct onrp_net *n, uint32_t src, const struct onrp_cvg_sdu *c, uint32_t now_ms,
	      const uint8_t **sdu, size_t *len, uint8_t *segs)
{
	size_t off = c->offset;
	struct onrp_net_rxq *e;
	uint16_t fresh = 0;

	expire(n, now_ms);
	if (c->len == 0 || off + c->len > ONRP_NET_RX_MAX ||
	    (c->has_total && c->total > ONRP_NET_RX_MAX)) {
		n->stats.too_long++;
		return -EMSGSIZE;
	}
	e = entry(n, src, c->ep, c->sn);
	if (e == NULL) {
		e = buf_free(n, off + c->len);
		if (e != NULL) {
			fresh_entry(e, src, c->ep, c->sn, now_ms);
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
		if (e->got != e->total) {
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
