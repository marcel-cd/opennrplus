// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core, data on the allocation: the time an SDU spends in the MAC,
 * for the Delay field of the data service's routing header (TS 103 636-5
 * 5.3.4, "buffering time": the MAC's part of it). Estimates from the
 * link's allocation (impl.; R1):
 *
 *  - An SDU queued now waits to the end of its part in the link's next
 *    occurrence — a PT's planned one (pt_data.c), or the one after an
 *    occurrence under way; an FT's next one the child listens in — and
 *    an occurrence more for each block that goes before it.
 *  - A block received by a HARQ retransmission: the time since its
 *    first transmission was heard here (its payload failed); one not
 *    heard before was first sent as many occurrences earlier as its RV
 *    says (5.5.1: 0, 2, 3, 1).
 *  - By random access: a PT's block goes in the FT's next door
 *    (pt_ra_plan.c), an FT's to a child that always listens in the first
 *    free block of its frame (ft_ra.c).
 * Not in them: an occurrence skipped (a beacon window, a slot that moves),
 * an answer of the FT that carries the downlink before the child's next
 * listen occurrence, the backoff and the repeats of random access.
 */

#include <onrp/mac/core.h>

#include "data_priv.h"

#define S ((uint64_t)ONRP_PHY_SUBSLOT_TICKS)

static uint32_t us(uint64_t ticks)
{
	uint64_t v = ticks * 1000U / ONRP_PHY_TICKS_PER_MS;

	return v > UINT32_MAX ? UINT32_MAX : (uint32_t)v;
}

static uint32_t pt_wait(const struct onrp_mac *mac, uint64_t now)
{
	const struct onrp_mac_pt_assoc *as = &mac->pt.as;
	const struct onrp_mac_pt_data *d = &mac->pt.d;
	/* Before it: the queue (a block in flight keeps its entry), a block
	 * without an SDU (the Resynchronizing HPC, a keep-alive). */
	uint32_t ahead = d->tb && d->tb_q == MAC_NO_IX ? 1U : 0U;
	uint32_t f;
	uint64_t t;

	if (as->state != ONRP_MAC_ASSOC_DONE) {
		return 0;
	}
	for (unsigned int i = 0; i < ONRP_MAC_UL_QUEUE; i++) {
		ahead += d->q[i].used ? 1U : 0U;
	}
	if (!as->alloc.valid || as->alloc.repeat == 0) {
		/* By random access: the FT's next door, one each. */
		t = mac_pt_ra_first(mac, now, ahead);
		t += t != 0 ? mac_pt_ra_len(mac) * S : 0U;
		return t > now ? us(t - now) : 0;
	}
	if (d->occ_ul || d->occ_rx) {
		/* An occurrence under way: what it carries is done with it. */
		f = mac_alloc_next(&as->alloc, d->occ_frame + 1U);
		ahead -= d->tb && ahead != 0 ? 1U : 0U;
	} else if (d->occ_wake != 0 && !d->occ_x) {
		f = d->occ_frame;
	} else {
		f = mac_alloc_next(&as->alloc, mac_pt_frame_of(mac, now) + 1U);
	}
	t = mac_pt_frame_start(mac, f + ahead * as->alloc.repeat) + (as->ul_start + as->len) * S;
	return t > now ? us(t - now) : 0;
}

