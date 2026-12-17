// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The MAC core's broadcast window (rules R2, M1, T3;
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
 * The update's transfer slot is told the same way:
 *   ft_xfer.c      FT: its block, the children moved off it, its IE
 *   ft_xfer_api.c  FT: open, close; the status
 *   ft_occ.c       FT: its occurrences (mac_ft_xfer_due())
 *   pt_xfer.c      PT: taken, dropped, its next occurrence (pt_data.c)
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
/* ft_win_pick.c: the window's part (the network's, as a link gets it), the
 * subslots its DL part and guard take in a frame, the block for it (or
 * -ENOSPC). */
uint8_t mac_ft_win_part(const struct onrp_mac *mac);
uint64_t mac_ft_win_dl_mask(const struct onrp_mac *mac, uint8_t p, uint8_t b);
int mac_ft_win_pick(const struct onrp_mac *mac, uint8_t p);
/* A child (re)associated: told (again) when the window is for it. */
void mac_ft_win_child(struct onrp_mac *mac, struct onrp_mac_child *c);
/* A child took its new slot: that slot's Resource Allocation (Add 0)
 * replaced the window at the child (6.4.3.3), told again. */
void mac_ft_win_moved(struct onrp_mac *mac, struct onrp_mac_child *c);
/* A router: its PT's parent window came, moved or went (T3): kept free
 * in the cell, children's slots moved off it, the own window too. */
void mac_ft_win_parent(struct onrp_mac *mac);
/* A router: its own window open for every child while its PT listens in
 * its parent's, closed with it (M1); also when its cell starts. */
void mac_ft_win_follow(struct onrp_mac *mac);
/* The children in it, those told. */
void mac_ft_win_count(const struct onrp_mac *mac, uint8_t *told, uint8_t *total);

/* ---- ft_win_tell.c ------------------------------------------------------------- */

/* Children to be told get a DL TB of their own (a queue entry without
 * an SDU) while the queue has room. */
void mac_ft_win_tick(struct onrp_mac *mac);
/* c has an IE to be told: the window's or its transfer slot's. */
bool mac_ft_win_pending(const struct onrp_mac_child *c);
/* The IE that entry carries to c in a TB going in frame ref; false: none
 * (it is told already); *xk: the transfer slot's (an end: either's). */
bool mac_ft_win_ie(const struct onrp_mac *mac, const struct onrp_mac_child *c, uint32_t ref,
		   struct onrp_mac_ie_val *v, uint8_t *kind, bool *xk);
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

/* ---- ft_xfer.c, pt_xfer.c: the update's transfer slot ----------------- */

/* FT: c's slot is served (to be told, told, its end to be told). */
bool mac_ft_xfer_on(const struct onrp_mac_child *c);
bool mac_ft_xfer_knows(const struct onrp_mac_child *c);
/* The transfer slots' spans: in frame f (served ones), in every frame (all
 * placed, waiting ones too); a's clash with one not self's; any placed. */
uint64_t mac_ft_xfer_mask(const struct onrp_mac *mac, uint32_t f);
uint64_t mac_ft_xfer_spans(const struct onrp_mac *mac);
bool mac_ft_xfer_clash(const struct onrp_mac *mac, const struct onrp_mac_alloc *a,
		       const struct onrp_mac_child *self);
bool mac_ft_xfer_any(const struct onrp_mac *mac);
/* Waiting ones get their block, once the slots in it moved away; one
 * placed (its block chosen, others moved off it, told when clear). */
void mac_ft_xfer_tick(struct onrp_mac *mac);
void mac_ft_xfer_place(struct onrp_mac *mac, struct onrp_mac_child *c);
/* The IE that tells c its slot in a TB going in frame ref. */
void mac_ft_xfer_ie(const struct onrp_mac *mac, const struct onrp_mac_child *c, uint32_t ref,
		    struct onrp_mac_ie_val *v);
