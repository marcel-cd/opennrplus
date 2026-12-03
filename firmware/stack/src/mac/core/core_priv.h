// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * Internals of the MAC core, shared by its files. Not an API.
 *
 *   core.c        instance, upper-layer requests, input dispatch, timing
 *   status.c      status, state names, log lines of indications
 *   chan.c        candidate channels, scan classification and choice
 *   ft.c          FT: frame grid, beacon schedule, TX
 *   ft_scan.c     FT: the background scan (RSSI-1 per channel), its result
 *   ft_beacon.c   FT: Network / Cluster Beacon PDUs
 *   beacon_rx.c   decoding received MAC PDUs and beacons
 *   pt.c          PT: search, events, the timer
 *   pt_cb.c       PT: Cluster Beacon windows while synced, sync lost
 *   pt_select.c   PT: FTs seen, the choice (A1)
 *   pt_grid.c     PT: the FT's frame grid (anchor, drift, prediction)
 *   tb.c          every PDU sent fills its transport block (padding)
 * Association, random access, frame map (4.2e): assoc_priv.h; data on
 * the allocation (4.2f): data_priv.h.
 */

#ifndef ONRP_MAC_CORE_PRIV_H_
#define ONRP_MAC_CORE_PRIV_H_

#include <stddef.h>
#include <stdint.h>

#include "mac_consts.h"

#include <onrp/mac/core.h>
#include <onrp/mac/ie.h>
#include <onrp/mac/msg.h>
#include <onrp/mac/pdu.h>

/* ---- Operation handles: kind(4) | generation(4) | sequence(24) ------------- */

enum mac_handle_kind {
	MAC_H_FT_TX = 1,     /* beacon */
	MAC_H_PT_RX = 2,     /* search, Cluster Beacon windows */
	MAC_H_FT_SCAN = 3,   /* background scan */
	MAC_H_FT_DOOR = 4,   /* RX of the door */
	MAC_H_FT_LMS = 5,    /* last-minute scan */
	MAC_H_FT_UTX = 6,    /* unicast TX: response, release (seq: counter << 1 | slot) */
	MAC_H_PT_RA = 7,     /* random access TX */
	MAC_H_PT_RESP = 8,   /* RA response window */
	MAC_H_PT_DL = 9,     /* DL window of an occurrence (answer, listen) */
	MAC_H_PT_UL = 10,    /* UL of an occurrence */
	MAC_H_FT_UL = 11,    /* UL window of a child's occurrence (seq: counter << 5 | child) */
	MAC_H_FT_RESP = 12,  /* HARQ response (seq: counter << 6 | child << 1 | buffer) */
	MAC_H_FT_DLO = 13,   /* DL occurrence TX (seq: counter << 5 | child) */
	MAC_H_PT_LIS = 14,   /* always listening: the RX between operations (4.7) */
};

#define MAC_HANDLE(mac, kind, seq)                                                 \
	(((uint32_t)(kind) << 28) | ((uint32_t)((mac)->gen & 0xFU) << 24) |          \
	 ((uint32_t)(seq) & 0xFFFFFFU))
#define MAC_H_KIND(h) ((h) >> 28)
#define MAC_H_GEN(h)  (((h) >> 24) & 0xFU)
#define MAC_H_SEQ(h)  ((h) & 0xFFFFFFU)

/* A Cluster Beacon window stays open past STF + guard until the longest
 * beacon has arrived completely: a packet still arriving when an RX
 * operation ends is lost (4.2d bench test). Beacons take at most 2 slots
 * (the beacon area, doc/stack/mac.md), plus one subslot of margin. */
#define MAC_CB_TAIL_TICKS (5U * ONRP_PHY_SUBSLOT_TICKS)


/* ---- core.c ------------------------------------------------------------------ */

void mac_log(const struct onrp_mac *mac, enum onrp_mac_log_level lvl, const char *fmt, ...)
#if defined(__GNUC__)
	__attribute__((format(printf, 3, 4)))
#endif
	;
void mac_indicate(const struct onrp_mac *mac, const struct onrp_mac_ind *ind);
/* The input stands for time t: true if t has come (within the shell's
 * margin, so a timer firing a little early still counts). 0 = never. */
bool mac_due(const struct onrp_mac *mac, uint64_t t, uint64_t now);

