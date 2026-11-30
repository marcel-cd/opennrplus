// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * DLC service type 1 (TS 103 636-5 4.3.1.3, 5.2.2): segmentation (5.2.4)
 * and reassembly (5.2.5) with the RX_PDU_discard_timer (5.2.7.3).
 *
 *   SI 00  the SDU fits with the 2-octet header: complete
 *   SI 01  the first segment, 2-octet header (its offset is 0)
 *   SI 11  a middle segment, 4-octet header with the Segmentation offset
 *   SI 10  the last segment, 4-octet header
 * The IE Type of every segment says whether the SDU (not the segment)
 * starts with a routing header (Table 5.3.1-1; impl. reading for the
 * segments after the first). Reassembly per link and DLC sequence
 * number: each octet marked as it arrives, so duplicates and any order
 * are fine; complete once the last segment gave the length and every
 * octet up to it is there. The timer runs from an SDU's first segment
 * (not restarted, 5.2.7.3) and is checked when a segment arrives.
 */

#include <errno.h>
#include <string.h>

#include "net_priv.h"

int onrp_net_segment(const uint8_t *sdu, size_t len, size_t off, uint16_t dlc_sn, bool routed,
		     size_t mac_max, uint8_t *out, size_t cap, size_t *taken)
{
	size_t rest, h, n;
	uint8_t si;

	if (sdu == NULL || out == NULL || off >= len || len > ONRP_NET_SDU_MAX) {
		return -EINVAL;
	}
	rest = len - off;
	if (off == 0) {
		h = ONRP_DLC_HDR1_LEN;
		si = rest + h <= mac_max ? ONRP_DLC_SI_COMPLETE : ONRP_DLC_SI_FIRST;
	} else {
		h = ONRP_DLC_HDR1_SEG_LEN;
		si = rest + h <= mac_max ? ONRP_DLC_SI_LAST : ONRP_DLC_SI_MIDDLE;
	}
	if (mac_max <= h) {
		return -EMSGSIZE;
	}
	n = (si == ONRP_DLC_SI_COMPLETE || si == ONRP_DLC_SI_LAST) ? rest : mac_max - h;
	if (cap < h + n) {
		return -ENOBUFS;
	}
	(void)onrp_dlc_hdr1_encode(routed, si, dlc_sn, (uint16_t)off, out, cap);
	memcpy(&out[h], &sdu[off], n);
	*taken = n;
	return (int)(h + n);
}

static void expire(struct onrp_net *n, uint32_t now_ms)
{
	for (unsigned int i = 0; i < ONRP_NET_RX_BUFS; i++) {
		struct onrp_net_rxq *e = &n->rx[i];

		if (e->used && now_ms - e->since_ms >= n->cfg.rx_discard_ms) {
			e->used = false;
			n->stats.discarded++;
		}
	}
}

static struct onrp_net_rxq *entry(struct onrp_net *n, uint32_t peer, uint16_t sn)
{
	struct onrp_net_rxq *free_e = NULL;

	for (unsigned int i = 0; i < ONRP_NET_RX_BUFS; i++) {
		struct onrp_net_rxq *e = &n->rx[i];

		if (e->used && e->peer == peer && e->sn == sn) {
			return e;
		}
		if (!e->used && free_e == NULL) {
			free_e = e;
		}
	}
	return free_e;
}

static bool seen(const struct onrp_net_rxq *e, size_t i)
{
	return (e->seen[i / 8U] >> (i % 8U)) & 1U;
}

int net_reasm(struct onrp_net *n, uint32_t peer, const struct onrp_dlc_pdu *p, uint32_t now_ms,
	      const uint8_t **sdu, size_t *len, uint8_t *segs)
{
	size_t off = p->offset;
	struct onrp_net_rxq *e;

	expire(n, now_ms);
	if (p->sdu_len == 0 || off + p->sdu_len > ONRP_NET_SDU_MAX) {
		n->stats.too_long++;
		return -EMSGSIZE;
	}
	e = entry(n, peer, p->sn);
	if (e == NULL) {
		n->stats.discarded++; /* every buffer in use: this SDU is lost */
		return -ENOBUFS;
	}
	/* A first segment where the old first one sits: the number came
	 * round again, a new SDU. */
	if (!e->used || (p->si == ONRP_DLC_SI_FIRST && seen(e, 0))) {
		*e = (struct onrp_net_rxq){
			.used = true, .peer = peer, .sn = p->sn, .routed = p->routed,
			.since_ms = now_ms,
		};
	}
	for (size_t i = 0; i < p->sdu_len; i++) {
		size_t k = off + i;

		if (!seen(e, k)) {
			e->seen[k / 8U] |= (uint8_t)(1U << (k % 8U));
			e->sdu[k] = p->sdu[i];
			e->got++;
		}
	}
	e->segs++;
	if (p->si == ONRP_DLC_SI_LAST) {
		e->total = (uint16_t)(off + p->sdu_len);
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
