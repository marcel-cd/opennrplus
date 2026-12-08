// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core, FT: its broadcast window (plan 7.1b, rules R2, M1;
 * doc/stack/mac.org "Broadcast window (as built)").
 *
 *  - The window is the DL part of one block of the grid of the network's
 *    part length (plan 4.6) in every frame. The block is picked when it
 *    opens: never one whose DL part, with the guard after it (the radio's
 *    turn), the beacon area, the door with its guard or the response
 *    block take, nor one a reservation of a router's PT takes in every
 *    frame (its parent's window, T3); of the rest the one its children's
 *    allocations use least (each counts 1/Repetition of the frames), a
 *    tie drawn from the Long RD ID (N1).
 *  - For every child, later ones too, or for the ones named; never a
 *    pledge (its join link carries the join only, J1). Each is told by a
 *    Resource Allocation IE in a DL TB of its own (ft_win_tell.c), the
 *    end the same way.
 *  - A router whose PT listens in its parent's window keeps that time
 *    free in its cell while it lasts (T3, ft_resv.c): children whose slot
 *    meets it move (T3 c), its own window takes another block, answers
 *    and claims keep off it, its door and last-minute scans run beside it
 *    (ft_utx.c, ft_lms.c), re-scans wait; only its beacons do not give
 *    way (the PT does not listen where they meet it).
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

/* The window's part: the network's (plan 4.10), as a link gets it. */
static uint8_t part(const struct onrp_mac *mac)
{
	uint8_t p = mac->env->fixed.part_len;

	p = (uint8_t)ONRP_CLAMP(p, ONRP_MAC_PART_MIN, ONRP_MAC_PART_MAX);
	while (p > ONRP_MAC_PART_MIN &&
	       onrp_phy_tbs_bytes(mac->par.mcs, p) > (int)ONRP_MAC_TB_MAX) {
		p--;
	}
	return p;
}

static uint64_t dl_mask(const struct onrp_mac *mac, uint8_t p, uint8_t b)
{
	const struct onrp_mac_alloc a = {.valid = true, .block = b, .part = p, .repeat = 1};

	return bits(mac_alloc_dl(&mac->ft.fm, &a), (uint32_t)p + mac->ft.fm.guard);
}

uint8_t mac_ft_win_dl(const struct onrp_mac *mac)
{
	const struct onrp_mac_ft_win *w = &mac->ft.win;
	const struct onrp_mac_alloc a = {.valid = true, .block = w->block, .part = w->part};

	return mac_alloc_dl(&mac->ft.fm, &a);
}

uint64_t mac_ft_win_mask(const struct onrp_mac *mac, uint32_t f)
{
	const struct onrp_mac_ft_win *w = &mac->ft.win;

	return w->open && f >= w->first ? dl_mask(mac, w->part, w->block) : 0U;
}

/* The block for the window, or -ENOSPC. */
static int pick(const struct onrp_mac *mac, uint8_t p)
{
	const struct onrp_mac_fmap_info *fm = &mac->ft.fm;
	uint8_t n = mac_fmap_blocks(fm, p);
	uint64_t fixed = bits(0, fm->beacon_len) | mac_fmap_door_mask(fm) |
			 mac_ft_resv_win_mask(mac) | mac_ft_xfer_spans(mac); /* 7.1c */
	uint32_t rot = n != 0U ? mac_alloc_hash(mac->long_id) % n : 0U;
	uint32_t best = UINT32_MAX;
	int b = -ENOSPC;

	for (uint8_t i = 0; i < n; i++) {
		uint8_t k = (uint8_t)((rot + i) % n);
		uint64_t m = dl_mask(mac, p, k);
		uint32_t load = 0;

		if ((m & fixed) != 0U) {
			continue;
		}
		for (unsigned int j = 0; j < ONRP_MAC_CHILD_MAX; j++) {
			const struct onrp_mac_child *c = &mac->ft.child[j];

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

static bool member(const uint32_t *ids, size_t n, uint32_t id)
{
	for (size_t i = 0; i < n; i++) {
		if (ids[i] == id) {
			return true;
		}
	}
	return false;
}

/* A child that can be in it: not a pledge (J1). */
static bool fit(const struct onrp_mac *mac, const struct onrp_mac_child *c)
{
	return c->used && (mac_link_sec(mac, c) || !mac_sec_on(mac));
}

/* Children in it are told (again): a new window, a new block. */
static void retell(struct onrp_mac *mac)
{
	for (unsigned int i = 0; i < ONRP_MAC_CHILD_MAX; i++) {
		struct onrp_mac_child *c = &mac->ft.child[i];

		if (c->used && c->win == ONRP_MAC_WIN_TOLD) {
			c->win = ONRP_MAC_WIN_ADD;
		}
	}
	mac->ft.win.gen = (uint8_t)(mac->ft.win.gen % 255U + 1U); /* 1..255 */
}

/* The lowest MCS of its children's links now (none: the signalling's). */
static uint8_t lowest(const struct onrp_mac *mac)
{
	uint8_t m = UINT8_MAX;

	for (unsigned int i = 0; i < ONRP_MAC_CHILD_MAX; i++) {
		const struct onrp_mac_child *c = &mac->ft.child[i];

		if (c->used && (c->win == ONRP_MAC_WIN_ADD || c->win == ONRP_MAC_WIN_TOLD)) {
			m = ONRP_MIN(m, mac_ft_link_mcs(mac, c));
		}
	}
	return m != UINT8_MAX ? m : mac_sig_mcs(mac);
}

int onrp_mac_win_open(struct onrp_mac *mac, const uint32_t *ids, size_t n)
{
	struct onrp_mac_ft_win *w;

	if (mac == NULL || mac->env == NULL || mac->role != ONRP_MAC_ROLE_FT || !mac->running ||
	    mac->state != ONRP_MAC_STATE_BEACON || (ids == NULL && n != 0)) {
		return -EINVAL;
	}
	w = &mac->ft.win;
	if (!w->open) {
		int b = pick(mac, part(mac));

		if (b < 0) {
			return b;
		}
		w->block = (uint8_t)b;
		w->part = part(mac);
		w->first = mac_ft_frame_of(mac, mac_now(mac)) + 2U;
		w->next = w->first;
		/* 5.9.1.1: its counter starts at a true random value. */
		onrp_sec_tx_init(&w->ctr, mac->env->random(mac->env->ctx),
				 (uint16_t)mac->env->random(mac->env->ctx));
		w->open = true;
		retell(mac);
	}
	w->all = ids == NULL;
	for (unsigned int i = 0; i < ONRP_MAC_CHILD_MAX; i++) {
		struct onrp_mac_child *c = &mac->ft.child[i];
		bool in = fit(mac, c) && (w->all || member(ids, n, c->long_id));

		if (in && c->win != ONRP_MAC_WIN_TOLD) {
			c->win = ONRP_MAC_WIN_ADD;
		} else if (!in && c->win != ONRP_MAC_WIN_NONE) {
			c->win = ONRP_MAC_WIN_END;
		}
	}
	w->mcs = lowest(mac);
	mac_log(mac, ONRP_MAC_LOG_INF,
		"broadcast window: block %u, subslots %u-%u every frame from frame %u, "
		"MCS%u, %u octets",
		w->block, mac_ft_win_dl(mac), mac_ft_win_dl(mac) + w->part - 1U,
		(unsigned int)w->first, w->mcs, (unsigned int)onrp_mac_win_max(mac));
	mac_ft_win_tick(mac);
	mac_ft_arm(mac);
	return 0;
}

int onrp_mac_win_close(struct onrp_mac *mac)
{
	if (mac == NULL || mac->env == NULL || mac->role != ONRP_MAC_ROLE_FT) {
		return -EINVAL;
	}
	if (!mac->ft.win.open) {
		return -EALREADY;
	}
	mac->ft.win.open = false;
	mac_ft_win_flush(mac);
	/* -4 6.4.3.3: each child its own slot again (ft_win_tell.c). */
	for (unsigned int i = 0; i < ONRP_MAC_CHILD_MAX; i++) {
		struct onrp_mac_child *c = &mac->ft.child[i];

		if (c->used && c->win != ONRP_MAC_WIN_NONE) {
			c->win = ONRP_MAC_WIN_END;
		}
	}
	mac_log(mac, ONRP_MAC_LOG_INF, "broadcast window closed after %u SDUs",
		(unsigned int)mac->ft.win.sent);
	mac_ft_win_tick(mac);
	if (mac->running && mac->state == ONRP_MAC_STATE_BEACON) {
		mac_ft_arm(mac);
	}
	return 0;
}

void mac_ft_win_child(struct onrp_mac *mac, struct onrp_mac_child *c)
{
	const struct onrp_mac_ft_win *w = &mac->ft.win;

	c->win = w->open && fit(mac, c) && (w->all || c->win != ONRP_MAC_WIN_NONE)
			 ? ONRP_MAC_WIN_ADD
			 : ONRP_MAC_WIN_NONE;
}

void mac_ft_win_moved(struct onrp_mac *mac, struct onrp_mac_child *c)
{
	(void)mac;
	if (c->win == ONRP_MAC_WIN_TOLD) {
		c->win = ONRP_MAC_WIN_ADD;
	} else if (c->win == ONRP_MAC_WIN_END) {
		c->win = ONRP_MAC_WIN_NONE;
	}
}

void mac_ft_win_parent(struct onrp_mac *mac)
{
	struct onrp_mac_ft_state *ft = &mac->ft;
	struct onrp_mac_ft_win *w = &ft->win;

	if (!mac->running || ft->follow == NULL || ft->fm.pitch == 0U) {
		return;
	}
	ft->resv[2] = mac_ft_resv_win(mac);
	ft->resv[3] = mac_ft_resv_xfer(mac); /* its PT's transfer slot (7.1c) */
	if ((!ft->resv[2].valid && !ft->resv[3].valid) || mac->state != ONRP_MAC_STATE_BEACON) {
		return;
	}
	for (unsigned int i = 0; i < ONRP_MAC_CHILD_MAX; i++) {
		struct onrp_mac_child *c = &ft->child[i];

		if (c->used && c->alloc.valid && !c->moving && mac_ft_resv_clash(mac, &c->alloc)) {
			(void)mac_ft_move(mac, c, "it meets the parent's broadcast window (T3 c)");
		}
	}
	if (w->open && (dl_mask(mac, w->part, w->block) & mac_ft_resv_win_mask(mac)) != 0U) {
		int b = pick(mac, w->part);

		if (b < 0) {
			mac_log(mac, ONRP_MAC_LOG_WRN, "broadcast window: no block left, closed");
			(void)onrp_mac_win_close(mac);
		} else {
			w->block = (uint8_t)b;
			retell(mac);
			mac_log(mac, ONRP_MAC_LOG_INF,
				"broadcast window: to block %u (the parent's)", w->block);
		}
	}
	mac_ft_lms_recheck(mac);
	mac_ft_arm(mac);
}