/* c (re)associated: a slot it had goes, it waits for a new one. */
void mac_ft_xfer_child(struct onrp_mac *mac, struct onrp_mac_child *c);
/* ft_occ.c: the transfer slots' occurrences of frame f; the earliest. */
void mac_ft_xfer_due(struct onrp_mac *mac, uint64_t now, uint32_t f);
uint32_t mac_ft_xfer_next(const struct onrp_mac *mac);
/* ft_xtx.c: the transfer's DL TBs (processes 1, 2). None for anyone; c's
 * go; after c's uplink in frame f: its feedback (proc 1..2, 0xFF none),
 * the TB the responder handed out; the next one published; the responder
 * (interrupt) hands it out instead of the link's answer; an OP_DONE. */
void mac_ft_xtx_reset(struct onrp_mac *mac);
void mac_ft_xtx_end(struct onrp_mac *mac, struct onrp_mac_child *c);
void mac_ft_xtx_feedback(struct onrp_mac *mac, struct onrp_mac_child *c, uint8_t proc, bool ack,
			 uint32_t f);
void mac_ft_xtx_taken(struct onrp_mac *mac, struct onrp_mac_child *c, uint32_t f);
void mac_ft_xtx_prepare(struct onrp_mac *mac, struct onrp_mac_child *c);
bool mac_ft_xtx_respond(struct onrp_mac *mac, int ix, struct onrp_phy_tx *resp);
void mac_ft_xtx_on_evt(struct onrp_mac *mac, const struct onrp_phy_evt *evt);

/* PT: a Resource Allocation IE with Add 1, DL + UL, every frame: its
 * transfer slot (from frame f's SFN on); one with Add 0: its end (true);
 * dropped (association lost, its answers missed); the next occurrence
 * from `earliest` on (*f, its first tick *lo, its guard included); an
 * occurrence of it ran (sent, answered). */
void mac_pt_xfer_take(struct onrp_mac *mac, const struct onrp_mac_res_alloc *r, uint32_t f,
		      uint64_t now);
bool mac_pt_xfer_end(struct onrp_mac *mac, const struct onrp_mac_res_alloc *r);
void mac_pt_xfer_drop(struct onrp_mac *mac, const char *why);
bool mac_pt_xfer_next(const struct onrp_mac *mac, uint64_t earliest, uint32_t *f, uint64_t *lo);
void mac_pt_xfer_ran(struct onrp_mac *mac, bool sent, bool answered);
/* pt_win.c: r restates the slot the PT has (an end of what was added). */
bool mac_pt_own_slot(const struct onrp_mac *mac, const struct onrp_mac_res_alloc *r);
/* pt_data.c: the parts of the planned occurrence (its slot's or the
 * transfer slot's): first subslots, the UL part's and the DL part's length. */
void mac_pt_occ_parts(const struct onrp_mac *mac, uint8_t *ul, uint8_t *dl, uint8_t *ulen,
		      uint8_t *dlen);

/* ---- ft_claim.c, ft_resv.c (a router's cell, T3) --------------------------------- */

/* [t0, t1) — the radio's gap and the margin around it — is free in the
 * cell: its PT's window RX may go there. */
bool mac_ft_cell_free(const struct onrp_mac *mac, uint64_t t0, uint64_t t1);
/* ... and free of its PT's own times too (a router): for a transmission
 * of the cell that is in no frame plan (ft_nbc.c). */
bool mac_ft_radio_free(const struct onrp_mac *mac, uint64_t t0, uint64_t t1);
/* The PT's parent window in the cell's frames (invalid: none); its
 * transfer slot there. */
struct onrp_mac_ft_resv mac_ft_resv_win(const struct onrp_mac *mac);
struct onrp_mac_ft_resv mac_ft_resv_xfer(const struct onrp_mac *mac);
/* The parent's window's subslots and the PT's transfer slot's (in every
 * frame); what an operation of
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
