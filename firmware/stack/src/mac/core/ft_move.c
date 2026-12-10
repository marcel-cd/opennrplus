// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core, FT: a child's slot moves (plan 4.5c; TS 103 636-4 5.4.2 —
 * the FT sends the resources it selected in a Resource Allocation IE).
 *
 *  - Why: it meets a router's new times with its parent (rule T3 c,
 *    ft_follow.c), or it keeps failing while the child is heard well
 *    (5.4.3: "if the quality of the resources ... do not meet the target
 *    ... re-assign new resources"): two uplinks in a row that did not
 *    decode, or came again (our answer did not reach it), from a child
 *    more than 6 dB above the quality line — a slot another cell's on
 *    one channel meets every period (rule N1: periods that lock). A weak
 *    child is a link, not a slot, matter (its cost, rule A1).
 *  - Where: drawn at random among the free places (not from its ID: that
 *    led here), in none of its old slot's frames (one window per frame
 *    and child), out of its beacon frames if it routes.
 *  - The new slot in every answer (ft_resp.c), its SFN for the frame the
 *    answer goes in; the old one served too until the child is heard in
 *    the new one. If no answer gets through there, it loses the link and
 *    associates again: into the new slot, which its record holds.
 */

#include <errno.h>

#include <onrp/mac/core.h>
#include <onrp/util.h>

#include "data_priv.h"

#define BAD_MAX  2U /* uplinks in a row */
#define TRIES    8

int mac_ft_move(struct onrp_mac *mac, struct onrp_mac_child *c, const char *why)
{
	uint32_t after = mac_ft_frame_of(mac, mac_now(mac)) + 1U;
	const struct mac_frames avoid = {.phase = c->cb_phase, .period = c->cb_period, .n = c->cb_n};
	struct onrp_mac_alloc a;
	int k;

	if (c->moving || !c->alloc.valid) {
		return -EALREADY;
	}
	for (k = 0; k < TRIES; k++) {
		if (mac_ft_alloc_pick(mac, c->long_id, &c->lk, after, NULL, &avoid,
				      mac->env->random(mac->env->ctx) | 1U, &a) != 0) {
			return -ENOSPC;
		}
		if (!mac_alloc_meets(&a, c->alloc.first % c->alloc.repeat, c->alloc.repeat)) {
			break;
		}
	}
	if (k == TRIES) {
		return -ENOSPC;
	}
	c->old = c->alloc;
	c->d.old_occ = c->d.next_occ;
	c->alloc = a;
	c->d.next_occ = mac_alloc_next(&a, after);
	c->d.bad = 0;
	c->moving = true;
	/* A window of its slot already open is the old slot's from now: the
	 * uplink heard there ends no move (the child was not told; the FT
	 * would serve only the new slot and the child lose it, 3 answers
	 * missing), and its T2 counts against the old slot (ft_data.c). */
	if (c->d.ul_open) {
		c->d.ul_old = true;
	}
	mac->stats.moved++;
	mac_log(mac, ONRP_MAC_LOG_INF, "FT: moves 0x%08x to block %u every %u frames: %s",
		(unsigned int)c->long_id, a.block, a.repeat, why);
	mac_ft_lms_recheck(mac);
	mac_ft_arm(mac);
	return 0;
}

void mac_ft_moved(struct onrp_mac *mac, struct onrp_mac_child *c)
{
	c->moving = false;
	/* 4.7: the child counts its listening occurrences from the first one
	 * the last answer with its new slot named (pt_move.c) — the answer to
	 * its first uplink there, published before the FT heard it — and so
	 * does the FT (the same frames). Before, the FT counted from its pick:
	 * a child that listens every n-th was an occurrence off and never
	 * heard the FT again. */
	if (c->d.move_first != 0U && mac_alloc_in(&c->alloc, c->d.move_first)) {
		c->alloc.first = c->d.move_first;
	}
	c->d.move_first = 0U;
	mac_ft_win_moved(mac, c); /* its Resource Allocation replaced the window (7.1b) */
	if (c->xfer == ONRP_MAC_XFER_TOLD) {
		c->xfer = ONRP_MAC_XFER_ADD; /* ... and its transfer slot (7.1c): told again */
	} else if (c->xfer == ONRP_MAC_XFER_END) {
		c->xfer = ONRP_MAC_XFER_NONE;
		c->xa.valid = false;
	}
	mac_log(mac, ONRP_MAC_LOG_INF, "FT: 0x%08x took its new slot", (unsigned int)c->long_id);
}

void mac_ft_slot_quality(struct onrp_mac *mac, struct onrp_mac_child *c, bool bad, int16_t rssi_2)
{
	if (!bad || mac_rssi_weak(mac->par.min_quality_code, rssi_2)) {
		c->d.bad = 0;
		return;
	}
	if (++c->d.bad >= BAD_MAX) {
		c->d.bad = 0;
		(void)mac_ft_move(mac, c, "its slot keeps failing (5.4.3)");
	}
}

bool mac_ft_moving_meets(const struct onrp_mac *mac, uint64_t lo, uint64_t hi)
{
	const uint64_t S = ONRP_PHY_SUBSLOT_TICKS;

	for (uint32_t f = mac_ft_frame_of(mac, lo > S ? lo - S : 0);
	     mac_ft_frame_time(mac, f) < hi + S; f++) {
		uint64_t ft0 = mac_ft_frame_time(mac, f);

		for (unsigned int i = 0; i < ONRP_MAC_CHILD_MAX; i++) {
			const struct onrp_mac_child *c = &mac->ft.child[i];
			uint64_t span;

			if (!c->used || !c->moving || !mac_alloc_in(&c->old, f)) {
				continue;
			}
			span = mac_alloc_span(&mac->ft.fm, &c->old);
			/* Its block, a subslot wider each side, against [lo, hi). */
			if (ft0 + (uint64_t)(__builtin_ctzll(span) + 0U) * S < hi + S &&
			    ft0 + (uint64_t)(64U - (uint32_t)__builtin_clzll(span)) * S + S > lo) {
				return true;
			}
		}
	}
	return false;
}
