// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core, FT: the update's airtime — a child's transfer slot (rule O1,
 * plan 7.1c; <onrp/mac/xfer.h>, doc/stack/mac.org "The update's
 * airtime"). Part of the stack, no configuration (not C2).
 *
 *  - The slot: the UL and DL parts of one block of the child's grid (its
 *    link's part length) in every frame, Repetition 1. The block: none
 *    whose span (UL part to the guard after the DL part) meets the beacon
 *    area or the door with its guard (others send there: beacons heard,
 *    random access), the broadcast window, a router's every-frame
 *    reservations (its PT's parent window and transfer slot), another
 *    transfer slot, or a busy subslot (5.1.3). Of those the one fewest
 *    children's slots use, then the one with the fewest frames the FT
 *    takes for its own work — the response block in door frames, a
 *    router's PT slot and its parent's Cluster Beacon: there the FT does
 *    not listen and the child's uplink goes unheard (impl.: nobody else
 *    is given those subslots then); a tie drawn from the Long RD ID (N1).
 *  - Children whose slot is in that block are moved off it first (as
 *    for T3 c, ft_move.c; new slots keep off every transfer slot,
 *    ft_alloc.c); the child is told once none is left there — a frame
 *    two children could send in never exists.
 *  - Told and ended as the broadcast window (ft_win_tell.c): a Resource
 *    Allocation IE, Allocation Type DL + UL (11), Add 1, Repeat 001 with
 *    Repetition 1, the SFN of its first frame; the end restates the
 *    child's slot with Add 0, which ends the window too (told again).
 *  - Its occurrences: ft_occ.c (mac_ft_xfer_due()); open, close and the
 *    status: ft_xfer_api.c.
 */

#include <errno.h>
#include <string.h>

#include <onrp/mac/core.h>
#include <onrp/util.h>

#include "data_priv.h"

#define SS ONRP_PHY_SUBSLOTS_PER_FRAME

bool mac_ft_xfer_on(const struct onrp_mac_child *c)
{
	return c->used && c->xa.valid &&
	       (c->xfer == ONRP_MAC_XFER_ADD || c->xfer == ONRP_MAC_XFER_TOLD ||
		c->xfer == ONRP_MAC_XFER_END);
}

/* Its block is chosen (waiting for others to move off it, or served). */
static bool placed(const struct onrp_mac_child *c)
{
	return c->used && c->xa.valid && c->xfer != ONRP_MAC_XFER_NONE;
}

uint64_t mac_ft_xfer_spans(const struct onrp_mac *mac)
{
	uint64_t m = 0;

	for (unsigned int i = 0; i < ONRP_MAC_CHILD_MAX; i++) {
		const struct onrp_mac_child *c = &mac->ft.child[i];

		m |= placed(c) ? mac_alloc_span(&mac->ft.fm, &c->xa) : 0U;
	}
	return m;
}

uint64_t mac_ft_xfer_mask(const struct onrp_mac *mac, uint32_t f)
{
	uint64_t m = 0;

	for (unsigned int i = 0; i < ONRP_MAC_CHILD_MAX; i++) {
		const struct onrp_mac_child *c = &mac->ft.child[i];

		if (mac_ft_xfer_on(c) && f >= c->xa.first) {
			m |= mac_alloc_span(&mac->ft.fm, &c->xa);
		}
	}
	return m;
}

bool mac_ft_xfer_clash(const struct onrp_mac *mac, const struct onrp_mac_alloc *a,
		       const struct onrp_mac_child *self)
{
	uint64_t s = a->valid ? mac_alloc_span(&mac->ft.fm, a) : 0U;

	for (unsigned int i = 0; i < ONRP_MAC_CHILD_MAX && s != 0U; i++) {
		const struct onrp_mac_child *c = &mac->ft.child[i];

		if (c != self && placed(c) && (mac_alloc_span(&mac->ft.fm, &c->xa) & s) != 0U) {
			return true; /* Repetition 1: it meets every frame */
		}
	}
	return false;
}

