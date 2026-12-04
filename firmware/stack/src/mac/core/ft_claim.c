// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core, the FT of a router: time its PT claims (rule T3 a, plan
 * 4.5c). While the cell runs and its PT has no parent — or is getting
 * one — every operation of the PT goes only into time the cell does not
 * use. The FT grants it and keeps what it plans later off it: a claim
 * counts as a reservation (mac_ft_resv_hit(): an answer's block, a
 * last-minute scan, a re-scan, a new slot).
 *
 *  - What the cell uses in a frame, in subslots: its beacon area in a
 *    beacon frame; a last-minute scan's whole frame; the door and the
 *    answer block in a door frame; every child's block (and the old one
 *    of a child that moves); an answer planned already; the PT's
 *    reservations — each a subslot wider either side (windows open
 *    early); then the radio's gap and the margin on both sides.
 *  - At the subslot level, not whole frames: the cell's busy frames
 *    repeat with periods (the door 10, a router child 10, a child 100)
 *    that divide a beacon period (200), so whole frames would hide about
 *    a quarter of the parents for good — their beacons lock onto those
 *    frames (rule N1). Inside the free subslots of a busy frame a beacon
 *    is lost only when it meets what the cell does there (about 7 %).
 *  - Two claims at a time: a window (a search, a beacon) and random
 *    access (LBT, the request, the answer window).
 */

#include <onrp/mac/core.h>
#include <onrp/util.h>

#include "data_priv.h"

#define S  ((uint64_t)ONRP_PHY_SUBSLOT_TICKS)
#define SS ONRP_PHY_SUBSLOTS_PER_FRAME

static uint64_t bits(int32_t lo, int32_t hi)
{
	lo = ONRP_MAX(lo, 0);
	hi = ONRP_MIN(hi, (int32_t)SS);
	return hi <= lo ? 0U : (((1ULL << (hi - lo)) - 1U) << lo);
}

/* A child's block in frame f, a subslot wider each side (its window opens
 * early, its answer's DL closes late). */
static uint64_t alloc_busy(const struct onrp_mac *mac, const struct onrp_mac_alloc *a, uint32_t f)
{
	uint64_t s;

	if (!a->valid) {
		return 0;
	}
	s = mac_alloc_in(a, f) ? mac_alloc_span(&mac->ft.fm, a) : 0U;
	s |= (s << 1) | (s >> 1);
	if (a->block == 0 && mac_alloc_in(a, f + 1U)) {
		s |= 1ULL << (SS - 1U); /* the next frame's window opens in this one */
	}
	return s;
}

/* The subslots the cell uses in frame f. */
static uint64_t busy(const struct onrp_mac *mac, uint32_t f)
{
	const struct onrp_mac_ft_state *ft = &mac->ft;
	const struct onrp_mac_fmap_info *fm = &ft->fm;
	uint64_t m = mac_ft_resv_mask(mac, f);

	if (mac_ft_beacon_in(mac, f)) {
		m |= bits(0, fm->beacon_len + 1);
	}
	if (f == ft->next_lms || (ft->lms_busy_op && f == ft->lms_frame) ||
	    (ft->rescan && f - ft->scan_frame < ft->scan_run)) {
		return ~0ULL;
	}
	if (mac_ft_door_frame(mac, f)) {
		m |= mac_fmap_door_mask(fm) | mac_fmap_span(fm, fm->resp_block);
	}
	for (unsigned int i = 0; i < ONRP_MAC_CHILD_MAX; i++) {
		const struct onrp_mac_child *c = &ft->child[i];

		if (c->used) {
			m |= alloc_busy(mac, &c->alloc, f) | (c->moving ? alloc_busy(mac, &c->old, f) : 0U);
		}
	}
	for (unsigned int i = 0; i < ONRP_MAC_FT_TX_SLOTS; i++) {
		m |= ft->utx[i].busy && ft->utx[i].frame == f ? ft->utx[i].span : 0U;
	}
	/* Its windows open early, its answers close late: a subslot either
	 * side of everything (the door's opened into a claim's gap, 4.5c). */
	return m | (m << 1) | (m >> 1);
}

/* ... and a subslot wider across the frame's edges too: an operation of
 * whole frames runs on a nominal duration while the cell's frames follow
 * the parent's rate, and ended past its last frame (simulator, 4.5c-2:
 * one tick inside the radio's gap). */
static uint64_t busy_edges(const struct onrp_mac *mac, uint32_t f)
{
	return busy(mac, f) | (busy(mac, f - 1U) >> (SS - 1U)) |
	       ((busy(mac, f + 1U) & 1U) << (SS - 1U));
}

static uint64_t claim_bits(const struct onrp_mac *mac, const struct onrp_mac_ft_claim *c,
			   uint32_t f)
{
	uint64_t t = mac_ft_frame_time(mac, f);

	if (c->t1 <= t || c->t0 >= t + ONRP_PHY_FRAME_TICKS) {
		return 0;
	}

	int32_t lo = c->t0 > t ? (int32_t)((c->t0 - t) / S) : 0;
	int32_t hi = (int32_t)((ONRP_MIN(c->t1 - t, ONRP_PHY_FRAME_TICKS) + S - 1U) / S);

	return bits(lo, hi);
}

uint64_t mac_ft_claim_mask(const struct onrp_mac *mac, uint32_t f)
{
	return claim_bits(mac, &mac->ft.claim[0], f) | claim_bits(mac, &mac->ft.claim[1], f);
}

static bool grant(struct onrp_mac *mac, int kind, uint64_t a, uint64_t e, uint64_t *t0,
		  uint64_t *t1)
{
	mac->ft.claim[kind] = (struct onrp_mac_ft_claim){.t0 = a, .t1 = e};
	*t0 = a;
	*t1 = e;
	return true;
}

bool mac_ft_claim(struct onrp_mac *mac, int kind, uint64_t from, uint64_t until, uint64_t min,
		  uint64_t *t0, uint64_t *t1)
{
	uint64_t gap = (uint64_t)mac_radio_gap(mac) + mac->env->margin;
	uint64_t used_end = 0, a = 0;
	bool run = false;

	/* Frame by frame, subslot by subslot: the first stretch the cell (and
	 * the other claim) leaves, the radio's gap kept to what comes before
	 * and after it (asked for: at most a Cluster Beacon period). */
	for (uint32_t f = mac_ft_frame_of(mac, from > gap ? from - gap : 0);
	     mac_ft_frame_time(mac, f) < until + gap; f++) {
		uint64_t m = busy_edges(mac, f) | claim_bits(mac, &mac->ft.claim[kind ^ 1], f);
		uint64_t ft0 = mac_ft_frame_time(mac, f);

		for (uint32_t i = 0; i < SS; i++) {
			uint64_t ss = ft0 + i * S;

			if ((m >> i & 1U) == 0) {
				if (!run) {
					a = ONRP_MAX(ONRP_MAX(from, ss), used_end != 0 ? used_end + gap : 0U);
					run = true;
				}
				continue;
			}
			if (run && ss > gap && ONRP_MIN(until, ss - gap) > a &&
			    ONRP_MIN(until, ss - gap) - a >= min) {
				return grant(mac, kind, a, ONRP_MIN(until, ss - gap), t0, t1);
			}
			run = false;
			used_end = ss + S;
			if (ss >= until) {
				return false;
			}
		}
	}
	return run && until > a && until - a >= min && grant(mac, kind, a, until, t0, t1);
}

void mac_ft_claim_end(struct onrp_mac *mac, int kind)
{
	mac->ft.claim[kind] = (struct onrp_mac_ft_claim){0};
}
