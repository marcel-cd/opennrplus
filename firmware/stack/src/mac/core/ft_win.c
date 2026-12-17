// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core, FT: its broadcast window (rules R2, M1;
 * doc/stack/mac.org "Broadcast window (as built)").
 *
 *  - The window is the DL part of one block of the grid of the network's
 *    part length in every frame. The block is picked when it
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
 *  - Two may want it open: its own sender (onrp_mac_win_open(): the sink's
 *    stream to all, an update's pass at any parent) and, at a router, its
 *    parent's window (M1). It is open while either wants it, for the
 *    union of their children, and closes when neither does.
 *  - A router whose PT listens in its parent's window has its own open
 *    for every child while that lasts (M1: a message to all goes on) and
 *    keeps that time free in its cell (T3, ft_resv.c): children whose slot
 *    meets it move (T3 c), its own window takes another block, answers
 *    and claims keep off it, its door and last-minute scans run beside it
 *    (ft_utx.c, ft_lms.c), re-scans wait; only its beacons do not give
 *    way (the PT does not listen where they meet it).
 */

#include <errno.h>

#include <onrp/mac/core.h>
#include <onrp/util.h>

#include "data_priv.h"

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

/* Who is in it now: every child for its parent's window or an own one for
 * all, else the ones named; each told the window or its end. */
static void apply(struct onrp_mac *mac)
{
	struct onrp_mac_ft_win *w = &mac->ft.win;

	w->all = w->follow || (w->own && w->own_all);
	for (unsigned int i = 0; i < ONRP_MAC_CHILD_MAX; i++) {
		struct onrp_mac_child *c = &mac->ft.child[i];
		bool in = fit(mac, c) && (w->all || (w->own && c->win_own));

		if (in && c->win != ONRP_MAC_WIN_TOLD) {
			c->win = ONRP_MAC_WIN_ADD;
		} else if (!in && c->win != ONRP_MAC_WIN_NONE) {
			c->win = ONRP_MAC_WIN_END;
		}
	}
	w->mcs = lowest(mac);
	mac_ft_win_tick(mac);
	mac_ft_arm(mac);
}

/* The window opened: its block picked, its counter drawn. */
static int begin(struct onrp_mac *mac)
{
	struct onrp_mac_ft_win *w = &mac->ft.win;
	int b;

	if (w->open) {
		return 0;
	}
	b = mac_ft_win_pick(mac, mac_ft_win_part(mac));
	if (b < 0) {
		return b;
	}
	w->block = (uint8_t)b;
	w->part = mac_ft_win_part(mac);
	w->first = mac_ft_frame_of(mac, mac_now(mac)) + 2U;
	w->next = w->first;
	/* 5.9.1.1: its counter starts at a true random value. */
	onrp_sec_tx_init(&w->ctr, mac->env->random(mac->env->ctx),
			 (uint16_t)mac->env->random(mac->env->ctx));
	w->open = true;
	retell(mac);
	return 0;
}

/* Neither wants it any more: what waits goes, each child its own slot again. */
static void shut(struct onrp_mac *mac)
{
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
}

int onrp_mac_win_open(struct onrp_mac *mac, const uint32_t *ids, size_t n)
{
	struct onrp_mac_ft_win *w;
	int err;

	if (mac == NULL || mac->env == NULL || mac->role != ONRP_MAC_ROLE_FT || !mac->running ||
	    mac->state != ONRP_MAC_STATE_BEACON || (ids == NULL && n != 0)) {
		return -EINVAL;
	}
	w = &mac->ft.win;
	err = begin(mac);
	if (err != 0) {
		return err;
	}
	w->own = true;
	w->own_all = ids == NULL;
	for (unsigned int i = 0; i < ONRP_MAC_CHILD_MAX; i++) {
		struct onrp_mac_child *c = &mac->ft.child[i];

		c->win_own = c->used && !w->own_all && member(ids, n, c->long_id);
	}
	apply(mac);
	mac_log(mac, ONRP_MAC_LOG_INF,
		"broadcast window: block %u, subslots %u-%u every frame from frame %u, "
		"MCS%u, %u octets",
		w->block, mac_ft_win_dl(mac), mac_ft_win_dl(mac) + w->part - 1U,
		(unsigned int)w->first, w->mcs, (unsigned int)onrp_mac_win_max(mac));
	return 0;
}

int onrp_mac_win_close(struct onrp_mac *mac)
{
	struct onrp_mac_ft_win *w;

	if (mac == NULL || mac->env == NULL || mac->role != ONRP_MAC_ROLE_FT) {
		return -EINVAL;
	}
	w = &mac->ft.win;
	if (!w->own) {
		return -EALREADY;
	}
	w->own = w->own_all = false;
	for (unsigned int i = 0; i < ONRP_MAC_CHILD_MAX; i++) {
		mac->ft.child[i].win_own = false;
	}
	if (w->follow) {
		apply(mac); /* its parent's window still wants it: every child */
	} else {
		shut(mac);
	}
	return 0;
}

void mac_ft_win_child(struct onrp_mac *mac, struct onrp_mac_child *c)
{
	const struct onrp_mac_ft_win *w = &mac->ft.win;

	/* A child that comes while the window is open for all is told it; one
	 * named again (associated anew) is told it again. */
	c->win = w->open && fit(mac, c) && (w->all || c->win != ONRP_MAC_WIN_NONE || c->win_own)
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

void mac_ft_win_follow(struct onrp_mac *mac)
{
	struct onrp_mac_ft_state *ft = &mac->ft;
	bool on;

	if (!mac->running || ft->follow == NULL || mac->state != ONRP_MAC_STATE_BEACON) {
		return;
	}
	on = ft->follow->pt.win.on;
	if (on && !ft->win.follow) {
		if (begin(mac) != 0) {
			mac_log(mac, ONRP_MAC_LOG_WRN, "broadcast window: no block beside the parent's");
			return;
		}
		ft->win.follow = true;
		apply(mac);
	} else if (!on && ft->win.follow) {
		ft->win.follow = false;
		if (ft->win.own) {
			apply(mac); /* its own sender still wants it: its children */
		} else {
			shut(mac);
		}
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
	ft->resv[3] = mac_ft_resv_xfer(mac); /* its PT's transfer slot */
	mac_ft_win_follow(mac); /* M1: its own window while its parent's is on */
	if ((!ft->resv[2].valid && !ft->resv[3].valid) || mac->state != ONRP_MAC_STATE_BEACON) {
		return;
	}
	for (unsigned int i = 0; i < ONRP_MAC_CHILD_MAX; i++) {
		struct onrp_mac_child *c = &ft->child[i];

		if (c->used && c->alloc.valid && !c->moving && mac_ft_resv_clash(mac, &c->alloc)) {
			(void)mac_ft_move(mac, c, "it meets the parent's broadcast window (T3 c)");
		}
	}
	if (w->open && (mac_ft_win_dl_mask(mac, w->part, w->block) & mac_ft_resv_win_mask(mac)) != 0U) {
		int b = mac_ft_win_pick(mac, w->part);

		if (b < 0) {
			mac_log(mac, ONRP_MAC_LOG_WRN, "broadcast window: no block left, closed");
			w->own = w->own_all = w->follow = false;
			shut(mac);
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
