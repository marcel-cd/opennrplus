// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * Internals of the MAC core for random access, association and the
 * allocation, shared by their files. Not an API.
 *
 *   airtime.c     the airtime profile of a link
 *   fmap.c        frame map: blocks, beacon area, door, response block
 *   alloc.c       allocation arithmetic: occurrences, clashes, the IE
 *   updu.c        unicast PDUs of association signalling: build, seal, open
 *   ft_work.c     FT: frame-by-frame work (beacon, door, scan), timer
 *   ft_lms.c      FT: last-minute scan (5.1.3), busy subslots
 *   ft_utx.c      FT: door RX, unicast TX slots (responses, releases)
 *   ft_child.c    FT: child table, allocation positions
 *   ft_assoc.c    FT: Association Request -> Response (5.8.5)
 *   pt_ra.c       PT: random access (5.3): backoff, LBT, window, CW
 *   pt_ra_plan.c  PT: the door, start positions, fit, the window's place
 *   pt_assoc.c    PT: association requests (5.8.4), release (5.8.6)
 *   pt_resp.c     PT: the FT's responses and releases (5.8.5, 5.8.6)
 *   pt_noresp.c   PT: requests nobody answers, an FT it cannot ask
 *   pt_listen.c   PT: the association's tick (rejectTime, data), the timer
 *   assoc_api.c   the public calls (keys, release, children, status)
 */

#ifndef ONRP_MAC_ASSOC_PRIV_H_
#define ONRP_MAC_ASSOC_PRIV_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <onrp/mac/pdu.h>

#include "core_priv.h"

/* STF + GI at μ = 1: 14/9 + 4/9 symbol = 2 symbols (TS 103 636-3 5.1,
 * 5.2.1, 6.3.6: 7 repetitions of a quarter symbol for the STF). The unit
 * of the RA start positions and MINIMUM_LBT_PERIOD (TS 103 636-4 5.3.1,
 * 7.2). */
#define MAC_STF_GI_TICKS    (2U * ONRP_PHY_SYMBOL_TICKS)
/* RX windows open this early / stay this much longer for clock error
 * (mac_consts.h). */
#define MAC_RX_GUARD_TICKS  ((uint32_t)ONRP_PHY_US_TO_TICKS(MAC_RX_GUARD_US))

/* RESP: an RA response; DATA: data off the allocation. */
enum mac_utx_kind { MAC_UTX_RESP = 1, MAC_UTX_RELEASE = 2, MAC_UTX_DATA = 3 };
enum mac_ra_job { MAC_RA_NONE = 0, MAC_RA_REQUEST = 1, MAC_RA_RELEASE = 2, MAC_RA_DATA = 3 };

/* ---- airtime.c ---------------------------------------------------------------- */

/* FT: the profile for `who` and what it gives the link, checked. */
void mac_airtime_link(const struct onrp_mac *mac, const struct onrp_airtime_who *who,
		      const struct onrp_airtime_profile **pol, struct onrp_airtime_link *lk);
bool mac_airtime_same(const struct onrp_airtime_link *a, const struct onrp_airtime_link *b);
/* PT: its link from an accepted Association Response, into mac->pt->lk. */
void mac_pt_link_take(struct onrp_mac *mac, const struct onrp_mac_pt_answer *u);

/* ---- fmap.c ------------------------------------------------------------------- */

/* The frame map from the radio (D, gap) and the configuration. */
void mac_fmap_build(const struct onrp_mac *mac, struct onrp_mac_fmap_info *fm);
uint8_t mac_fmap_ul(const struct onrp_mac_fmap_info *fm, uint8_t blk);
uint8_t mac_fmap_dl(const struct onrp_mac_fmap_info *fm, uint8_t blk);
/* Bit s set for the UL and DL subslots of block blk. */
uint64_t mac_fmap_mask(const struct onrp_mac_fmap_info *fm, uint8_t blk);
/* The block overlaps the beacon area / the door area or is the response
 * block (not usable in beacon / door frames). */
bool mac_fmap_hits_beacon(const struct onrp_mac_fmap_info *fm, uint8_t blk);
bool mac_fmap_hits_door(const struct onrp_mac_fmap_info *fm, uint8_t blk);
/* Subslots of block blk of the FT's own grid, guard included. */
uint64_t mac_fmap_span(const struct onrp_mac_fmap_info *fm, uint8_t blk);
/* The subslots of a door frame the door needs: its area with the guard
 * after it, the response block. */
