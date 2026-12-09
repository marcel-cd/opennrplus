// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * The FT's frame map (doc/stack/mac.org, "Frame map"), computed from the
 * radio and the configuration (C2). μ = 1: 48 subslots per frame.
 *
 *  - Block: UL 2 subslots | gap D | DL 2 subslots | guard G. D is the
 *    HARQ processing time (TS 103 636-4 5.5.1: feedback at n + D + 1),
 *    so the FT's DL answers the UL of the same block. G covers the
 *    radio's minimum gap between two operations (caps, IMMEDIATE: the
 *    FT's profile): the FT turns from the DL of one block to the UL RX of
 *    the next (impl.). nRF9151: D = 2, gap 26 956 ticks -> G = 2,
 *    pitch 8, 6 blocks per frame.
 *  - Beacon area: subslots 0-3 (2 slots), only in frames that carry a
 *    beacon (decision c); blocks overlapping it are not used there.
 *  - Door (RACH): the fixed door's subslots from the first block boundary
 *    after the beacon area (block 1), every rach.every_frames frames;
 *    the blocks it overlaps, with the guard after it (the radio turns
 *    from the door's RX), are not used in door frames (impl.).
 *  - Response block: the last block, kept free in door frames for the
 *    answers to random access (5.3.2: in the response window).
 *  - Part length per link (plan 4.6): a link with parts of L subslots
 *    (its airtime profile's length, 4.7) has blocks of its own pitch, UL L | gap D | DL L | guard G, from
 *    subslot 0; the beacon area, the door and the response block are
 *    subslot ranges every grid is checked against. The FT's own grid
 *    (beacon area, door, response block, its unicast TX) has L = 2.
 */

#include <onrp/mac/core.h>
#include <onrp/util.h>

#include "assoc_priv.h"

#define UL_LEN 2U
#define DL_LEN 2U

void mac_fmap_build(const struct onrp_mac *mac, struct onrp_mac_fmap_info *fm)
{
	const struct onrp_phy_caps *c = onrp_phy_caps(mac->env->phy);
	uint32_t gap = c->timing_valid ? c->timing[ONRP_PHY_PROFILE_IMMEDIATE].gap : 0;
	uint8_t d = onrp_phy_harq_delay(mac->env->phy);
	uint8_t g = (uint8_t)((gap + ONRP_PHY_SUBSLOT_TICKS - 1U) / ONRP_PHY_SUBSLOT_TICKS);
	uint32_t door;

	*fm = (struct onrp_mac_fmap_info){
		.beacon_len = MAC_BEACON_AREA,
		.ul_len = UL_LEN,
		.gap = d,
		.dl_len = DL_LEN,
	};
	fm->guard = g;
	fm->pitch = (uint8_t)(UL_LEN + d + DL_LEN + g);
	fm->blocks = (uint8_t)(ONRP_PHY_SUBSLOTS_PER_FRAME / fm->pitch);
	fm->resp_block = (uint8_t)(fm->blocks - 1U);
	/* The first block boundary at or after the beacon area. */
	fm->door_start = (uint8_t)(((MAC_BEACON_AREA + fm->pitch - 1U) / fm->pitch) * fm->pitch);
	/* Up to the response block (the fixed door; a smaller frame map
	 * caps it). */
	door = mac->env->fixed.door;
	fm->door_len = (uint8_t)ONRP_MIN(door, (uint32_t)fm->resp_block * fm->pitch -
						       fm->door_start);
	fm->door_ann_start = fm->door_start;
	fm->door_ann_len = fm->door_len;
}

uint8_t mac_fmap_ul(const struct onrp_mac_fmap_info *fm, uint8_t blk)
{
	return (uint8_t)(blk * fm->pitch);
}

uint8_t mac_fmap_dl(const struct onrp_mac_fmap_info *fm, uint8_t blk)
{
	return (uint8_t)(blk * fm->pitch + fm->ul_len + fm->gap);
}

uint8_t mac_fmap_pitch(const struct onrp_mac_fmap_info *fm, uint8_t part)
{
	return (uint8_t)(2U * part + fm->gap + fm->guard);
}

uint8_t mac_fmap_blocks(const struct onrp_mac_fmap_info *fm, uint8_t part)
{
	uint8_t p = mac_fmap_pitch(fm, part);

	return p != 0 ? (uint8_t)(ONRP_PHY_SUBSLOTS_PER_FRAME / p) : 0U;
}

static uint64_t bits(uint32_t lo, uint32_t n)
{
	return n >= 64U ? ~0ULL : ((1ULL << n) - 1U) << lo;
}

uint8_t mac_alloc_ul(const struct onrp_mac_fmap_info *fm, const struct onrp_mac_alloc *a)
{
	return (uint8_t)(a->block * mac_fmap_pitch(fm, a->part));
}

uint8_t mac_alloc_dl(const struct onrp_mac_fmap_info *fm, const struct onrp_mac_alloc *a)
{
	return (uint8_t)(mac_alloc_ul(fm, a) + a->part + fm->gap);
}

uint64_t mac_alloc_mask(const struct onrp_mac_fmap_info *fm, const struct onrp_mac_alloc *a)
{
	return bits(mac_alloc_ul(fm, a), a->part) | bits(mac_alloc_dl(fm, a), a->part);
}

uint64_t mac_alloc_span(const struct onrp_mac_fmap_info *fm, const struct onrp_mac_alloc *a)
{
	return bits(mac_alloc_ul(fm, a), mac_fmap_pitch(fm, a->part));
}

uint64_t mac_fmap_span(const struct onrp_mac_fmap_info *fm, uint8_t blk)
{
	return bits(mac_fmap_ul(fm, blk), fm->pitch);
}

/* The door's end with the radio's gap after its RX (the guard): a block
 * from there on can turn to TX or another RX (impl.). */
static uint32_t door_end(const struct onrp_mac_fmap_info *fm)
{
	return fm->door_len > 0 ? (uint32_t)fm->door_start + fm->door_len + fm->guard : 0U;
}

/* The door area with its guard and the response block (door frames only). */
static uint64_t door_span(const struct onrp_mac_fmap_info *fm)
{
	uint32_t resp = mac_fmap_ul(fm, fm->resp_block);

	return bits(fm->door_start, door_end(fm) - fm->door_start) |
	       bits(resp, ONRP_PHY_SUBSLOTS_PER_FRAME - resp);
}

uint64_t mac_fmap_door_mask(const struct onrp_mac_fmap_info *fm)
{
	return door_span(fm);
}

bool mac_alloc_hits_beacon(const struct onrp_mac_fmap_info *fm, const struct onrp_mac_alloc *a)
{
	return (mac_alloc_span(fm, a) & bits(0, fm->beacon_len)) != 0;
}

bool mac_alloc_hits_door(const struct onrp_mac_fmap_info *fm, const struct onrp_mac_alloc *a)
{
	return (mac_alloc_span(fm, a) & door_span(fm)) != 0;
}

uint64_t mac_fmap_mask(const struct onrp_mac_fmap_info *fm, uint8_t blk)
{
	uint64_t ul = ((1ULL << fm->ul_len) - 1U) << mac_fmap_ul(fm, blk);
	uint64_t dl = ((1ULL << fm->dl_len) - 1U) << mac_fmap_dl(fm, blk);

	return ul | dl;
}

bool mac_fmap_hits_beacon(const struct onrp_mac_fmap_info *fm, uint8_t blk)
{
	return mac_fmap_ul(fm, blk) < fm->beacon_len;
}

bool mac_fmap_hits_door(const struct onrp_mac_fmap_info *fm, uint8_t blk)
{
	uint32_t lo = mac_fmap_ul(fm, blk);
	uint32_t hi = lo + fm->pitch;

	return blk == fm->resp_block ||
	       (fm->door_len > 0 && lo < door_end(fm) && fm->door_start < hi);
}
