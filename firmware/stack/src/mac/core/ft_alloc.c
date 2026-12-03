// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core, FT: where a child's block goes (R1; TS 103 636-4 5.4.2,
 * 6.4.3.3; doc/stack/mac.md "Allocation per child").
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
 *   - a router's cell: it meets none of its PT's times (rule T3);
 *   - a router child's: not in that child's beacon frames nor the frame
 *     before them (T3; from its Association Request, Time to next).
 */

#include <errno.h>

#include <onrp/mac/core.h>

#include "data_priv.h"

/* A router child: its slot not in its beacon frames nor the frame before
 * (rule T3). */
bool mac_ft_alloc_meets(const struct onrp_mac_alloc *a, const struct mac_frames *f)
{
	return f != NULL && f->period != 0 &&
	       (mac_alloc_meets(a, f->phase, f->period) ||
		mac_alloc_meets(a, f->phase + f->period - 1U, f->period));
}

static bool usable(const struct onrp_mac *mac, const struct onrp_mac_alloc *a, bool strict,
		   const struct onrp_mac_child *self, const struct mac_frames *avoid)
{
	const struct onrp_mac_ft_state *ft = &mac->ft;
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
	    mac_ft_resv_clash(mac, a)) {
		return false;
	}
	if (mac_ft_alloc_meets(a, avoid)) {
		return false;
	}
	for (unsigned int i = 0; i < ONRP_MAC_CHILD_MAX; i++) {
		const struct onrp_mac_child *c = &ft->child[i];

		if (c->used && c != self && mac_alloc_clash(&ft->fm, a, &c->alloc)) {
			return false;
		}
	}
	return true;
}

int mac_ft_alloc_pick(const struct onrp_mac *mac, uint32_t long_id,
		      const struct onrp_airtime_link *k, uint32_t after,
		      const struct onrp_mac_child *self, const struct mac_frames *avoid,
		      struct onrp_mac_alloc *out)
{
	uint8_t r = k->repetition;
	uint32_t blocks = mac_fmap_blocks(&mac->ft.fm, k->length);
	uint32_t total = (uint32_t)r * blocks;

	if (r == 0) {
		return -ENOENT;
	}
	if (total == 0) {
		return -ENOSPC;
	}

	uint32_t p0 = mac_alloc_hash(long_id) % total;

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