/* Earliest start of an `op` scheduled now (stack time `now`): the
 * radio's lead or gap in its current profile, whichever is longer, plus
 * the shell's margin. */
uint64_t mac_earliest(const struct onrp_mac *mac, uint64_t now, enum onrp_phy_op op);
/* How far ahead of an operation the core wakes up to schedule it. */
uint64_t mac_wake_ahead(const struct onrp_mac *mac, enum onrp_phy_op op);
uint64_t mac_now(const struct onrp_mac *mac);

/* ---- tb.c ---------------------------------------------------------------------- */

/* Fill the PDU in b to its transport block at `mcs` (TS 103 636-4 5.6,
 * 6.4.3.8): a Padding IE so that its length + `tail` (the MIC still to
 * come when it is sealed, else 0) is the TBS of the packet length it
 * needs. Returns that packet length in subslots, or a negative errno
 * (-EMSGSIZE: no packet holds it, -ENOBUFS: no room in b). */
int mac_tb_fill(struct onrp_mac_pdu_builder *b, uint8_t mcs, size_t tail);
/* The same to the TBS of `subslots` (data on the allocation fills its
 * part, impl.: the answer then always lands in the DL part); -EMSGSIZE
 * if it does not fit. */
int mac_tb_fill_to(struct onrp_mac_pdu_builder *b, uint8_t mcs, size_t tail, uint8_t subslots);

/* ---- chan.c ------------------------------------------------------------------- */

/* Candidate channels: band 1 from the radio's capabilities, every second
 * carrier from its lowest (TS 103 636-2 5.4: no overlap), starting
 * at index `first` (rotation). Without band information: `fallback`.
 * Returns the count. */
int mac_chan_candidates(const struct onrp_phy_caps *caps, uint16_t fallback, uint32_t first,
			uint16_t *out, int max);
/* RSSI_THRESHOLD_MAX for a carrier (TS 103 636-4 7.2, band 1). */
int8_t mac_chan_thr_max(const struct onrp_phy_caps *caps, uint16_t carrier);
/* Classify RSSI-1 values into free / possible / busy (5.1.2 step 3). */
void mac_chan_classify(struct onrp_mac_chan *ch, const int8_t *v, int n, int8_t thr_max);
/* The channel to pick (5.1.2 step 5), or -1 if none was measured. */
int mac_chan_select(const struct onrp_mac_chan *ch, int n);
/* a is better than b by the counts of 5.1.2 step 5 alone (all free, then
 * fewer busy, then fewer possible); the level that breaks a tie in
 * mac_chan_select() does not count. */
bool mac_chan_better(const struct onrp_mac_chan *a, const struct onrp_mac_chan *b);

/* ---- ft.c, ft_scan.c, ft_beacon.c ------------------------------------------------- */

void mac_ft_start(struct onrp_mac *mac, uint64_t now);
/* The next beacon: its frame and kind; and sending it (ft.c). */
uint32_t mac_ft_beacon_next(const struct onrp_mac *mac, uint8_t *kind);
/* Send the next beacon if its frame is at most `upto` (skips late ones). */
void mac_ft_beacon_due(struct onrp_mac *mac, uint64_t now, uint32_t upto);
/* Frame f carries a beacon (scheduled, or a repetition of one). */
bool mac_ft_beacon_in(const struct onrp_mac *mac, uint32_t f);
/* The channel is known: set up the grid, start beaconing. */
void mac_ft_begin(struct onrp_mac *mac, uint64_t now);
/* ONRP_MAC_IND_CHANNEL for mac->ft.carrier (ch: its scan result). */
void mac_ft_channel_indicate(struct onrp_mac *mac, const struct onrp_mac_chan *ch);
void mac_ft_on_evt(struct onrp_mac *mac, const struct onrp_phy_evt *evt);
/* The scan chose `ix` of mac->ft.chan (initial scan: start beaconing). */
void mac_ft_scan_done(struct onrp_mac *mac, int ix, uint64_t now);
uint64_t mac_ft_frame_time(const struct onrp_mac *mac, uint32_t frame);
/* First frame starting at or after `t` in which a one-frame measurement
 * touches no own operation: no beacon in it or the next one, no door,
 * no last-minute scan (ft_work.c). */
uint32_t mac_ft_quiet_frame(const struct onrp_mac *mac, uint64_t t);

