// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * The MAC core's broadcast window (plan 7.1b, rules R2, M1, T3;
 * <onrp/mac/win.h>), shared by its files. Part of data_priv.h; not an
 * API.
 *
 *   ft_win.c       FT: open, close, the block, the parent's window in a
 *                  router's cell
 *   win_status.c   status, the payload limit
 *   ft_win_tell.c  FT: each child told by unicast Resource Allocation in
 *                  a DL TB of its own, until one is acknowledged
 *   ft_win_tx.c    FT: an SDU a frame into the window, the frames it skips
 *   pt_win.c       PT: the window taken, dropped, listened to
 *   pt_win_rx.c    PT: its RX in the frames its operations leave free,
 *                  what comes there
 */

#ifndef ONRP_MAC_WIN_PRIV_H_
#define ONRP_MAC_WIN_PRIV_H_

#include <stdbool.h>
#include <stdint.h>

/* Window operations: the FT's TX (MAC_H_FT_TX, beacons below it) and the
 * PT's RX (MAC_H_PT_RX: search and Cluster Beacon windows below it,
 * MAC_LOOK_SEQ above) carry this bit in their sequence. */
#define MAC_WIN_SEQ 0x400000U

/* ---- ft_win.c, win_status.c ------------------------------------------------------ */

/* The window's DL part in frame f with the guard after it (0: no window
 * there); its DL part's first subslot. */
uint64_t mac_ft_win_mask(const struct onrp_mac *mac, uint32_t f);
uint8_t mac_ft_win_dl(const struct onrp_mac *mac);
/* A child (re)associated: told (again) when the window is for it. */
void mac_ft_win_child(struct onrp_mac *mac, struct onrp_mac_child *c);
/* A child took its new slot: that slot's Resource Allocation (Add 0)
 * replaced the window at the child (6.4.3.3), told again. */
void mac_ft_win_moved(struct onrp_mac *mac, struct onrp_mac_child *c);
/* A router: its PT's parent window came, moved or went (T3): kept free
 * in the cell, children's slots moved off it, the own window too. */
void mac_ft_win_parent(struct onrp_mac *mac);
/* The children in it, those told. */
void mac_ft_win_count(const struct onrp_mac *mac, uint8_t *told, uint8_t *total);

/* ---- ft_win_tell.c ------------------------------------------------------------- */

/* Children to be told get a DL TB of their own (a queue entry without
 * an SDU) while the queue has room. */
void mac_ft_win_tick(struct onrp_mac *mac);
/* The IE that entry carries to c in a TB going in frame ref; false: none
 * (it is told already). */
bool mac_ft_win_ie(const struct onrp_mac *mac, const struct onrp_mac_child *c, uint32_t ref,
		   struct onrp_mac_ie_val *v, uint8_t *kind);
/* Its TB was acknowledged / given up. */
void mac_ft_win_done(struct onrp_mac *mac, struct onrp_mac_child *c,
		     const struct onrp_mac_sdu_q *e, bool acked);

/* ---- ft_win_tx.c --------------------------------------------------------------- */

/* The next frame an SDU of the window may go in (UINT32_MAX: none). */
uint32_t mac_ft_win_next(const struct onrp_mac *mac);
/* The frame work reached f: its SDU, unless the block is taken. */
void mac_ft_win_due(struct onrp_mac *mac, uint64_t now, uint32_t f);
void mac_ft_win_on_evt(struct onrp_mac *mac, const struct onrp_phy_evt *evt);
/* Its TX is with the radio in frame f. */
bool mac_ft_win_tx_in(const struct onrp_mac *mac, uint32_t f);
/* Drop what waits (the window closed, the FT stops). */
void mac_ft_win_flush(struct onrp_mac *mac);

/* ---- pt_win.c, pt_win_rx.c ----------------------------------------------------- */

/* A Resource Allocation IE (Add 1, DL, every frame) in a DL TB that came
 * in frame f: the window. */
void mac_pt_win_take(struct onrp_mac *mac, const struct onrp_mac_res_alloc *r, uint32_t f,
		     uint64_t now);
/* One with Add 0 (or release all): true if it was the window's end —
 * then it leaves the slot as it is (impl.). */
bool mac_pt_win_end(struct onrp_mac *mac, const struct onrp_mac_res_alloc *r);
/* The window goes (association lost or released, idle, ended). */
void mac_pt_win_drop(struct onrp_mac *mac, const char *why);
void mac_pt_win_tick(struct onrp_mac *mac, uint64_t now);
uint64_t mac_pt_win_wake(const struct onrp_mac *mac);
/* Another operation of the PT at t: its RX ends first (cancelled). */
void mac_pt_win_before(struct onrp_mac *mac, uint64_t t);
void mac_pt_win_on_evt(struct onrp_mac *mac, const struct onrp_phy_evt *evt);
/* A PLCF type 1 packet (its RX, or the always-listening one). */
void mac_pt_win_rx(struct onrp_mac *mac, const struct onrp_phy_rx_info *rx, uint64_t now);
/* Its RX is with the radio and meets [t0, t1). */
bool mac_pt_win_meets(const struct onrp_mac *mac, uint64_t t0, uint64_t t1);

/* ---- ft_claim.c, ft_resv.c (a router's cell, T3) --------------------------------- */

/* [t0, t1) — the radio's gap and the margin around it — is free in the
 * cell: its PT's window RX may go there. */
bool mac_ft_cell_free(const struct onrp_mac *mac, uint64_t t0, uint64_t t1);
/* The PT's parent window in the cell's frames (invalid: none). */
struct onrp_mac_ft_resv mac_ft_resv_win(const struct onrp_mac *mac);
/* The parent's window's subslots (in every frame); what an operation of
 * the cell keeps off for the PT's RX there (wider: ft_resv.c); the
 * longest run of subslots in [lo, hi) not in used. */
uint64_t mac_ft_resv_win_mask(const struct onrp_mac *mac);
uint64_t mac_ft_resv_win_keep(const struct onrp_mac *mac);
void mac_ft_resv_run(uint64_t used, uint8_t lo, uint8_t hi, uint8_t *a, uint8_t *n);
/* An operation over subslots [a, a + n) of frame f would meet the PT's
 * times (mac_ft_resv_frame(): the whole frame). */
bool mac_ft_resv_part(const struct onrp_mac *mac, uint32_t f, uint8_t a, uint8_t n);
/* While the PT listens in its parent's window, a last-minute scan
 * measures the longest run outside it, the door is received there
 * (ft_lms.c, ft_utx.c): their subslots. */
uint64_t mac_ft_lms_mask(const struct onrp_mac *mac);
uint64_t mac_ft_door_rx_mask(const struct onrp_mac *mac);

#endif /* ONRP_MAC_WIN_PRIV_H_ */
