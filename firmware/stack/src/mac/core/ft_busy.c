// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core, the FT of a router: what its cell uses in a frame, in
 * subslots, for the claims of its PT (rule T3 a; ft_claim.c): its beacon
 * area in a beacon frame; a last-minute scan's whole frame; the door and
 * the answer block in a door frame; every child's block (and the old one
 * of a child that moves); an answer planned already; the PT's
 * reservations — each a subslot wider either side (windows open early).
 */

#include <onrp/mac/core.h>
#include <onrp/util.h>

#include "data_priv.h"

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
	s = mac_alloc_in(a, f) ? mac_alloc_span(&mac->ft->fm, a) : 0U;
	s |= (s << 1) | (s >> 1);
	if (a->block == 0 && mac_alloc_in(a, f + 1U)) {
		s |= 1ULL << (SS - 1U); /* the next frame's window opens in this one */
	}
	return s;
}

/* Its Network Beacon on the network's beacon channel (ft_nbc.c). */
static uint64_t nbc_mask(const struct onrp_mac_ft_state *ft, uint32_t f)
{
	return ft->nbc_busy && f == ft->nbc_frame
		       ? bits(ft->nbc_ss, ft->nbc_ss + (int32_t)MAC_NBC_SUBSLOTS)
		       : 0U;
}

/* The subslots the cell uses in frame f; tr: for a try of its PT's — the
 * PT's slot gives way (pt_data.c) and the door, unless the radio has it
 * already (mac_ft_door_open()). */
static uint64_t busy(const struct onrp_mac *mac, uint32_t f, bool tr)
{
	const struct onrp_mac_ft_state *ft = mac->ft;
	const struct onrp_mac_fmap_info *fm = &ft->fm;
	uint64_t m;

	/* Its first scan: only the measurement's frames with the
	 * radio — the PT's own times are its reservations, which the scan
	 * keeps off, and its claims. */
	if (mac->state != ONRP_MAC_STATE_BEACON) {
		return f - ft->scan_frame < ft->scan_run ? ~0ULL : 0U;
	}
	m = mac_ft_resv_mask(mac, f, !tr) | mac_ft_win_mask(mac, f) | mac_ft_xfer_mask(mac, f);
	if (mac_ft_beacon_in(mac, f)) {
		m |= bits(0, fm->beacon_len + 1);
	}
	if (f == ft->next_lms || (ft->lms_busy_op && f == ft->lms_frame) ||
	    (ft->rescan && f - ft->scan_frame < ft->scan_run)) {
		return ~0ULL;
	}
	if (mac_ft_door_frame(mac, f) && (!tr || f < ft->next_door)) {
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
	m |= nbc_mask(ft, f);
	/* Its windows open early, its answers close late: a subslot either
	 * side of everything (the door's opened into a claim's gap). */
	return m | (m << 1) | (m >> 1);
}

/* The same as its PT's RX in its parent's broadcast window sees it,
 * to the subslot: not the PT's own times (pt_win_rx.c has them)
 * nor the response block (answers keep off the window, ft_child.c); the
 * door and a last-minute scan only where they run (ft_utx.c, ft_lms.c).
 * What opens early or closes late does so by an RX guard at most
 * (mac_ft_cell_free()). */
static uint64_t win_busy(const struct onrp_mac *mac, uint32_t f)
{
	const struct onrp_mac_ft_state *ft = mac->ft;
	const struct onrp_mac_fmap_info *fm = &ft->fm;
	uint64_t m;

	if (mac->state != ONRP_MAC_STATE_BEACON) {
		return f - ft->scan_frame < ft->scan_run ? ~0ULL : 0U;
	}
	if (ft->rescan && f - ft->scan_frame < ft->scan_run) {
		return ~0ULL;
	}
	m = mac_ft_win_mask(mac, f) | mac_ft_xfer_mask(mac, f);
	m |= mac_ft_beacon_in(mac, f) ? bits(0, fm->beacon_len) : 0U;
	if (f == ft->next_lms || (ft->lms_busy_op && f == ft->lms_frame)) {
		m |= mac_ft_lms_mask(mac);
	}
	m |= mac_ft_door_frame(mac, f) ? mac_ft_door_rx_mask(mac) : 0U;
	for (unsigned int i = 0; i < ONRP_MAC_CHILD_MAX; i++) {
		const struct onrp_mac_child *c = &ft->child[i];

		for (int k = 0; k < 2 && c->used; k++) {
			const struct onrp_mac_alloc *a = k == 0 ? &c->alloc : &c->old;

			if (!a->valid || (k == 1 && !c->moving)) {
				continue;
			}
			m |= mac_alloc_in(a, f) ? mac_alloc_span(fm, a) : 0U;
			if (a->block == 0 && mac_alloc_in(a, f + 1U)) {
				m |= 1ULL << (SS - 1U); /* its window opens in this frame */
			}
		}
	}
	for (unsigned int i = 0; i < ONRP_MAC_FT_TX_SLOTS; i++) {
		m |= ft->utx[i].busy && ft->utx[i].frame == f ? ft->utx[i].span : 0U;
	}
	return m | nbc_mask(ft, f);
}

/* ... and a subslot wider across the frame's edges too: an operation of
 * whole frames runs on a nominal duration while the cell's frames follow
 * the parent's rate, and ended past its last frame (simulator:
 * one tick inside the radio's gap). */
uint64_t mac_ft_busy(const struct onrp_mac *mac, uint32_t f, enum mac_busy view)
{
	uint64_t m[3];

	for (int k = 0; k < 3; k++) {
		uint32_t g = f + (uint32_t)k - 1U;

		m[k] = view == MAC_BUSY_WIN ? win_busy(mac, g) : busy(mac, g, view == MAC_BUSY_TRY);
	}
	return m[1] | (m[0] >> (SS - 1U)) | ((m[2] & 1U) << (SS - 1U));
}