/* A router's FT (ft_follow.c, rule T3): its PT is ready (associated, a
 * slot, a grid with a rate); how long to wait before asking again; its
 * beacons' phase after the parent's (frames); the plan — frame 0 (no
 * frame starting before `from`), reservations, Network Beacons, door —
 * 0 or -ENOSPC (no plan fits the slot: a leaf); the clock and route
 * renewed after every frame's work. */
bool mac_ft_follow_ready(const struct onrp_mac *mac);
uint64_t mac_ft_follow_wait(void);
uint32_t mac_ft_follow_phase(const struct onrp_mac *mac);
int mac_ft_follow_begin(struct onrp_mac *mac, uint64_t from);
void mac_ft_follow_tick(struct onrp_mac *mac, uint64_t now);
/* ft_resv.c: the PT's times in the cell's frames — the slot, the
 * parent's Cluster Beacon window (parent period cp); some frame
 * ≡ phase (mod period) has a reserved subslot in mask. */
struct onrp_mac_ft_resv mac_ft_resv_slot(const struct onrp_mac *mac);
struct onrp_mac_ft_resv mac_ft_resv_beacon(const struct onrp_mac *mac, uint32_t cp);
bool mac_ft_resv_meets(const struct onrp_mac *mac, uint32_t phase, uint32_t period, uint64_t mask);
/* The PT's slot meets `mask` of frame f / clashes with an allocation. */
bool mac_ft_resv_hit(const struct onrp_mac *mac, uint32_t f, uint64_t mask);
/* The first last-minute scan k frames before frame 0: 2, a router's the
 * first such frame its PT does not use. */
uint32_t mac_ft_follow_pre_lms(const struct onrp_mac *mac);
bool mac_ft_resv_clash(const struct onrp_mac *mac, const struct onrp_mac_alloc *a);

void mac_ft_scan_start(struct onrp_mac *mac, uint64_t now, bool rescan);
void mac_ft_scan_on_evt(struct onrp_mac *mac, const struct onrp_phy_evt *evt);

/* The beacon of `kind` for `frame` into buf, with Beacon Nonce `nonce`.
 * Returns the length or a negative errno. */
int mac_ft_beacon_build(const struct onrp_mac *mac, uint8_t kind, uint32_t frame,
			uint32_t nonce, uint8_t *buf, size_t cap);

/* ---- beacon_rx.c -------------------------------------------------------------- */

/* A decoded beacon PDU (cl. 5.8.2): message and the IEs we read. */
struct mac_beacon {
	uint8_t kind;          /* enum onrp_mac_beacon_kind; 0 = not a beacon of ours */
	uint32_t ft_long_id;
	struct onrp_mac_network_beacon nb;
	struct onrp_mac_cluster_beacon cb;
	bool has_rach;
	struct onrp_mac_rach rach;
	bool has_route;
	struct onrp_mac_route_info route;
	bool has_token;
	uint32_t nonce;
	bool has_cap;
	struct onrp_mac_rd_cap_short cap;
	bool joining;          /* a Joining Information IE with the CoJP endpoint (4.9) */
	uint32_t network_id;   /* set by the caller: Beacon header + PLCF (4.2.3.1) */
};

/* Decode a received MAC PDU: the header into *hdr (0 or a negative
 * errno); if it is a plain-text beacon of Network ID `network_id` (any:
 * of every network, a pledge's search, 5.2c), its content into *b
 * (b->kind != 0). */
int mac_rx_decode(const uint8_t *pdu, size_t len, uint32_t network_id, bool any,
		  struct onrp_mac_hdr *hdr, struct mac_beacon *b);

/* ONRP_MAC_IND_BEACON for a beacon of our network. */
void mac_beacon_indicate(struct onrp_mac *mac, const struct mac_beacon *b,
			 const struct onrp_phy_rx_info *rx, uint16_t carrier);

/* ---- ft_join.c (4.9) ---------------------------------------------------------- */

/* FT: joining open now (closes it, logged, once its time is up). */
bool mac_ft_join_on(struct onrp_mac *mac, uint64_t now);
/* The Joining Information IE of its beacons: the CoJP endpoint. */
void mac_ft_joining_ie(struct onrp_mac_ie_val *v);
/* A Joining Information IE that lists the CoJP endpoint (a pledge takes
 * only such FTs, TS 103 874-2 7.2.1.4). */