bool mac_ft_xfer_any(const struct onrp_mac *mac)
{
	for (unsigned int i = 0; i < ONRP_MAC_CHILD_MAX; i++) {
		if (placed(&mac->ft.child[i])) {
			return true;
		}
	}
	return false;
}

/* Children's slots (and old slots of those moving) in span. */
static unsigned int load(const struct onrp_mac *mac, const struct onrp_mac_child *self,
			 uint64_t span, bool moving_only)
{
	const struct onrp_mac_fmap_info *fm = &mac->ft.fm;
	unsigned int n = 0;

	for (unsigned int i = 0; i < ONRP_MAC_CHILD_MAX; i++) {
		const struct onrp_mac_child *c = &mac->ft.child[i];

		if (!c->used || c == self) {
			continue;
		}
		n += !moving_only && c->alloc.valid && (mac_alloc_span(fm, &c->alloc) & span) != 0U;
		n += c->moving && (mac_alloc_span(fm, &c->old) & span) != 0U;
	}
	return n;
}

/* Frames in 1000 the FT keeps for itself in span (it skips the slot there). */
static unsigned int own_frames(const struct onrp_mac *mac, const struct onrp_mac_alloc *a)
{
	const struct onrp_mac_fmap_info *fm = &mac->ft.fm;
	uint32_t e = mac->cfg.rach.every_frames;
	unsigned int n = 0;

	if (e != 0U && (mac_alloc_span(fm, a) & mac_fmap_door_mask(fm)) != 0U) {
		n += 1000U / e; /* the response block in door frames */
	}
	for (unsigned int i = 0; i < 2U; i++) { /* a router's PT slot, its parent's beacon */
		const struct onrp_mac_ft_resv *r = &mac->ft.resv[i];
		struct onrp_mac_alloc one = *a;

		one.repeat = 1;
		n += r->valid && r->repeat != 0U && mac_ft_resv_clash(mac, &one) ? 3000U / r->repeat : 0U;
	}
	return n;
}

/* The block for c's slot, or -ENOSPC. */
static int pick(const struct onrp_mac *mac, const struct onrp_mac_child *c)
{
	const struct onrp_mac_fmap_info *fm = &mac->ft.fm;
	uint8_t n = mac_fmap_blocks(fm, c->alloc.part);
	/* Where others send: beacons, the door with its guard (not the
	 * response block: the FT's own answers). */
	uint64_t door = mac_fmap_door_mask(fm) & ~mac_fmap_span(fm, fm->resp_block);
	uint64_t fixed = ((1ULL << fm->beacon_len) - 1U) | door | mac_ft_resv_win_mask(mac) |
			 mac_ft_win_mask(mac, UINT32_MAX);
	uint32_t rot = n != 0U ? mac_alloc_hash(c->long_id) % n : 0U;
	unsigned int best = UINT32_MAX;
	int b = -ENOSPC;

	for (uint8_t i = 0; i < n; i++) {
		const struct onrp_mac_alloc a = {.valid = true, .block = (uint8_t)((rot + i) % n),
						 .part = c->alloc.part, .repeat = 1};
		uint64_t span = mac_alloc_span(fm, &a);
		unsigned int score;

		if ((span & fixed) != 0U || mac_ft_xfer_clash(mac, &a, c) ||
		    !mac_ft_lms_free(mac, mac_alloc_mask(fm, &a))) {
			continue;
		}
		/* Slots to move first, then frames it cannot use. */
		score = load(mac, c, span, false) * 10000U + own_frames(mac, &a);
		if (score < best) {
			best = score;
			b = a.block;
		}
	}
	return b;
}

/* c waits: its block chosen, the children in it moved off; told once
 * none is left there. */