uint64_t mac_fmap_door_mask(const struct onrp_mac_fmap_info *fm);
/* The grid of a part length: block to block, blocks per frame. */
uint8_t mac_fmap_pitch(const struct onrp_mac_fmap_info *fm, uint8_t part);
uint8_t mac_fmap_blocks(const struct onrp_mac_fmap_info *fm, uint8_t part);
/* An allocation's place on its grid: UL / DL start, its UL and DL
 * subslots, all its subslots (guard included), and the beacon area /
 * the door area or response block it overlaps. */
uint8_t mac_alloc_ul(const struct onrp_mac_fmap_info *fm, const struct onrp_mac_alloc *a);
uint8_t mac_alloc_dl(const struct onrp_mac_fmap_info *fm, const struct onrp_mac_alloc *a);
uint64_t mac_alloc_mask(const struct onrp_mac_fmap_info *fm, const struct onrp_mac_alloc *a);
uint64_t mac_alloc_span(const struct onrp_mac_fmap_info *fm, const struct onrp_mac_alloc *a);
bool mac_alloc_hits_beacon(const struct onrp_mac_fmap_info *fm, const struct onrp_mac_alloc *a);
bool mac_alloc_hits_door(const struct onrp_mac_fmap_info *fm, const struct onrp_mac_alloc *a);

/* ---- alloc.c ------------------------------------------------------------------- */

uint32_t mac_gcd(uint32_t a, uint32_t b);
/* a has an occurrence in a frame f with f mod period == phase. */
bool mac_alloc_meets(const struct onrp_mac_alloc *a, uint32_t phase, uint32_t period);
/* a and b use common subslots in a common frame. */
bool mac_alloc_clash(const struct onrp_mac_fmap_info *fm, const struct onrp_mac_alloc *a,
		     const struct onrp_mac_alloc *b);
/* First occurrence at or after frame f; f itself if a has one there. */
uint32_t mac_alloc_next(const struct onrp_mac_alloc *a, uint32_t f);
bool mac_alloc_in(const struct onrp_mac_alloc *a, uint32_t f);
/* Listen occurrence (every listen_every-th from the first, impl.). */
bool mac_alloc_listen(const struct onrp_mac_alloc *a, uint32_t f);
uint32_t mac_alloc_hash(uint32_t long_id);
/* The Resource Allocation IE (6.4.3.3) for a, first occurrence = SFN. */
void mac_alloc_ie(const struct onrp_mac_alloc *a, const struct onrp_mac_fmap_info *fm,
		  struct onrp_mac_ie_val *v);

/* ---- updu.c: a received unicast PDU of association signalling, opened ----------- */
struct mac_updu {
	struct onrp_mac_hdr hdr;
	bool secured;          /* MIC verified (5.9.1.2) */
	uint32_t hpc;          /* its One time HPC (Security Info IE) */
	bool has_req, has_resp, has_rel, has_cap, has_ctrl, has_alloc, has_token, has_airtime;
	bool has_ask;
	struct onrp_mac_assoc_req req;
	struct onrp_mac_assoc_resp resp;
	struct onrp_mac_assoc_release rel;
	struct onrp_mac_rd_cap cap;
	struct onrp_mac_assoc_ctrl ctrl;
	struct onrp_mac_res_alloc alloc;
	struct onrp_mac_airtime_ie airtime; /* the FT's link for the PT */
	struct onrp_mac_ask_ie ask; /* "route for me" */
	uint32_t token;        /* Access Token IE */
	uint8_t buf[ONRP_PHY_RX_MAX_LEN]; /* the PDU, deciphered in place */
};

/* This RD uses MAC security mode 1 (security.mode 1; not a pledge PT). */
bool mac_sec_on(const struct onrp_mac *mac);
/* FT: the link to child c does — not a pledge's join link. */
bool mac_link_sec(const struct onrp_mac *mac, const struct onrp_mac_child *c);
/* FT: a place for the plain request of child c (NULL: a new one), J1 — the
 * oldest pledge may be released for it, so ask last. false: refuse, *timer
 * (a Reject Timer code) lowered to when a place opens (ft_pledge.c). */
bool mac_ft_pledge_room(struct onrp_mac *mac, const struct onrp_mac_child *c, uint8_t *timer);
/* FT: release child c in its next listen occurrence (5.8.6). */
void mac_ft_release_start(struct onrp_mac *mac, struct onrp_mac_child *c, uint8_t cause);
/* Unicast header to rx_long with sn (ONRP_MAC_LONG_ID_BROADCAST: the RD
 * Broadcasting header); with sec the Security Info IE (One time HPC =
 * hpc) right after it (5.9.1.3, S1). */
