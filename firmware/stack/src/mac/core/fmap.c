// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * The FT's frame map (doc/stack/mac.md, "Frame map"), computed from the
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
 *  - Door (RACH): rach.length_slots slots from the first block boundary
 *    after the beacon area (block 1), every rach.every_frames frames;
 *    the blocks it overlaps are not used in door frames (impl.).
 *  - Response block: the last block, kept free in door frames for the
 *    answers to random access (5.3.2: in the response window).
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
	fm->pitch = (uint8_t)(UL_LEN + d + DL_LEN + g);
	fm->blocks = (uint8_t)(ONRP_PHY_SUBSLOTS_PER_FRAME / fm->pitch);
	fm->resp_block = (uint8_t)(fm->blocks - 1U);
	/* The first block boundary at or after the beacon area. */
	fm->door_start = (uint8_t)(((MAC_BEACON_AREA + fm->pitch - 1U) / fm->pitch) * fm->pitch);
	/* Up to the response block (rach.length_slots is the configured
	 * size; a smaller frame map caps it). */
	door = 2U * mac->cfg.rach.length_slots;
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
	       (fm->door_len > 0 && lo < (uint32_t)fm->door_start + fm->door_len &&
		fm->door_start < hi);
}