void mac_ft_xfer_place(struct onrp_mac *mac, struct onrp_mac_child *c)
{
	const struct onrp_mac_fmap_info *fm = &mac->ft.fm;
	uint64_t span;

	if (!c->xa.valid) {
		int b = pick(mac, c);

		if (b < 0) {
			return; /* none free now: again at the next frame's work */
		}
		c->xa = (struct onrp_mac_alloc){.valid = true, .block = (uint8_t)b,
						.part = c->alloc.part, .repeat = 1};
		c->xgen = (uint8_t)(c->xgen + 1U);
		mac_log(mac, ONRP_MAC_LOG_INF,
			"transfer slot for 0x%08x: block %u (UL %u, DL %u, %u subslots) every frame, "
			"%u slots to move off it",
			(unsigned int)c->long_id, c->xa.block, mac_alloc_ul(fm, &c->xa),
			mac_alloc_dl(fm, &c->xa), c->xa.part,
			load(mac, c, mac_alloc_span(fm, &c->xa), false));
	}
	span = mac_alloc_span(fm, &c->xa);
	for (unsigned int i = 0; i < ONRP_MAC_CHILD_MAX; i++) {
		struct onrp_mac_child *d = &mac->ft.child[i];

		if (d->used && d != c && !d->moving && d->alloc.valid &&
		    (mac_alloc_span(fm, &d->alloc) & span) != 0U) {
			(void)mac_ft_move(mac, d, "the update's transfer slot (7.1c)");
		}
	}
	if (load(mac, c, span, false) != 0U) {
		return; /* told once they took their new slots */
	}
	c->xfer = ONRP_MAC_XFER_ADD;
	c->xa.first = mac_ft_frame_of(mac, mac_now(mac)) + 2U;
	c->d.x_occ = c->xa.first;
	mac_ft_lms_recheck(mac);
}

void mac_ft_xfer_tick(struct onrp_mac *mac)
{
	for (unsigned int i = 0; i < ONRP_MAC_CHILD_MAX; i++) {
		struct onrp_mac_child *c = &mac->ft.child[i];

		if (c->used && c->xfer == ONRP_MAC_XFER_WAIT && c->alloc.valid) {
			mac_ft_xfer_place(mac, c);
		}
	}
}

void mac_ft_xfer_child(struct onrp_mac *mac, struct onrp_mac_child *c)
{
	(void)mac;
	/* A new association has no additional allocation (6.4.3.3): its
	 * slot again from the start, if it still has one. */
	if (c->xfer == ONRP_MAC_XFER_END) {
		c->xfer = ONRP_MAC_XFER_NONE;
	} else if (c->xfer != ONRP_MAC_XFER_NONE) {
		c->xfer = ONRP_MAC_XFER_WAIT;
	}
	c->xa.valid = false;
}

void mac_ft_xfer_ie(const struct onrp_mac *mac, const struct onrp_mac_child *c, uint32_t ref,
		    struct onrp_mac_ie_val *v)
{
	const struct onrp_mac_fmap_info *fm = &mac->ft.fm;

	/* -4 6.4.3.3: Table 6.4.3.3-1 11 (the first resource DL), Add 1,
	 * Repeat 001 every frame from the frame with that SFN after the one
	 * the TB goes in; lengths in subslots; Validity 0xFF. */
	*v = (struct onrp_mac_ie_val){.type = ONRP_MAC_IE_RES_ALLOC};
	v->res_alloc = (struct onrp_mac_res_alloc){
		.alloc_type = ONRP_MAC_ALLOC_DL_UL,
		.add = true,
		.repeat = ONRP_MAC_REPEAT_FRAMES,
		.sfn = true,
		.res = {{.start_subslot = mac_alloc_dl(fm, &c->xa), .length = c->xa.part},
			{.start_subslot = mac_alloc_ul(fm, &c->xa), .length = c->xa.part}},
		.repetition = 1,
		.validity = 0xFF,
		.sfn_value = (uint8_t)ONRP_MAX(ref + 1U, c->xa.first),
	};
}