int mac_updu_begin(const struct onrp_mac *mac, struct onrp_mac_pdu_builder *b, uint8_t *buf,
		   size_t cap, uint32_t rx_long, uint16_t sn, uint32_t hpc, bool sec);
/* Finish: pad to the transport block at radio.mcs (tb.c), with sec
 * append the MIC and cipher (5.9.1.2/3). Returns the length (= the TBS)
 * or a negative errno; -EMSGSIZE above ONRP_MAC_PDU_MAX before padding. */
int mac_updu_end(const struct onrp_mac *mac, struct onrp_mac_pdu_builder *b, uint32_t rx_long,
		 uint16_t sn, uint32_t hpc, bool sec);
/* Open a received PDU (a copy in u->buf; len: the whole transport
 * block, the MIC its last 5 octets) and collect its IEs. -ENOMSG:
 * not a unicast to us; -EACCES: no keys, or plain although security is
 * required (the IEs are still collected, u->secured false); -EBADMSG:
 * MIC wrong (5.9.1.2: discard). */
int mac_updu_open(const struct onrp_mac *mac, const uint8_t *pdu, size_t len,
		  struct mac_updu *u);
/* The same for an RD Broadcast (6.3.3.4) of anyone: hdr.rx_addr is then
 * the broadcast address. */
int mac_bpdu_open(const struct onrp_mac *mac, const uint8_t *pdu, size_t len,
		  struct mac_updu *u);
/* RD Capability IE (6.4.3.5) of this radio, Release 2 (A.2.0). */
void mac_rd_cap_fill(const struct onrp_mac *mac, struct onrp_mac_ie_val *v);
/* An Association Release PDU (6.4.2.6) to rx_long, sealed or plain. */
int mac_release_build(const struct onrp_mac *mac, struct onrp_sec_tx_ctr *tx, uint32_t rx_long,
		      uint8_t cause, bool sec, uint8_t *buf, size_t cap);
void mac_assoc_indicate(const struct onrp_mac *mac, const struct onrp_mac_assoc_ind *a);

/* ---- ft_work.c, ft_lms.c, ft_utx.c ------------------------------------------------- */

void mac_ft_work_begin(struct onrp_mac *mac);
void mac_ft_arm(struct onrp_mac *mac);
void mac_ft_on_timer(struct onrp_mac *mac);
bool mac_ft_door_frame(const struct onrp_mac *mac, uint32_t f);
/* FT frame of time t (the one containing it). */
uint32_t mac_ft_frame_of(const struct onrp_mac *mac, uint64_t t);
/* At a timer, before it reads a frame number: the count taken back long
 * before it wraps (frames.c). */
void mac_ft_frames_back(struct onrp_mac *mac, uint64_t now);

void mac_ft_lms_measure(struct onrp_mac *mac, uint64_t start, uint32_t frame);
void mac_ft_lms_on_evt(struct onrp_mac *mac, const struct onrp_phy_evt *evt);
uint32_t mac_ft_lms_next(const struct onrp_mac *mac, uint32_t after);
void mac_ft_lms_recheck(struct onrp_mac *mac); /* a new slot: the next one off it */
/* Frame f can be measured whole (no beacon in it or the next, no door, no
 * PT time of a router); strict: nor a child's occurrence. */
bool mac_ft_lms_frame(const struct onrp_mac *mac, uint32_t f, bool strict);
/* None of the subslots in mask measured busy (5.1.2 step 8). */
bool mac_ft_lms_free(const struct onrp_mac *mac, uint64_t mask);
/* The door the next Cluster Beacon announces: the longest run of the
 * door area without busy subslots (len 0: none). */
void mac_ft_door_announce(struct onrp_mac *mac, uint8_t *start, uint8_t *len);

void mac_ft_door_open(struct onrp_mac *mac, uint32_t f);
void mac_ft_door_on_evt(struct onrp_mac *mac, const struct onrp_phy_evt *evt);
/* A block free for an FT TX of `subslots` starting in [from, until]. */
bool mac_ft_utx_slot(struct onrp_mac *mac, uint64_t from, uint64_t until, uint8_t subslots,
		     uint32_t *frame, uint8_t *blk);
