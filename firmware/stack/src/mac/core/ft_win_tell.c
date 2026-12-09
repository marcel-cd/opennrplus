// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core, FT: each child told of the broadcast window by unicast (plan
 * 7.1b, rules R1, R2; TS 103 636-4 6.4.3.3).
 *
 *  - The window: a Resource Allocation IE, Allocation Type DL (01), Add 1
 *    (in addition to its slot), Repeat 001 with Repetition 1 (every
 *    frame), the SFN of its first frame, start subslot and length of the
 *    DL part, Validity 0xFF (until changed).
 *  - The end: an IE with Add 0 that restates the child's own link exactly
 *    — its slot (Allocation Type 11, its next occurrence by SFN) as the
 *    Association Response gave it, or Release all (00) for a child
 *    without one (random access only) — so all that stays is its slot.
 *  - Delivery: a DL TB of its own (a queue entry without an SDU, ctl) in
 *    the child's DL like any other, with HARQ (5.5): sealed for the frame
 *    it goes in (its SFN counts from there), so sealed again before each
 *    occurrence until it went; never retransmitted — a NACK or no
 *    feedback ends that TB and the next one is sealed anew (impl.). The
 *    child is told once one is acknowledged; a TB for an older window
 *    (gen) counts for nothing. Up to MAC_WIN_DLQ_SPARE entries stay free
 *    for data.
 *  - The update's transfer slot (7.1c, ft_xfer.c) is told the same way:
 *    its end first, then its start, then the window's. Add 0 replaces
 *    every allocation (6.4.3.3): an end ends both, and the one still on
 *    is told again.
 */

#include <onrp/mac/core.h>
#include <onrp/util.h>

#include "data_priv.h"

bool mac_ft_win_pending(const struct onrp_mac_child *c)
{
	return c->win == ONRP_MAC_WIN_ADD || c->win == ONRP_MAC_WIN_END ||
	       (c->xfer == ONRP_MAC_XFER_ADD && c->xa.valid) || c->xfer == ONRP_MAC_XFER_END;
}

#define pending mac_ft_win_pending

/* An entry for c's window IE is queued already. */
static bool queued(const struct onrp_mac *mac, const struct onrp_mac_child *c)
{
	for (unsigned int i = 0; i < ONRP_MAC_DL_QUEUE; i++) {
		const struct onrp_mac_sdu_q *e = &mac->ft.dlq[i];

		if (e->used && e->ctl && e->peer == c->long_id) {
			return true;
		}
	}
	return false;
}

void mac_ft_win_tick(struct onrp_mac *mac)
{
	struct onrp_mac_ft_state *ft = &mac->ft;
	unsigned int free = 0;

	mac_ft_xfer_tick(mac); /* transfer slots waiting for a block (7.1c) */
	for (unsigned int i = 0; i < ONRP_MAC_DL_QUEUE; i++) {
		free += !ft->dlq[i].used;
	}
	for (unsigned int i = 0; i < ONRP_MAC_CHILD_MAX && free > MAC_WIN_DLQ_SPARE; i++) {
		struct onrp_mac_child *c = &ft->child[i];

		if (!c->used || !pending(c) || c->release_pending || queued(mac, c)) {
			continue;
		}
		for (unsigned int k = 0; k < ONRP_MAC_DL_QUEUE; k++) {
			struct onrp_mac_sdu_q *e = &ft->dlq[k];

			if (e->used) {
				continue;
			}
			/* A handle as onrp_mac_data_send() gives them: the queue's
			 * order, one per child (ft_dl.c). */
			mac->data_seq = mac->data_seq >= 0x7FFFFFFFU ? 1U : mac->data_seq + 1U;
			*e = (struct onrp_mac_sdu_q){
				.used = true,
				.ctl = true,
				.handle = mac->data_seq,
				.peer = c->long_id,
			};
			free--;
			break;
		}
		if (c->d.dl_state == MAC_DL_NONE) {
			mac_ft_dl_next(mac, c);
		}
	}
}

bool mac_ft_win_ie(const struct onrp_mac *mac, const struct onrp_mac_child *c, uint32_t ref,
		   struct onrp_mac_ie_val *v, uint8_t *kind, bool *xk)
{
	const struct onrp_mac_ft_win *w = &mac->ft.win;

