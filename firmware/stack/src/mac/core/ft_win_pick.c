// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core, FT: where its broadcast window lies (rules R2, M1;
 * doc/stack/mac.org "Broadcast window (as built)"): the DL part of one
 * block of the grid of the network's part length in every frame — never
 * one whose DL part, with the guard after it, the beacon area, the door
 * with its guard or the response block take, nor one a reservation of a
 * router's PT takes in every frame (its parent's window, T3), nor the
 * update's transfer region while a child has it; of the rest the one its children's
 * allocations use least, a tie drawn from the Long RD ID (N1).
 */

#include <errno.h>

#include <onrp/mac/core.h>
#include <onrp/util.h>

#include "data_priv.h"

#define SS ONRP_PHY_SUBSLOTS_PER_FRAME

static uint64_t bits(uint32_t lo, uint32_t n)
{
	n = ONRP_MIN(n, SS - ONRP_MIN(lo, SS));
	return n == 0U ? 0U : ((1ULL << n) - 1U) << lo;
}

/* The window's part: the network's, as a link gets it. */
uint8_t mac_ft_win_part(const struct onrp_mac *mac)
{
	uint8_t p = mac->env->fixed.part_len;

	p = (uint8_t)ONRP_CLAMP(p, ONRP_MAC_PART_MIN, ONRP_MAC_PART_MAX);
	while (p > ONRP_MAC_PART_MIN &&
	       onrp_phy_tbs_bytes(mac->par.mcs, p) > (int)ONRP_MAC_TB_MAX) {
		p--;
	}
	return p;
}

uint64_t mac_ft_win_dl_mask(const struct onrp_mac *mac, uint8_t p, uint8_t b)
{
	const struct onrp_mac_alloc a = {.valid = true, .block = b, .part = p, .repeat = 1};

	return bits(mac_alloc_dl(&mac->ft->fm, &a), (uint32_t)p + mac->ft->fm.guard);
}

uint8_t mac_ft_win_dl(const struct onrp_mac *mac)
{
	const struct onrp_mac_ft_win *w = &mac->ft->win;
	const struct onrp_mac_alloc a = {.valid = true, .block = w->block, .part = w->part};

	return mac_alloc_dl(&mac->ft->fm, &a);
}

uint64_t mac_ft_win_mask(const struct onrp_mac *mac, uint32_t f)
{
	const struct onrp_mac_ft_win *w = &mac->ft->win;

	return w->open && f >= w->first ? mac_ft_win_dl_mask(mac, w->part, w->block) : 0U;
}

/* The block for the window, or -ENOSPC. */
int mac_ft_win_pick(const struct onrp_mac *mac, uint8_t p)
{
	const struct onrp_mac_fmap_info *fm = &mac->ft->fm;
	uint8_t n = mac_fmap_blocks(fm, p);
	/* The update's transfer region while a child has it; one only
	 * kept for the next child may take the window (an update's pass uses
	 * no transfer slot meanwhile). */
	uint64_t fixed = bits(0, fm->beacon_len) | mac_fmap_door_mask(fm) |
			 mac_ft_resv_win_mask(mac) |
			 (mac_ft_xfer_any(mac) ? mac_ft_xfer_spans(mac) : 0U);
	uint32_t rot = n != 0U ? mac_alloc_hash(mac->long_id) % n : 0U;
	uint32_t best = UINT32_MAX;
	int b = -ENOSPC;

	for (uint8_t i = 0; i < n; i++) {
		uint8_t k = (uint8_t)((rot + i) % n);
		uint64_t m = mac_ft_win_dl_mask(mac, p, k);
		uint32_t load = 0;

		if ((m & fixed) != 0U) {
			continue;
		}
		for (unsigned int j = 0; j < ONRP_MAC_CHILD_MAX; j++) {
			const struct onrp_mac_child *c = &mac->ft->child[j];

			if (c->used && c->alloc.valid &&
			    (mac_alloc_span(fm, &c->alloc) & m) != 0U) {
				load += 25200U / c->alloc.repeat; /* its share of the frames */
			}
		}
		if (load < best) {
			best = load;
			b = k;
		}
	}
	return b;
}