bool mac_joining_cojp(const struct onrp_mac_joining_info *ji);

/* ---- pt.c, pt_select.c, pt_grid.c ---------------------------------------------- */

void mac_pt_start(struct onrp_mac *mac, uint64_t now);
/* Back to the FT search (5.1.4): sync lost, RACH failure, bad nonce. */
void mac_pt_search(struct onrp_mac *mac, uint64_t now);
void mac_pt_on_timer(struct onrp_mac *mac);
/* The Cluster Beacon window the PT will open next: [*lo, *hi] in our
 * time, with the radio's gap on both sides; false if none is planned. */
bool mac_pt_cb_window(const struct onrp_mac *mac, uint64_t *lo, uint64_t *hi);
void mac_pt_on_evt(struct onrp_mac *mac, const struct onrp_phy_evt *evt);
/* A continuous RX on the search / FT channel (search, Cluster Beacon). */
void mac_pt_rx_open(struct onrp_mac *mac, uint64_t start, uint32_t dur);
/* pt_cb.c: plan / open the next Cluster Beacon window, synced (again),
 * a window closed. */
void mac_pt_cb_plan(struct onrp_mac *mac, uint64_t now);
void mac_pt_cb_open(struct onrp_mac *mac);
void mac_pt_cb_synced(struct onrp_mac *mac, uint64_t now);
/* A Cluster Beacon window ended with `result` (the PHY's). */
void mac_pt_cb_done(struct onrp_mac *mac, uint8_t result, uint64_t now);

/* A pledge searching every network now (5.2c): the PHY without the
 * Short Network ID filter, beacons of any Network ID. */
bool mac_pt_search_any(const struct onrp_mac *mac);
/* Remember the FT behind a beacon heard while searching. */
void mac_pt_seen(struct onrp_mac *mac, const struct mac_beacon *b,
		 const struct onrp_phy_rx_info *rx, uint16_t carrier);
/* The FT to follow (5.1.4, A1), or -1. */
int mac_pt_choose(const struct onrp_mac *mac);

/* Take the grid from `ft` (search result): locked if it has a Cluster
 * Beacon, else acquiring from its Network Beacon. */
void mac_pt_grid_take(struct onrp_mac *mac, const struct onrp_mac_ft_seen *ft);
/* Predicted start of the frame `frames` after base. */
uint64_t mac_pt_grid_at(const struct onrp_mac *mac, uint32_t frames);
/* Our frame count of the frame containing time t (on the grid), and the
 * start / SFN of frame count f (f >= base_frame). */
uint32_t mac_pt_frame_of(const struct onrp_mac *mac, uint64_t t);
uint64_t mac_pt_frame_start(const struct onrp_mac *mac, uint32_t f);
uint8_t mac_pt_frame_sfn(const struct onrp_mac *mac, uint32_t f);
/* RX window half-width around the predicted STF. */
uint32_t mac_pt_grid_guard(const struct onrp_mac *mac, uint32_t frames);
/* A Cluster Beacon of our FT was received: re-anchor, refine the drift,
 * fill *s (LOCKED or TRACKED). */
void mac_pt_grid_update(struct onrp_mac *mac, const struct mac_beacon *b,
			const struct onrp_phy_rx_info *rx, struct onrp_mac_sync *s);

/* keys.c: the two key pairs by Key Index (K2). */
struct onrp_sec_iv;
struct onrp_sec_keys;
bool mac_keys_ready(const struct onrp_mac *mac);
/* The pair to seal with, and its Key Index for the Security Info IE.
 * pref: 1 + a Key Index to take if held (the peer's, K2), 0 the sealing
 * pair. */
const struct onrp_sec_keys *mac_keys_seal(const struct onrp_mac *mac, uint8_t *index);
const struct onrp_sec_keys *mac_keys_seal_pref(const struct onrp_mac *mac, uint8_t pref,
					       uint8_t *index);
/* Open with the pair under index (named: a Security Info IE gave it;
 * -EACCES if we hold none), else the sealing pair, then the other.
 * *used: the Key Index it opened with. */
int mac_keys_open(const struct onrp_mac *mac, bool named, uint8_t index,
		  const struct onrp_sec_iv *iv, uint8_t *pdu, size_t len, uint8_t *used);

#endif /* ONRP_MAC_CORE_PRIV_H_ */