	*xk = c->xfer == ONRP_MAC_XFER_END;
	if (c->win != ONRP_MAC_WIN_END && c->xfer == ONRP_MAC_XFER_ADD && c->xa.valid &&
	    !*xk) {
		mac_ft_xfer_ie(mac, c, ref, v); /* 7.1c */
		*kind = ONRP_MAC_WIN_ADD;
		*xk = true;
		return true;
	}
	if (c->win == ONRP_MAC_WIN_ADD && w->open && !*xk) {
		/* -4 6.4.3.3: from the frame with that SFN after the one the TB
		 * goes in, every frame; lengths in subslots, as sent. */
		*v = (struct onrp_mac_ie_val){.type = ONRP_MAC_IE_RES_ALLOC};
		v->res_alloc = (struct onrp_mac_res_alloc){
			.alloc_type = ONRP_MAC_ALLOC_DL,
			.add = true,
			.repeat = ONRP_MAC_REPEAT_FRAMES,
			.sfn = true,
			.res = {{.start_subslot = mac_ft_win_dl(mac), .length = w->part}},
			.repetition = 1,
			.validity = 0xFF,
			.sfn_value = (uint8_t)ONRP_MAX(ref + 1U, w->first),
		};
		*kind = ONRP_MAC_WIN_ADD;
		return true;
	}
	if (c->win != ONRP_MAC_WIN_END && c->xfer != ONRP_MAC_XFER_END) {
		return false;
	}
	*kind = ONRP_MAC_WIN_END;
	if (!c->alloc.valid) {
		*v = (struct onrp_mac_ie_val){.type = ONRP_MAC_IE_RES_ALLOC}; /* release all (00) */
		return true;
	}

	/* Its slot as the Association Response named it (alloc.c), from its
	 * next occurrence after the frame this goes in. */
	struct onrp_mac_alloc a = c->alloc;

	a.first = mac_alloc_next(&c->alloc, ref + 1U);
	mac_alloc_ie(&a, &mac->ft.fm, v);
	return true;
}

void mac_ft_win_done(struct onrp_mac *mac, struct onrp_mac_child *c,
		     const struct onrp_mac_sdu_q *e, bool acked)
{
	if (!acked) {
		return; /* the next try is queued by the tick */
	}
	if (e->win == ONRP_MAC_WIN_ADD && e->xk) {
		if (c->xfer == ONRP_MAC_XFER_ADD && e->win_gen == c->xgen) {
			c->xfer = ONRP_MAC_XFER_TOLD; /* 7.1c */
			mac_log(mac, ONRP_MAC_LOG_DBG, "transfer slot: 0x%08x told",
				(unsigned int)c->long_id);
			mac_ft_xtx_prepare(mac, c); /* its first TB for the next uplink */
		}
		return;
	}
	if (e->win == ONRP_MAC_WIN_END) {
		/* -4 6.4.3.3: Add 0 replaced every additional allocation; the
		 * one still on is told again. */
		c->win = c->win == ONRP_MAC_WIN_END    ? ONRP_MAC_WIN_NONE
			 : c->win == ONRP_MAC_WIN_TOLD ? ONRP_MAC_WIN_ADD
						       : c->win;
		if (c->xfer == ONRP_MAC_XFER_END) {
			c->xfer = ONRP_MAC_XFER_NONE;
			c->xa.valid = false;
		} else if (c->xfer == ONRP_MAC_XFER_TOLD) {
			c->xfer = ONRP_MAC_XFER_ADD;
		}
		mac_log(mac, ONRP_MAC_LOG_DBG, "0x%08x told the end", (unsigned int)c->long_id);
		return;
	}
	if (e->win == ONRP_MAC_WIN_ADD && c->win == ONRP_MAC_WIN_ADD &&
	    e->win_gen == mac->ft.win.gen) {
		c->win = ONRP_MAC_WIN_TOLD;
		mac_log(mac, ONRP_MAC_LOG_DBG, "broadcast window: 0x%08x told",
			(unsigned int)c->long_id);
		if (mac->running && mac->state == ONRP_MAC_STATE_BEACON) {
			mac_ft_arm(mac); /* what waited for a child that knows it */
		}
	}
}