static uint32_t ft_wait(const struct onrp_mac *mac, uint32_t peer, uint64_t now)
{
	const struct onrp_mac_child *c = mac_ft_child_find((struct onrp_mac *)mac, peer);
	uint32_t every, f, ahead = 0;
	uint64_t t;

	if (c != NULL && c->lk.always_listen) {
		/* At once (ft_ra.c): the first free block of our frame. */
		uint64_t from = mac_earliest(mac, now, ONRP_PHY_OP_TX);
		uint8_t blk;

		if (!mac_ft_utx_slot((struct onrp_mac *)mac, from, from + 2U * ONRP_PHY_FRAME_TICKS,
				     c->alloc.part, &f, &blk)) {
			return 0;
		}
		t = mac_ft_frame_time(mac, f) + (mac_fmap_ul(&mac->ft.fm, blk) + c->alloc.part) * S;
		return t > now ? us(t - now) : 0;
	}
	if (c == NULL || !c->alloc.valid || c->alloc.repeat == 0) {
		return 0; /* in the answer to its next uplink: not known */
	}
	/* The child listens in every listen_every-th occurrence from the first. */
	every = (uint32_t)c->alloc.repeat * (c->alloc.listen_every != 0 ? c->alloc.listen_every : 1U);
	f = mac_ft_frame_of(mac, now) + 1U;
	f = f <= c->alloc.first ? c->alloc.first
				: c->alloc.first + (f - c->alloc.first + every - 1U) / every * every;
	for (unsigned int i = 0; i < ONRP_MAC_DL_QUEUE; i++) {
		ahead += mac->ft.dlq[i].used && mac->ft.dlq[i].peer == peer ? 1U : 0U;
	}
	t = mac_ft_frame_time(mac, f + ahead * every) +
	    (mac_alloc_dl(&mac->ft.fm, &c->alloc) + c->alloc.part) * S;
	return t > now ? us(t - now) : 0;
}

uint32_t onrp_mac_data_wait_us(const struct onrp_mac *mac, uint32_t peer)
{
	if (mac == NULL || mac->env == NULL || !mac->running) {
		return 0;
	}
	return mac->role == ONRP_MAC_ROLE_PT ? pt_wait(mac, mac_now(mac))
					     : ft_wait(mac, peer, mac_now(mac));
}

void mac_harq_first(struct onrp_mac_harq_rx *h, const struct onrp_phy_rx_info *rx, bool ok)
{
	const struct onrp_phy_harq *q = &rx->plcf.harq;

	if (rx->plcf.format != ONRP_PHY_FMT_HARQ || q->process != MAC_UL_PROCESS) {
		return;
	}
	if (ok) {
		h->first = 0;
	} else if (h->first == 0 || h->first_ndi != q->ndi) {
		h->first = rx->stf_time; /* a new block (5.5.1: its NDI) */
		h->first_ndi = q->ndi;
	}
}

uint32_t mac_data_repeat_us(const struct onrp_mac *mac, uint32_t peer,
			    const struct onrp_phy_rx_info *rx)
{
	static const uint8_t nth[4] = {0, 3, 1, 2}; /* 5.5.1: sent in the order 0, 2, 3, 1 */
	const struct onrp_phy_harq *q = &rx->plcf.harq;
	const struct onrp_mac_harq_rx *h;
	const struct onrp_mac_alloc *a;
	uint32_t every;

	if (rx->plcf.format != ONRP_PHY_FMT_HARQ) {
		return 0;
	}
	if (mac->role == ONRP_MAC_ROLE_PT) {
		/* A downlink: its feedback goes up in our next occurrence, the
		 * block comes again in the one we listen in after that. */
		a = &mac->pt.as.alloc;
		h = &mac->pt.d.dl_rx;
		every = 2U * (a->listen_every != 0 ? a->listen_every : 1U);
	} else {
		const struct onrp_mac_child *c = mac_ft_child_find((struct onrp_mac *)mac, peer);

		if (c == NULL) {
			return 0;
		}
		a = &c->alloc; /* an uplink: again in its next occurrence */
		h = &c->d.ul_rx;
		every = 1;
	}
	/* Its first transmission heard here (the payload failed): from then.
	 * A slot that failed moves (5.4.3) and the block goes again in
	 * the new one, sooner than an occurrence on. */
	if (h->first != 0 && h->first_ndi == q->ndi && rx->stf_time > h->first) {
		return us(rx->stf_time - h->first);
	}
	/* Not heard before: by its RV, an occurrence each. */
	return a->valid ? us((uint64_t)nth[q->rv & 3U] * a->repeat * every * ONRP_PHY_FRAME_TICKS)
			: 0U;
}
