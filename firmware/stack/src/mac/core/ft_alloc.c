// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core, FT: where a child's block goes (R1; TS 103 636-4 5.4.2,
 * 6.4.3.3; doc/stack/mac.org "Allocation per child").
 *
 * A position is a phase (frame mod repeat) and a block of the grid of
 * its link's length (fmap.c): repeat × blocks positions per grid
 * (repetition 250, length 2: 250 × 6 = 1500). The first one tried is
 * hash(Long RD ID) mod that count; on a clash the next one (impl.). A
 * position is usable when
 *   - its UL and DL subslots are not busy (5.1.2 step 8), all-free
 *     ones first, then "possible" (5.4.2);
 *   - a block overlapping the beacon area never meets a beacon frame,
 *     one overlapping the door or the response block never a door frame
 *     (decision c: skipped only in those frames — with periodic beacons
 *     and doors that is a property of the phase);
 *   - no other child's block meets it in any frame;
 *   - a router's cell: it meets none of its PT's times (rule T3), nor
 *     a claim of its PT still to come (T3 a: a look around, a search
 *     part; found with a hall);
 *   - a router child's: not in that child's beacon frames nor the frame
 *     before them (T3; from its Association Request, Time to next);
 *   - not in a block a transfer slot takes (every frame).
 */

#include <errno.h>

#include <onrp/mac/codes.h>
#include <onrp/mac/core.h>

#include "data_priv.h"

struct mac_frames mac_ft_router_beacons(const struct onrp_mac *mac, const struct mac_updu *u,
				       uint32_t req)
{
	uint32_t cp = mac->par.cluster_period_frames;
	int32_t ms = onrp_mac_cb_period_ms(u->req.cb_period);
	uint32_t ttn = u->req.time_to_next_us;
	uint32_t len = mac->ft->fm.beacon_len * 10000U / ONRP_PHY_SUBSLOTS_PER_FRAME;
	struct mac_frames b = {0};

	if (!u->req.ft_mode || ms < 10 || cp == 0 || mac->ft->next_cb <= req) {
		return b;
	}

	/* Our last Cluster Beacon at or before the request. */
	uint32_t prev = mac->ft->next_cb - cp * ((mac->ft->next_cb - req + cp - 1U) / cp);
	uint32_t first = ttn / 10000U, last = (ttn + len) / 10000U;

	b.period = (uint32_t)ms / 10U;
	b.phase = (prev + last) % b.period;
	b.n = (uint8_t)(last - first + 2U); /* and the frame before (rule N1: anywhere) */
	return b;
}

/* A router child: its slot not in its beacon frames nor the frame before
 * (rule T3). */
bool mac_ft_alloc_meets(const struct onrp_mac_alloc *a, const struct mac_frames *f)
{
	for (uint32_t i = 0; f != NULL && f->period != 0 && i < f->n; i++) {
		if (mac_alloc_meets(a, (f->phase + f->period * 2U - i) % f->period, f->period)) {
			return true;
		}
	}
	return false;
}

/* A child must be able to ask through the door while it keeps its slot (a
 * router that changes its operating mode): random access in a door frame
 * and the answer window in the frame after (5.3.4: one frame from n + D +
 * 1). So a slot that comes round with the door is never in a door frame
 * nor the frame after:
 *  - its period a multiple of the door's: every one of its occurrences
 *    would lie there (simulator, rule N1: a router could never send its
 *    request, the two met in every period);
 *  - the door's period a multiple of its own (a slot every 5 frames, the
 *    door every 10): every door frame, or every frame after one, would
 *    hold an occurrence — the same, seen from the door. Not a slot every
 *    frame or every second one: each frame is its own or the one before,
 *    no phase is free, and a node with such a slot sends in it and does
 *    not ask through the door.
 * Periods that do not divide each other leave some door frame free. */
static bool door_locked(const struct onrp_mac *mac, const struct onrp_mac_alloc *a)
{
	uint32_t e = mac->cfg.rach.every_frames, r = a->repeat;

	return e != 0 && r != 0 && (r % e == 0 || (r >= 3U && e % r == 0)) &&
	       (mac_alloc_meets(a, mac->ft->door_phase, e) ||
		mac_alloc_meets(a, mac->ft->door_phase + 1U, e));
}

static bool usable(const struct onrp_mac *mac, const struct onrp_mac_alloc *a, bool strict,
		   const struct onrp_mac_child *self, const struct mac_frames *avoid)
{
	const struct onrp_mac_ft_state *ft = mac->ft;
	uint64_t mask = mac_alloc_mask(&ft->fm, a);

	if (!mac_ft_lms_free(mac, mask) || (strict && (ft->lms_possible & mask) != 0)) {
		return false;
	}
	if (mac_alloc_hits_beacon(&ft->fm, a) &&
	    (mac_alloc_meets(a, ft->next_cb, mac->par.cluster_period_frames) ||
	     mac_alloc_meets(a, ft->next_nb, mac->par.network_period_frames))) {
		return false;
	}
	if ((mac_alloc_hits_door(&ft->fm, a) &&
	     mac_alloc_meets(a, ft->door_phase, mac->cfg.rach.every_frames)) ||
	    mac_ft_resv_clash(mac, a) || door_locked(mac, a) || mac_ft_claim_meets(mac, a)) {
		return false;
	}
	if (mac_ft_alloc_meets(a, avoid) || mac_ft_xfer_clash(mac, a, NULL)) {
		return false; /* ... nor a transfer slot's block in any frame */
	}
	for (unsigned int i = 0; i < ONRP_MAC_CHILD_MAX; i++) {
		const struct onrp_mac_child *c = &ft->child[i];

		if (c->used && c != self && (mac_alloc_clash(&ft->fm, a, &c->alloc) ||
					    (c->moving && mac_alloc_clash(&ft->fm, a, &c->old)))) {
			return false;
		}
	}
	return true;
}

int mac_ft_alloc_pick(const struct onrp_mac *mac, uint32_t long_id,
		      const struct onrp_airtime_link *k, uint32_t after,
		      const struct onrp_mac_child *self, const struct mac_frames *avoid,
		      uint32_t salt, struct onrp_mac_alloc *out)
{
	uint8_t r = k->repetition;
	uint32_t blocks = mac_fmap_blocks(&mac->ft->fm, k->length);
	uint32_t total = (uint32_t)r * blocks;

	if (r == 0) {
		return -ENOENT;
	}
	if (total == 0) {
		return -ENOSPC;
	}

	uint32_t p0 = mac_alloc_hash(long_id ^ salt) % total;

	for (int strict = 1; strict >= 0; strict--) {
		for (uint32_t i = 0; i < total; i++) {
			uint32_t p = (p0 + i) % total;
			struct onrp_mac_alloc a = {
				.valid = true,
				.block = (uint8_t)(p % blocks),
				.part = k->length,
				.repeat = r,
				.listen_every = k->listen_every,
				.first = p / blocks, /* the phase */
			};

			if (!usable(mac, &a, strict != 0, self, avoid)) {
				continue;
			}
			/* The first occurrence after the response's frame,
			 * at most `repeat` frames on (one SFN value names it). */
			a.first = after + 1U + (a.first + r - (after + 1U) % r) % r;
			*out = a;
			return 0;
		}
	}
	return -ENOSPC;
}