/* Hand a unicast PDU to the PHY at subslot `ss` of frame f. */
int mac_ft_utx_send(struct onrp_mac *mac, uint8_t kind, uint32_t peer, uint16_t peer_short,
		    const uint8_t *pdu, uint16_t len, uint8_t mcs, uint32_t f, uint8_t blk,
		    uint8_t ss);
void mac_ft_utx_on_evt(struct onrp_mac *mac, const struct onrp_phy_evt *evt);
/* Pending releases whose occurrence is frame f: send them. */
void mac_ft_release_due(struct onrp_mac *mac, uint32_t f);
uint32_t mac_ft_release_next(const struct onrp_mac *mac);

/* ---- ft_child.c, ft_assoc.c ---------------------------------------------------------- */

struct onrp_mac_child *mac_ft_child_find(struct onrp_mac *mac, uint32_t long_id);
struct onrp_mac_child *mac_ft_child_by_short(struct onrp_mac *mac, uint16_t short_id);
struct onrp_mac_child *mac_ft_child_new(struct onrp_mac *mac);
void mac_ft_child_free(struct onrp_mac *mac, struct onrp_mac_child *c);
int mac_ft_child_count(const struct onrp_mac *mac);
/* The children it takes: assoc.max_children, at most its table
 * (ONRP_MAC_CHILD_MAX). */
unsigned int mac_ft_children_max(const struct onrp_mac *mac);
/* assoc.max_children lowered below what is there (C2: a setting applies
 * at once): the children too many are released (5.8.6, "no hardware
 * resources"), the ones heard weakest first — a router serves them best —
 * and never a router. A released one asks again and is refused: it goes
 * to a router, or asks a member to become one. */
void mac_ft_child_limit(struct onrp_mac *mac);
/* A child's block occurs in frame f. */
bool mac_ft_block_used(const struct onrp_mac *mac, uint32_t f, uint8_t blk);
/* ... on any of the subslots in span. */
bool mac_ft_span_used(const struct onrp_mac *mac, uint32_t f, uint64_t span);
struct mac_frames; /* mesh_priv.h */
/* An allocation for a child's link lk (the grid of its length):
 * hash(Long RD ID ^ salt) over the positions (salt 0; a move: a
 * random one, rule N1), next free on a clash; first occurrence after
 * `after`. -ENOSPC if none; -ENOENT: Repetition 0, no allocation (random
 * access only). `self` is skipped in the clash check. */
int mac_ft_alloc_pick(const struct onrp_mac *mac, uint32_t long_id,
		      const struct onrp_airtime_link *lk, uint32_t after,
		      const struct onrp_mac_child *self, const struct mac_frames *avoid,
		      uint32_t salt, struct onrp_mac_alloc *out);
void mac_ft_assoc_on_rx(struct onrp_mac *mac, const struct onrp_phy_rx_info *rx);
void mac_ft_child_info(const struct onrp_mac *mac, const struct onrp_mac_child *c,
		       struct onrp_mac_child_info *out);

/* ---- pt_ra.c, pt_assoc.c ------------------------------------------------------------- */

/* A beacon of our FT: keep its RACH IE, Beacon Nonce, HARQ delay. */
void mac_pt_ra_beacon(struct onrp_mac *mac, const struct mac_beacon *b, uint32_t frame);
/* Send ra.pdu (job) by random access: plan its start position. */
void mac_pt_ra_begin(struct onrp_mac *mac, uint8_t job, uint64_t now);
void mac_pt_ra_stop(struct onrp_mac *mac);
void mac_pt_ra_tick(struct onrp_mac *mac, uint64_t now);
void mac_pt_ra_on_evt(struct onrp_mac *mac, const struct onrp_phy_evt *evt);
/* pt_ra_plan.c: choose the start position (ra.tx_time, ra.wake; wake 0
 * = no usable door, waits for the next RACH IE); the response window. */
void mac_pt_ra_plan(struct onrp_mac *mac, uint64_t now);
uint64_t mac_pt_ra_window_open(const struct onrp_mac *mac, uint32_t f, uint64_t t);
uint64_t mac_pt_ra_window_len(const struct onrp_mac *mac);
/* The CW / response outcome (5.3.4). */
void mac_pt_ra_answered(struct onrp_mac *mac);
void mac_pt_assoc_tick(struct onrp_mac *mac, uint64_t now);
/* Synced (again) or a Cluster Beacon tracked: associate if due. */
void mac_pt_assoc_synced(struct onrp_mac *mac, uint64_t now);
/* Sync lost: the association goes with it (local release, 5.8.6). */
void mac_pt_assoc_lost(struct onrp_mac *mac);
/* Our RA job went out (request: window open; release: done) / no answer
 * (pt_noresp.c: again, or given up); a request; the FT it follows cannot
 * be asked for too long: searches again (true); it would ask, with a
 * door and a Beacon Nonce (not switched off, keys, its cell on a
 * channel). */
