// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The MAC core's internals of a PT's choice of parent: which FTs it
 * believes in (pt_trust.c), a router's look around for a better one
 * (pt_look.c, pt_cheaper.c) and its move there (pt_try.c, pt_ra_ft.c).
 * Part of mesh_priv.h; not an API.
 */

#ifndef ONRP_MAC_PARENT_PRIV_H_
#define ONRP_MAC_PARENT_PRIV_H_

/* ---- pt_trust.c ------------------------------------------------------------- */

/* What the node knows of an FT, the best first. */
enum mac_trust {
	MAC_TRUST_PROVEN,     /* its last parent that answered with a valid seal */
	MAC_TRUST_BACKUP,     /* heard before its last search (doc/stack/mesh.org section 6) */
	MAC_TRUST_NEW,
	MAC_TRUST_DOUBT,      /* gave no valid answer lately */
};
/* The MAC's clock in s, never 0. */
static inline uint32_t mac_now_s(const struct onrp_mac *mac)
{
	return (uint32_t)(mac_now(mac) / ONRP_PHY_MS_TO_TICKS(1000U)) + 1U;
}
/* For a place among the FTs a pass hears. */
enum mac_trust mac_pt_trust(const struct onrp_mac *mac, uint32_t long_id);
/* For its choice, before room, signal and cost: the same after an FT
 * that gave no valid answer (and for a member's way back in, K2); before
 * that every FT but the doubted ones is alike (rule A1 decides). */
enum mac_trust mac_pt_trust_rank(const struct onrp_mac *mac, uint32_t long_id);
/* The table is full: the entry of the FT the node knows least of, for
 * one it knows more of; NULL: long_id is not such a one. */
struct onrp_mac_ft_seen *mac_pt_trust_place(struct onrp_mac *mac, uint32_t long_id);
/* The candidate to take: the best (its index, -1 none), or — cost says
 * nothing about FTs it does not know after two without a valid answer —
 * one drawn from those of its class (mac_pt_class()). */
int mac_pt_trust_draw(const struct onrp_mac *mac, int best);
/* It gave no valid answer: behind the others for so long, no backup. */
void mac_pt_trust_doubt(struct onrp_mac *mac, uint32_t long_id, uint32_t secs);
/* FT selection starts again: was the FT it leaves one it asked in vain? */
void mac_pt_trust_left(struct onrp_mac *mac);
/* The FT it follows accepted it. */
void mac_pt_trust_took(struct onrp_mac *mac);
/* Its keys changed: who did not answer may now. */
void mac_pt_trust_reset(struct onrp_mac *mac);

/* pt_select.c: what decides before the cost — how much the node knows of
 * it, room (A1), the quality level (5.1.4); lower first. */
unsigned int mac_pt_class(const struct onrp_mac *mac, const struct onrp_mac_ft_seen *c);

/* ---- pt_look.c, pt_look_eval.c ----------------------------------------------- */

/* PT of a router looks around for a better parent (pt_look.c,
 * pt_look_eval.c, -4 5.7). Its windows: MAC_H_PT_RX with
 * MAC_LOOK_SEQ in the sequence. Tick and wake from the PT's timer; a
 * window's events; stopped (a search, its association or its cell went);
 * a look's end; a measuring window: open, a beacon of the target heard,
 * its end. */
#define MAC_LOOK_SEQ 0x800000U
bool mac_pt_look_may(const struct onrp_mac *mac);
/* A look or a measurement runs: its FT's re-scan waits (all its frames
 * would meet the claims). */
bool mac_pt_look_busy(const struct onrp_mac *mac);
uint64_t mac_pt_look_spacing(const struct onrp_mac *mac);
bool mac_pt_look_open(struct onrp_mac *mac, uint64_t s, uint64_t e);
void mac_pt_look_tick(struct onrp_mac *mac, uint64_t now);
void mac_pt_look_on_evt(struct onrp_mac *mac, const struct onrp_phy_evt *evt);
void mac_pt_look_stop(struct onrp_mac *mac);
void mac_pt_look_judge(struct onrp_mac *mac, uint64_t now);
void mac_pt_look_measure(struct onrp_mac *mac, uint64_t now);
void mac_pt_look_heard(struct onrp_mac *mac);
void mac_pt_look_measured(struct onrp_mac *mac, uint64_t now);

/* ---- pt_cheaper.c ----------------------------------------------------------- */

/* A look ended: who it did not hear; heard cheaper than the parent, true:
 * for mesh.move_after_s by now; not cheaper (0: none of them, a new
 * parent). */
void mac_pt_cheaper_looked(struct onrp_mac *mac);
bool mac_pt_cheaper_long(struct onrp_mac *mac, const struct onrp_mac_ft_seen *c);
void mac_pt_cheaper_not(struct onrp_mac *mac, uint32_t long_id);

/* ---- pt_try.c --------------------------------------------------------------- */

/* Ask look.tgt, its beacon just heard, beside the association; the
 * deadlines of that and of the release after it (the PT's timer); a
 * request left unanswered; what came in a request's answer window; given
 * up without a verdict (the association went); the old parent has its
 * release. */
void mac_pt_try_start(struct onrp_mac *mac, uint64_t now);
void mac_pt_try_tick(struct onrp_mac *mac, uint64_t now);
void mac_pt_try_noresp(struct onrp_mac *mac, uint64_t now);
void mac_pt_try_rx(struct onrp_mac *mac, const struct onrp_phy_rx_info *rx);
void mac_pt_try_stop(struct onrp_mac *mac);
void mac_pt_try_released(struct onrp_mac *mac, uint64_t now);
/* The counter of the requests to look.tgt (S1). */
struct onrp_sec_tx_ctr *mac_pt_try_tx(struct onrp_mac *mac);

/* The request goes beside the association it has (a move tried, a change
 * of operating mode): that one's state stays. */
bool mac_pt_beside(const struct onrp_mac *mac);
/* The try's time meets [lo, hi): LBT, the request, its answer window — an
 * occurrence of its slot there is skipped (pt_data.c). */
bool mac_pt_try_meets(const struct onrp_mac *mac, uint64_t lo, uint64_t hi);

/* ---- pt_ra_ft.c ------------------------------------------------------------- */

/* The FT random access goes to: the one it follows, or the one it tries,
 * then on that one's grid. Its Cluster Beacon period in frames; frame f's
 * start, the frame of t; its channel at t; its HARQ feedback delay; its
 * last Cluster Beacon. */
const struct onrp_mac_ft_seen *mac_pt_ra_ft(const struct onrp_mac *mac);
uint32_t mac_pt_ra_period(const struct onrp_mac *mac);
uint64_t mac_pt_ra_frame_start(const struct onrp_mac *mac, uint32_t f);
uint32_t mac_pt_ra_frame_of(const struct onrp_mac *mac, uint64_t t);
uint16_t mac_pt_ra_carrier(const struct onrp_mac *mac, uint64_t t);
uint8_t mac_pt_ra_delay(const struct onrp_mac *mac);
uint64_t mac_pt_ra_cb(const struct onrp_mac *mac);

#endif /* ONRP_MAC_PARENT_PRIV_H_ */
