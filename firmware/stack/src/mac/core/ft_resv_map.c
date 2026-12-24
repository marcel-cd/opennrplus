// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core, the FT of a router: where the times its PT uses lie in the
 * cell's frames (rule T3; kept free there: ft_resv.c) — its slot, one an
 * Association Response offers, the parent's Cluster Beacon and broadcast
 * windows, its transfer slot. The parent's frame n + off starts delta
 * before the cell's frame n.
 */

#include <onrp/mac/core.h>
#include <onrp/util.h>

#include "data_priv.h"

#define SS ((int32_t)ONRP_PHY_SUBSLOTS_PER_FRAME)

static int32_t floor_div(int64_t a, int64_t b)
{
	return (int32_t)(a >= 0 ? a / b : -((-a + b - 1) / b));
}

/* Subslots [lo, hi) of the parent's frames first + j × repeat, in the
 * cell's: its frame n + off, delta later, is our frame n (rule N1: delta
 * within half a frame) — rounded out to whole subslots. */
static struct onrp_mac_ft_resv map(const struct onrp_mac *mac, int32_t lo, int32_t hi,
				   uint32_t first, uint32_t repeat)
{
	const int64_t s = ONRP_PHY_SUBSLOT_TICKS;
	int32_t l = floor_div((int64_t)lo * s - mac->ft->delta, s);
	int32_t h = -floor_div(-((int64_t)hi * s - mac->ft->delta), s);
	/* off may be "negative" (the PT counts from its lock). */
	int64_t ph = ((int64_t)first - (int64_t)(int32_t)mac->ft->off) % (int64_t)repeat;
	uint32_t f = (uint32_t)(ph < 0 ? ph + (int64_t)repeat : ph);

	if (l >= SS) { /* all in our next frame */
		l -= SS;
		h -= SS;
		f = (f + 1U) % repeat;
	} else if (h <= 0) { /* all in our frame before */
		l += SS;
		h += SS;
		f = (f + repeat - 1U) % repeat;
	}
	return (struct onrp_mac_ft_resv){
		.valid = true, .lo = (int8_t)l, .hi = (int8_t)h, .repeat = repeat, .first = f};
}

/* A slot from subslot ul to end (its DL part's), in the frames first + j ×
 * repeat of the parent. */
static struct onrp_mac_ft_resv slot(const struct onrp_mac *mac, uint8_t ul, uint32_t end,
				    uint32_t first, uint32_t repeat)
{
	return map(mac, (int32_t)ul - 1, (int32_t)(end + mac->ft->fm.guard + 1U), first, repeat);
}

/* The PT's slot in the cell's frames. */
struct onrp_mac_ft_resv mac_ft_resv_slot(const struct onrp_mac *mac)
{
	const struct onrp_mac_pt_assoc *as = &mac->ft->follow->pt->as;

	if (as->state != ONRP_MAC_ASSOC_DONE || !as->alloc.valid || as->alloc.repeat == 0) {
		return (struct onrp_mac_ft_resv){0};
	}
	return slot(mac, as->ul_start, (uint32_t)as->dl_start + as->len, as->alloc.first,
		    as->alloc.repeat);
}

struct onrp_mac_ft_resv mac_ft_resv_offer(const struct onrp_mac *mac,
					  const struct onrp_mac_res_alloc *r, uint32_t first)
{
	return slot(mac, r->res[1].start_subslot, r->res[0].start_subslot + mac_pt_alloc_len(r),
		    first, r->repetition);
}

/* The parent's Cluster Beacon window as its PT opens it (pt_cb.c: T2's
 * guard, the beacon's tail), the radio's gap and the margin on both
 * sides, and a subslot either side for the cell's phase (T3). One
 * subslot either side was too little once a router follows every beacon
 * (CB_M 0): the window's end and its door's start came 23 500
 * ticks apart, the radio needs 26 956 (simulator). */
struct onrp_mac_ft_resv mac_ft_resv_beacon(const struct onrp_mac *mac, uint32_t first, uint32_t cp)
{
	const int64_t s = ONRP_PHY_SUBSLOT_TICKS;
	int64_t edge = (int64_t)mac_t2_guard(mac->ft->follow) + mac_radio_gap(mac) + mac->env->margin;
	int32_t pre = 1 + (int32_t)((edge + s - 1) / s);
	int32_t post = 1 + (int32_t)((MAC_CB_TAIL_TICKS + edge + s - 1) / s);

	return map(mac, -pre, post, first, cp);
}

/* The parent's broadcast window as the PT listens there (pt_win_rx.c:
 * t2.guard_us either side, within a subslot), the radio's gap after it
 * (the guard), a subslot either side for the cell's phase (T3). */
struct onrp_mac_ft_resv mac_ft_resv_win(const struct onrp_mac *mac)
{
	const struct onrp_mac_pt_win *w = &mac->ft->follow->pt->win;

	if (!w->on) {
		return (struct onrp_mac_ft_resv){0};
	}
	return map(mac, (int32_t)w->start - 1, (int32_t)(w->start + w->len + mac->ft->fm.guard + 1U),
		   0U, 1U);
}

/* Its transfer slot from its parent as its PT uses it (pt_xfer.c: its UL
 * part to its DL part, t2.guard_us either side), the radio's gap after
 * it, a subslot either side for the cell's phase (T3). */
struct onrp_mac_ft_resv mac_ft_resv_xfer(const struct onrp_mac *mac)
{
	const struct onrp_mac_pt_xfer *x = &mac->ft->follow->pt->xfer;

	if (!x->on) {
		return (struct onrp_mac_ft_resv){0};
	}
	return map(mac, (int32_t)x->ul - 1, (int32_t)(x->dl + x->dlen + mac->ft->fm.guard + 1U), 0U,
		   1U);
}