void mac_pt_assoc_sent(struct onrp_mac *mac, uint8_t job);
void mac_pt_assoc_noresp(struct onrp_mac *mac, uint64_t now);
bool mac_pt_assoc_mute(struct onrp_mac *mac, uint64_t now);
bool mac_pt_assoc_wants(const struct onrp_mac *mac);
void mac_pt_assoc_start(struct onrp_mac *mac, uint64_t now);
void mac_pt_assoc_state(struct onrp_mac *mac, uint8_t st);
/* (Re)build the Association Request in ra.pdu: next SN / HPC of the
 * link, the latest Beacon Nonce. */
int mac_pt_assoc_request(struct onrp_mac *mac);
/* Send an Association Release by random access (5.8.6). */
void mac_pt_assoc_release(struct onrp_mac *mac, uint64_t now);
/* The association ends: listening stops, ONRP_MAC_IND_ASSOC `event` if
 * it was up. */
void mac_pt_assoc_drop(struct onrp_mac *mac, uint8_t event, uint8_t cause, bool by_peer);
/* No request for `secs` (rejectTime, 5.8.5); and when that is over. */
void mac_pt_assoc_hold(struct onrp_mac *mac, uint16_t secs, uint64_t now);
void mac_pt_assoc_hold_over(struct onrp_mac *mac, uint64_t now);
/* A PDU for us in the RA response window (in_window) or an older one's. */
void mac_pt_assoc_on_rx(struct onrp_mac *mac, const struct onrp_phy_rx_info *rx, bool in_window);
/* What a response gives, and an accepted one taken as the association
 * with the FT it follows (pt_resp.c). */
struct onrp_mac_pt_answer mac_pt_answer(const struct mac_updu *u, const struct onrp_phy_rx_info *rx);
void mac_pt_assoc_accepted(struct onrp_mac *mac, const struct onrp_mac_pt_answer *u, uint64_t now);
/* Re-arm the PT's timer for the earliest of its deadlines. */
void mac_pt_timer_arm(struct onrp_mac *mac);
void mac_pt_alloc_info(const struct onrp_mac *mac, struct onrp_mac_alloc_info *out);

/* ---- assoc_api.c, status_assoc.c ------------------------------------------------------- */

void mac_status_assoc(const struct onrp_mac *mac, struct onrp_mac_status *st);
/* snprintf at buf + at (clipped to cap); returns what it would write. */
size_t mac_fmt(char *buf, size_t cap, size_t at, const char *fmt, ...)
#if defined(__GNUC__)
	__attribute__((format(printf, 4, 5)))
#endif
	;
int mac_status_assoc_format(const struct onrp_mac_status *st, char *buf, size_t cap);
int mac_assoc_ind_format(const struct onrp_mac_assoc_ind *a, char *buf, size_t cap);

/* FT: what an Association Request gets (ft_assoc.c). */
struct mac_ft_verdict {
	bool ok;
	bool sec;       /* answer sealed (the request was) */
	uint8_t cause;
	uint8_t timer;  /* Reject Timer code */
	/* Its airtime profile and what that gives the link. */
	const struct onrp_airtime_profile *pol;
	struct onrp_airtime_link lk;
	struct onrp_mac_alloc alloc;
	uint32_t cb_phase, cb_period, cb_n; /* a router child's beacon frames (mac_frames) */
};

/* Its Association Response PDU (ft_assoc_pdu.c): length, or < 0. */
int mac_ft_assoc_resp_build(struct onrp_mac *mac, const struct mac_updu *u,
			    const struct mac_ft_verdict *vd, struct onrp_sec_tx_ctr *tx,
			    uint8_t *buf, size_t cap);
/* An Association Release from a child (5.8.6; ft_child.c). */
void mac_ft_child_release_rx(struct onrp_mac *mac, const struct mac_updu *u);

#include "mesh_priv.h"

#endif /* ONRP_MAC_ASSOC_PRIV_H_ */
